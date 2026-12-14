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
## Stage 3 implemented: UI foundation (2026-12-13)

The editor UI is a Jetpack Compose tree hosted by a `ComposeView` inside the existing `ZenithBackendActivity`. The Activity still owns the `SurfaceView`, its holder callbacks, the native engine and the `VirtualJoysticksView`; Compose only places them in the layout, so recompositions never recreate the surface or the swapchain. Joysticks live inside the viewport host, not across the screen, and their multitouch path is unchanged.

Files under `app/src/main/java/com/mcdev/zenithengine/ui/editor/`:
- `EditorDesign.kt` — design tokens (colours, spacing, typography, corners) and shared chrome: `EditorPanel`, `EditorSectionTitle`, `EditorValueRow`, `EditorPill`, `EditorChip`, `EditorIconButton`, `ZenithEditorTheme`.
- `EditorTelemetry.kt` — scene naming and N/A formatting for unavailable metrics.
- `EditorScreen.kt` - composition root: top toolbar, hierarchy, viewport frame (Perspective chip, tool strip), inspector, bottom diagnostics with Stats/Log/Profiler/GPU tabs, status bar, responsive panel widths.

Layout: top toolbar (brand, API dropdown showing Vulkan only, scene dropdown, play/pause/restart/grid/settings, FPS, variant, renderer menu) over a three-pane row and the diagnostics panel; hierarchy and inspector widths are fractions of the available width clamped to 180–280 dp and 200–300 dp, so the viewport keeps priority. Panels and the diagnostics section collapse.

Kotlin → JNI → C++ flow: the scene dropdown calls `switchScene(id)`; the UI never trusts the request and polls one consolidated `getTelemetry()` snapshot every 500 ms, which reads the published native `TelemetrySnapshot` and reports the effective scene, lifecycle, frame metrics and capabilities. The legacy `getActiveScene()`, `getCurrentFPS()` and `getCurrentFrameTime()` calls were removed after their consumers moved to the snapshot. The variant indicator reads `BuildConfig.DEBUG`; no runtime switch is offered.

Read-only benchmark: with the reported active scene id equal to 1 the hierarchy shows a single grouped "Stress Objects" node, the add button and inspector editing are disabled, and the Benchmark/Read-only badges are visible. Scene 1 keeps the usual tree with Camera (Global) and the existing object. Directional Light/Grid are not listed because the engine does not implement them yet.

Metrics matrix:
- Real in this stage: active scene (name/ID), FPS, frame time, build variant, engine status.
- Rendered as N/A with the final visual structure present: draw calls, instances, objects, triangles, CPU/GPU memory, GPU time, CPU prepare/record, Vulkan version/device/present mode/swapchain images/frames in flight/validation/feature flags, render mode, MSAA, sample shading, anisotropy.
- Pending native presentation: the [T2 native telemetry transport](TELEMETRY.md) is now implemented. `EditorUiState.telemetry` carries typed immutable `EngineTelemetry` sections, but the diagnostics cards still render `N/A` until T3 formats and presents them. The transport reads once per 500 ms poll, never per frame. Editable properties of Scene 1 remain future work. The UI has no authoritative state: every value is read-only telemetry or a request.
- Not implemented by design: play/pause/restart, grid toggle, settings content and perspective/tool actions are disabled placeholders; no procedural grid, selection, lighting, shadows or post-processing. The Compose reference gizmo was removed; the definitive orientation gizmo will be drawn by the Vulkan renderer using the real camera orientation and the engine Z-up convention.

Build wiring added for Compose: `org.jetbrains.kotlin.plugin.compose` 2.0.21 (matching Kotlin), Compose BOM 2024.09.00 with UI, foundation, Material3, icons-core and tooling, plus `buildFeatures.compose = true`; `buildConfig` stays enabled because the editor displays the installed variant. Kotlin was not compiled by the agent and there was no device run.

Manual validation: launch landscape, confirm the viewport fills the centre with panels around it, joysticks limited to the viewport, scene dropdown switches both ways and the label follows the effective scene after the switch, FPS/frame time live, Stress Scene read-only, panels collapse, and resizing/rotation keeps the surface and swapchain tied to the viewport extent.
## UI refinement pass (2026-12-13)

