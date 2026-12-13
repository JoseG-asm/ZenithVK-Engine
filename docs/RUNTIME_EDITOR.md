# Runtime Editor

The Runtime Editor extends Phase 2 with runtime scene selection and, later, an editing UI. This chapter records the Stage 1 foundation: which contracts already exist in code, which are deliberately deferred, and the roadmap agreed for the editor.

## Status of Stage 1

Implemented in the working tree:

- **Stable scene identifiers.** `SceneId` (`0 = Scene1`, `1 = Stress`) is part of the native API and is never derived from list order.
- **`SceneManager`.** Holds the active id, accepts switch requests from any thread through an atomic pending slot, and derives the effective `RendererConfig` per scene. `Scene1` clears the stress fields; `Stress` restores them from the uploaded base configuration, so the existing initial configuration keeps working and the two scenes never leak parameters into each other.
- **Runtime switch API.** `ZenithBackendActivity.switchScene(sceneId)` → `Engine::requestScene` → `Application::requestScene` → `Renderer::requestScene` → `SceneManager::Request`. The Kotlin side only declares the entry point; no layout is added in this stage.
- **Safe application point.** `Renderer::runFrames` consumes the request between frames, before the next `drawScene`. The switch then goes through `Renderer::recreateSwapchain`, which waits for submitted work and for presentation retirement before the previous `Scene` generation is destroyed. No `vkDeviceWaitIdle` is added to the steady-state loop; the wait only happens on an explicit user request.

Deliberately still in one class:

- `Scene1` and `StressScene` behavior is **not** yet split into separate classes. The current `Scene` still owns both the single-object demo path and the generated cube grid, animation and churn, selected by `RendererConfig`. Stage 2 extracts those behaviors behind a scene-behavior interface so `SceneManager` can own one instance per id. Until then, a switch rebuilds the whole scene generation with the derived configuration, which preserves behavior but costs a full swapchain recreation.

## Switch contract

1. A request may come from any thread. It only stores an id; it never touches renderer state.
2. Repeated requests collapse: the last stored id wins.
3. The render thread applies at most one switch per frame boundary, never inside a frame that has already acquired an image.
4. Before the old generation is replaced, submitted work and presentation retirement are confirmed. If that confirmation fails, the render loop stops instead of destroying a generation that may still be referenced.
5. Resources of the retired generation follow the existing rules: `RetirementQueue` for replaced buffers and descriptor sets, uploader completion before staged handles are freed, and the arena generation list.
6. A switch requires present fences. On a device without them `recreateSwapchain` refuses and the loop stops rather than switching unsafely.

## Flow

```mermaid
flowchart LR
    UI["Android thread<br/>switchScene(id)"] --> JNI["JNI switchScene"]
    JNI --> Engine["Engine::requestScene"]
    Engine --> App["Application::requestScene"]
    App --> Renderer["Renderer::requestScene"]
    Renderer --> Pending["SceneManager pending id (atomic)"]
    Pending --> Loop["Render thread frame boundary"]
    Loop --> Apply["SceneManager::Apply(id, base, config)"]
    Apply --> Recreate["Renderer::recreateSwapchain<br/>wait work + presentation"]
    Recreate --> NewScene["New Scene generation with derived config"]
```

## Roadmap

| Stage | Scope | State |
| --- | --- | --- |
| 1 | `SceneManager`, stable ids, runtime switch at a safe point, config decoupling | Implemented in the working tree |
| 2 | Extract `Scene1` and `StressScene` behaviors from `Scene`; manager owns one instance per id | Pending |
| 3 | Compose layout: Top Bar, Hierarchy, Viewport, Inspector, Settings, Status Bar | Pending |
| 4 | Dynamic renderer configuration (present mode, samples, images) through the editor | Pending |
| 5 | Configurable near/far planes | Pending |
| 6 | Object manipulation (selection, transform editing) | Pending |
| 7 | Fullscreen Benchmark Mode | Pending |
| 8 | Investigate the frame-rate drop when the camera approaches the objects | Pending |
| 9 | Fix the `animate` instrumentation so it reports the animation block reliably | Pending |