- Safe area: the editor root applies `WindowInsets.safeDrawing`, so cutouts, notches and system bars never clip the toolbar, panels or status bar in landscape.
- Resizable panels: Hierarchy and Inspector have horizontal dividers; Diagnostics has a vertical divider. Widths and heights are state in dp, clamped against a minimum viewport of 320×160 dp, and Reset Layout restores the proportional defaults. The audit of the resize path showed that any change to the viewport extent reaches `onSurfaceChanged` in `native-lib.cpp`, which destroys and rebuilds the engine (and therefore the swapchain). To avoid a rebuild per drag frame, the divider only updates a numeric preview while dragging and commits the new size on release; a single surface change then follows one user gesture. Moving resize to a swapchain-only path is future work.
- Window menu (list icon in the toolbar): toggles Hierarchy, Inspector, Diagnostics and Status Bar, plus Reset Layout. Hiding removes the panel completely; the chevron inside each panel is a separate temporary collapse that keeps a narrow rail with the expand arrow in the correct direction.
- Toolbar cleanup: the redundant Renderer selector is gone (Settings owns it later), the API selector shows only "Vulkan" until T3 formats the transported Vulkan version, and all emoji/Unicode stand-ins were replaced by Material vector icons or small canvases (pause, grid, brand mark). Play/Pause/Restart/Grid remain disabled placeholders.
- Viewport: Perspective uses a high-contrast surface; there is no orientation widget in Compose, so nothing implies a live orientation; tools are centred text chips; overlays are clipped to the viewport. Joysticks capture a pointer only when it starts inside the stick visual area and keep tracking the captured pointer anywhere until release/cancel; they live inside the viewport host, so panel, divider and menu touches never reach them.
- Hierarchy/Inspector: the Scene 1 object is named after the real geometry (Quad) with a "Statue texture" material label; no invented mesh names. Stress Scene replaces editing with read-only benchmark fields (all N/A until transported).
- Diagnostics: the tab strip uses a compact Material 3 `TabRow` (26 dp) with a 2 dp cyan indicator, small vector icons and 9 sp labels; the four tabs remain visible when the panel is collapsed. The five cards share one height (102 dp) and an explicit diagnostics text style (9 sp with an 11 sp line height and includeFontPadding disabled) so rows no longer inherit the Material 3 body line height. Runtime, Render, Scene and Graphics share one width; Vulkan is 1.8x wider and splits internally into a general column and a "Features" column with a hairline divider, so no metric or name is truncated. Content is anchored to the top, cards with fewer metrics keep the remaining space empty, the row scrolls horizontally before any card is compressed, and a panel shorter than the card row scrolls vertically instead of clipping. The default height (150 dp) fits the tab strip and a full row.
- Status bar stays compact and hides through the Window menu.

Still pending: T3 presentation of the transported telemetry (draw calls, instances, objects, triangles, GPU/CPU times and memories, Vulkan device/capabilities), editable properties, functional play/pause/restart, grid and the future Vulkan gizmo. Until T3 formats the typed snapshot, those cards remain N/A or disabled.
## Resize lifecycle, diagnostics density and viewport finish (2026-12-14)

**Surface lifecycle (critical fix).** `onSurfaceChanged` no longer destroys the engine. If an engine already exists it calls `Engine::requestSurfaceResize(width, height)`; the renderer stores the requested extent in atomics and applies it at the next frame boundary. Zero or duplicate extents (compared with the extent of the live generation) are ignored. On a real change the renderer logs `Surface resize: requested/previous`, rebuilds the swapchain-dependent generation for the active scene and restores the captured camera position/forward, so Scene 1 stays Scene 1 and the camera is not reset. Engine creation happens only for the first non-zero surface; definitive teardown still follows `surfaceDestroyed`. `m_lastSurfaceExtent` and `m_swapchainRecreations` make initialization and surface-driven rebuilds distinguishable, and the path keeps the existing bounded waits, present fences, retirement queue and command cache invalidation.

Limitation: the current per-generation ownership still rebuilds scene content (arenas, meshes, textures, descriptor sets) on an extent change; only the engine, the active scene id and the camera pose survive. Moving content to a generation-independent store is the remaining step recorded in the Stage 2 proposal.

**Diagnostics.** The category selector is a compact Material 3 `TabRow`: 26 dp tall, 2 dp cyan indicator below the selected tab, small filled vector icons (Info, List, PlayArrow, Build) and 9 sp labels, with no per-tab background, border or rounded chip. The selection is saved with `rememberSaveable`, so collapsing, expanding or resizing keeps the active tab. The diagnostics text style is explicit (9 sp information, 11 sp line height, 8.5 sp pill text, 10 sp title, includeFontPadding disabled), so rows no longer inherit the Material 3 body line height. The five cards share a fixed 102 dp height with 4 dp padding and no vertical gaps between rows. Runtime, Render, Scene and Graphics share one clamped width; Vulkan is 1.8x wider and uses two internal columns separated by a 1 dp hairline divider: the six general metrics on the left (labels left, values right) and, on the right, a single-line "Features" header with a muted N/A plus five neutral bordered indicators sized to their content, each extension name on one line with no truncation. No feature is shown as enabled because T2 transports the states but T3 has not formatted them into the card yet. Content is top-anchored and short cards leave the rest empty; the row scrolls horizontally before cards are compressed. The preferred panel height is 150 dp, which shows the tab strip and a complete card row; reducing it below that scrolls the content vertically instead of clipping it. Horizontal paging between tabs was evaluated but not added: a `HorizontalPager` would compete with the horizontal card scroll for drag gestures.

**Scene labels.** Toolbar and status bar use the bare scene name; the duplicated `Scene: Scene 1` form is gone.

**Viewport.** The Perspective chip is a solid light surface with opaque black text, readable over any rendered content. No orientation gizmo is implemented in Compose; the definitive widget belongs to the Vulkan renderer and will use the real camera orientation with Z-up. Disabled tool chips use a brighter grey, and the Window menu shows On in green and Off in muted grey.
## Stage 4: MVVM foundation and dependency ownership (2026-12-14)

The editor UI was split into a data layer, a single ViewModel and stateless components. The visual output, tokens, panel behaviour, joysticks and the temporary Debug scene buttons are unchanged; only ownership moved.

### Architecture

```
app/src/main/java/com/mcdev/zenithengine/
├── data/engine/
│   ├── EngineBridge.kt      // JNI lambdas, guarded, never holds the Activity
│   ├── EngineRepository.kt  // polling Flow + scene request forwarding
│   └── EngineSnapshot.kt    // immutable telemetry + SceneIds
├── ui/editor/
│   ├── EditorScreen.kt      // composition root: layout, drag previews, dispatch
│   ├── EditorViewModel.kt   // StateFlow, WhileSubscribed polling
│   ├── EditorUiState.kt     // structural state + telemetry
│   ├── EditorAction.kt      // sealed intent
│   ├── EditorTelemetry.kt   // display formatting helpers
|   +-- components/          // Toolbar, panels, dividers, status bar, window menu
│   └── diagnostics/         // StatsTab, DiagnosticCard, EmptyTelemetryTab
├── ui/theme/                // Colors, Dimensions, Typography, EditorTheme (tokens + primitives)
└── ui/views/                // VirtualJoysticksView (native interop overlay)
```

### Data flow

```mermaid
flowchart LR
    U[User gesture] -->|EditorAction| VM[EditorViewModel]
    VM -->|structural state| S[EditorUiState]
    R[EngineRepository] -->|poll 500 ms| B[EngineBridge]
    B -->|JNI lambdas| N[Native renderer]
    R -->|EngineSnapshot| VM
    S --> C[EditorScreen]
    VM --> C
    C -->|viewport slot| SV[SurfaceView + joysticks]
```

### Lifecycle and ownership

```mermaid
sequenceDiagram
    participant A as ZenithBackendActivity
    participant VM as EditorViewModel
    participant R as EngineRepository
    A->>VM: attach(EngineBridge(lambdas))
    Note over VM: bridge stored in AtomicReference
    VM->>R: snapshots() collected while subscribed
    R->>A: getTelemetry() consolidated snapshot via lambda
    A->>VM: detach() before destruction
    Note over VM: bridge = null; polling reports unavailable
```

- The ViewModel survives configuration changes, so it never captures an Activity. `attach`/`detach` bind and drop the bridge; the repository reads it through an atomic provider.
- `WhileSubscribed(5_000)` stops polling when the editor leaves composition or the app is backgrounded.
- A teardown race returns `EngineSnapshot(available = false)` instead of calling destroyed JNI.
- The Activity keeps the SurfaceView, the joysticks and the JNI symbols; Compose only places the host view.
- Scene switching semantics are unchanged: request from any thread, applied at a frame boundary, rejection keeps the active scene.