## Invariants

- The runtime switch must never duplicate the renderer: one `Renderer`, one device, one swapchain generation at a time.
- No scene may own device resources outside the ownership graph of its generation.
- Benchmark comparability requires the `BENCHMARK state` line to include the active scene id once Stage 2 lands; until then, a switch is visible in `Scene switch: id=...`.
- The camera, grid, animations, instancing and churn behavior are identical to Phase 2; the editor adds no graphical features.

## Configuration ownership (Stage 2)

The runtime split is complete: `EngineConfig` owns a global `renderer` block, a global `camera` block and per-scene presets (`stressScene`, `scene1`). `Scene` receives the whole configuration plus the active `SceneId` and reads the stress preset only for that scene, so switching never rewrites `RendererConfig` and the stress preset stays available while `Scene 1` runs. `SceneManager` keeps only the pending request and the active id.

Switch results are explicit in the log: `Scene switch: requested=... active=... result=ok elapsed=... ms objects=...`, `result=rejected reason=present fences unavailable`, or `result=failed reason=resource recreation`. A rejected request destroys nothing and the previous scene keeps rendering; only a recreation failure stops the loop, because the generation may already be partly retired. Debug builds show two temporary buttons (`Scene 1`, `Stress Scene`) that call the same JNI entry; they are validation tools, not the editor layout.
## Scene switching: root cause and latency (2026-12-13)

The inverted buttons were an infrastructure defect, not a UI mapping. `createSwapchainResources()` read `m_scenes.Active()` while `SetActive(requested)` ran only after recreation, so a switch built the generation for the **previous** scene and then committed the requested id. The first press therefore rendered the opposite scene and the next press "restored" it. The renderer now passes the requested `SceneId` explicitly into `createSwapchainResources(SceneId)` / `recreateSwapchain(SceneId)`; `SceneManager::Active` is only advanced after the build succeeds, so requested and rendered scenes can no longer disagree.

Switch telemetry (logs, milliseconds):
- `Scene switch: ... result=noop` when the requested scene is already active (no recreation).
- `Scene switch: ... result=rejected reason=present fences unavailable latency=...` before any destruction.
- `Scene switch: ... result=ok latency=... switch=... total=...` where latency is request-to-processing on the render thread and switch is the recreation cost.
- `Swapchain recreated scene=... waitSubmit=... waitPresent=... rebuild=...`.
- `Scene build: scene=... swapchain=... resources=... commitDestroy=... total=...` (resources includes pipeline, descriptor sets, Scene arenas, texture decode/upload and the demo object; commitDestroy is the time spent releasing the previous generation on assignment).
- `Scene first frame: scene=... after=...` (time from switch completion to the first submitted frame of the new scene).

### Proposal: decouple scene content from the swapchain generation

Diagnosis from the instrumentation and the code paths: a switch currently waits for all submitted work and for presentation retirement, then destroys and recreates the swapchain, depth/MSAA images, framebuffers, command buffers, descriptor allocations, pipeline and the whole `Scene` (mesh arena, transform arena, camera UBO, statue texture decode plus upload, stress mesh). Only the scene content actually changes.

Proposed split, to be approved before implementation:

1. Keep `Swapchain`, render pass, depth/MSAA attachments, framebuffers, `CommandBuffer` primaries/secondaries and descriptor pools alive across a switch; they do not depend on which scene is built.
2. Make the scene content replaceable: mesh arena, transform arena, camera UBO and the descriptor sets allocated for them become a `SceneContent` owned through a pointer.
3. Transition at a frame boundary: wait only for the frame slots that may still read the old content (the existing fence/`RetirementQueue` contract), record the new content into the persistent secondaries, publish the new pointer, then retire the old content once those slots drain. No additional global waits.
4. Share assets: the statue texture is used by both scenes, so a path-keyed texture store avoids decoding and uploading it again on every switch. The pipeline and its layout are scene-agnostic and should be reused unless a renderer preference changed.
5. Recreate the swapchain only for surface-driven events (resize, out-of-date, suboptimal, capability changes), never for a content switch.

Expected effect: the switch would lose swapchain creation, depth/MSAA/framebuffer allocation, pipeline creation and texture upload, leaving scene arena initialization and one recording pass. Risks to resolve in that design: descriptor pools must outlive scene generations, the old content may only be destroyed after the slots that reference it retire, and every per-image handle the scene borrows (framebuffer, render pass) must be reacquired after a real swapchain recreation. This is documented as a proposal; the current safe implementation still recreates the generation.
## Stage 2 implemented: content-only scene switching (2026-12-13)

A switch no longer recreates the swapchain generation. `Renderer::rebuildSceneContent` proves completion, builds the next scene content against the existing generation and publishes it:

1. `waitForSubmittedWork()` (bounded device wait already used by the old path) and `Scene::waitForPresentation()` confirm that the old content is retired.
2. `createSceneContent` builds a new `Scene` plus its demo object against the existing swapchain, render pass, framebuffers, pipeline, descriptor allocator and command buffers.
3. On success the pointer is swapped, `m_vulkanCommandBufferInstance->invalidatePrimaries()` marks every primary dirty so the next frame re-records before executing, and the old content is released by the assignment.
4. On failure the exception is logged and the previous scene keeps rendering; the generation is never left half-published.

Reused across the switch: swapchain, images and views, render pass, depth/MSAA attachments, framebuffers, pipeline and layout, descriptor pools/layouts, command buffers and primaries. Rebuilt: scene arenas, camera UBO, transform arena, descriptor sets allocated from the persistent pools, texture decode/upload and the stress mesh. `m_swapchainRecreations` counts effective generations and never increases on a content switch.

Present fences are still required. A content switch leaves the WSI images alone, but the old `Scene` owns the per-image render-finished semaphores and present fences, so destroying it without presentation retirement would free objects the presentation engine may still use. Removing that dependency needs those semaphores to move to the swapchain generation, which is a separate change. Device loss or a surface-driven event still recreates the generation through the existing path.

Telemetry for the new path: `Scene content rebuilt: scene=... waitSubmit=... waitPresent=... build=... reused=swapchain,pipeline,renderpass,framebuffers,commandbuffers swapchainRecreations=...`, `Scene switch: ... result=ok mode=content ...`, and the existing `Scene first frame`. `Scene config` now prints `presetObjects/presetDynamic/presetChurn` next to `activeStress`, so a stored preset is never reported as active content.

Comparing with the eight-transition baseline: swapchain creation (39.69 ms) disappears entirely, and the pipeline/descriptor-allocator/command-buffer part of the 64.9 ms resource build is reused; what remains is scene arenas, descriptor sets, texture upload and stress mesh. Removing the remaining texture upload requires a path-keyed asset cache, which is not implemented.

Remaining Stage 2 items: extract `Scene1`/`StressScene` into independent implementations instead of flags inside `Scene`, share decoded textures between scenes, and move WSI semaphores to the generation so content switches no longer need present fences. Risks to watch during validation: descriptor pools hold both generations briefly, so pool growth must be confirmed; a failed content build must be rejected without leaving staged uploads or sets behind; and primaries must always be invalidated after publishing new content.
### Initial scene selection

`EngineConfig::initialScene` is applied by the renderer before the first generation is built, through `SceneManager::SetActive(initialScene)`. The manager previously kept its compile-time default (`Scene1`), so `initialScene = Stress` was stored in the configuration but never adopted; `initialize()` then built Scene 1. Initialization now logs `Scene init: requestedInitialScene=... activeScene=...` so a stored request and the active scene can be compared immediately. Scene switching still uses the content-only path, and no other initialization behavior changed.