### Layout contract (unchanged, authoritative for the future implementation)

Top Bar with scene selector, Play/Pause, FPS and Settings; Hierarchy on the left; central Vulkan Viewport with joysticks; Inspector on the right; Status Bar at the bottom; collapsible panels; dark theme; English interface; Fullscreen Benchmark Mode. The Debug-only Scene 1 / Stress Scene controls are temporary validation tools, not the final layout.
## Stage 5: Android architecture consolidation (2026-12-14)

Stage 5 makes the Stage 4 tree authoritative and removes the legacy Android stack.

### Definite tree

```
app/src/main/java/com/mcdev/zenithengine/
├── ZenithApplication.kt        // loads the native library, copies packaged assets
├── data/engine/
│   ├── EngineBridge.kt         // guarded JNI lambdas owned by the Activity
│   ├── EngineRepository.kt     // polling Flow, scene request forwarding
│   ├── EngineSnapshot.kt       // immutable telemetry compatibility view + SceneIds
│   └── EngineTelemetry.kt      // typed JNI DTO sections and enums
├── viewmodel/
│   └── EditorViewModel.kt      // the editor's only ViewModel
├── ui/activities/ZenithBackendActivity.kt
├── ui/main/MainActivity.kt     // Compose launcher
├── ui/editor/
│   ├── EditorScreen.kt         // composition root and layout
│   ├── EditorUiState.kt
│   ├── EditorAction.kt
│   ├── EditorTelemetry.kt
|   +-- components/             // toolbar, panels, dividers, status bar, window menu
│   └── diagnostics/            // stats tab, diagnostic card, empty telemetry tab
├── ui/theme/                   // Colors, Dimensions, Typography, EditorTheme
└── ui/views/VirtualJoysticksView.kt
```

### Responsibilities

- `ZenithBackendActivity` extends `ComponentActivity`, owns the surface, joysticks, JNI symbols and the native engine lifecycle, and is the only place that calls the `external` functions.
- `MainActivity` is a Compose + Material 3 launcher that starts the renderer Activity.
- `EditorViewModel` reduces `EditorAction` into `EditorUiState` and combines telemetry; it is retained across configuration changes but never holds an Activity.
- `EngineBridge` is created per Activity, attached on `onCreate` and dropped on `onDestroy`. It receives lambdas only, validates scene ids, performs one consolidated `getTelemetry()` read per poll, and reports `available = false` once its owner tears down. The returned `EngineTelemetry` is immutable and carries per-metric availability.
- `EngineSnapshot` is the compatibility view over `EngineTelemetry`; `EditorUiState.telemetry` carries the full typed sample for T3, while `activeScene`, `fps` and `frameTime` remain derived for the existing toolbar and status bar.
- `EngineRepository` polls the bridge through an atomic provider, so the retained ViewModel never dereferences a replaced bridge.
- The XML layer is gone: no layouts, ViewBinding, AppCompat, Material 2 views, navigation graph or legacy themes. The XML theme is a framework `android:Theme.Material.NoActionBar` that only sets the window surface; all UI uses Compose + Material 3 with the ZenithVK tokens.

### Threading and polling

```mermaid
sequenceDiagram
    participant UI as UI thread
    participant VM as EditorViewModel
    participant R as EngineRepository
    participant B as EngineBridge
    participant N as Native renderer
    UI->>VM: attach(bridge) in onCreate
    UI->>VM: collectAsStateWithLifecycle (STARTED)
    VM->>R: stateIn(WhileSubscribed 5 s) collection
    R->>B: snapshot every 500 ms
    B->>N: getTelemetry()
    UI->>VM: collect stops when below STARTED
    Note over R: polling cancels after the grace period
    UI->>VM: detach() in onDestroy
    B->>N: no further calls (available = false)
```

- Surface callbacks, ViewModel polling and scene requests all run on the main looper; `native-lib.cpp` touches `g_engine` only from those callbacks. The ordering (availability false before destruction, bridge detached before Activity collection ends) is the protection; Kotlin `try/catch` is only defensive.
- `collectAsStateWithLifecycle` drops the subscription below STARTED, so backgrounding the app stops polling after the 5 s grace period.
- Scene switching still asks the native renderer, which applies the request at a frame boundary and rejects it without present fences; the UI never assumes the switch succeeded and keeps showing the reported active scene.
