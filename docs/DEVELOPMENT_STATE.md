# ZenithVK Development State

Operational record for resuming development. The [technical audit](TECHNICAL_AUDIT.md) remains the historical baseline at commit `92a8d4d24c66936419e4e18dd64301e8b89ac1c7`; current finding status and validation evidence belong here.

## Current Phase

**Phase 2 — Engine Stabilization**, on `fix/renderer-stability`. `HEAD` is `8fc171d`; the T01/T11 commit `7b2ce6d` and the T13 commit `ecb02bf` precede it. All stabilization work after `8fc171d` is in the working tree and uncommitted. The developer built and ran that working tree with validation enabled on 2026-12-06; the first pre-rotation image was stretched. The projection-aspect correction now in the working tree has not been built or run. The performance of that validation run is not a benchmark. Phase 1 (Agentic Engineering preparation) is complete and merged into `main`. Project Odyssey gameplay remains out of scope.

## Current Objective and Approved Scope

The developer authorized autonomous, incremental work on the stabilization roadmap, including CPU/GPU profiling and integration of the existing entity/component path. Correctness and synchronization take priority over device-dependent tuning. Preserve the architecture, two graphics slots, command caching, shader interface, and visual behavior. Do not restrict compatibility to devices that expose optional WSI extensions. The developer owns builds, device tests, shader compilation, Git commits, pushes, and merges.

## Completed Milestones

- **Developer-confirmed:** Phase 1 completed, committed, and merged into `main`.
- **Documentation baseline:** [C++ coding standards](CODING_STANDARDS.md), [technical audit](TECHNICAL_AUDIT.md), and the [As-Is architecture book](README.md) are available.
- **T01/T11 (`7b2ce6d`):** Debug validation opt-in with layer-settings negotiation and diagnostics; the frame loop checks fence wait, acquire, fence reset, submit, and present results, retrying timeouts on the same slot and accepting `VK_SUBOPTIMAL_KHR`.
- **T13 (`ecb02bf`):** One render-finished semaphore per actual swapchain image; graphics fences and acquire semaphores remain per slot.
- **Startup and frame baseline (`8fc171d`):** Single window owner across JNI callbacks, exception containment, compatible system-bar insets, descriptor capacity checks, UBO writes before submit, atomic CPU frame metrics and trace slices, rollback of buffer creation/binding/mapping and upload images, an explicit transfer-to-vertex-input barrier, and release of decoded texture pixels.
- **Developer's Android result for `8fc171d`:** Build and test completed. No validation errors were observed in the captured Logcat; `VK_SUBOPTIMAL_KHR` persisted. The report did not specify capture duration, layer settings, image sequence, or targeted failure/teardown tests.
- **Working tree, T04/T15 (agent, uncommitted):** Vulkan 1.0-compatible loader lookup by name; instance, device, queue, and feature negotiation by candidate; separate verification of surface capabilities and formats; orientation/transform/extent negotiation; `currentTransform` support; `displayExtent` kept distinct from image `extent`; retry removes optional WSI extensions, debug utils, layer settings, and inconsistent `pNext` chains.
- **Working tree, T16/T17 (agent, uncommitted):** Color and depth sample counts selected jointly for the actual format, usage, and extent; at 1× the renderer draws directly into the acquired image; above 1× it keeps the subpass resolve and shared attachments with an explicit dependency covering color output and early/late depth tests; the projection aspect uses `displayExtent`, image `extent` remains the render-target size, and `clipTransform` is pre-multiplied after the Y flip.
- **Working tree, T18 (agent, uncommitted):** Per-image present fences through `VK_KHR_swapchain_maintenance1` or its `VK_EXT` alias when available; `vkQueuePresentKHR` receives a retirement fence; fences are waited and reset before reuse. Before destroying a generation, `Renderer` confirms `waitForSubmittedWork()` and then `Scene::waitForPresentation()`. If completion cannot be confirmed, the generation is leaked instead of destroyed. Without the extension there are no present fences: out-of-date frames stop the loop, recovery belongs to the Android `Surface` lifecycle, and the bounded device-idle wait is the only teardown evidence. Compatibility is not restricted.
- **Working tree, T19 (agent, uncommitted):** In-loop recreation reuses `oldSwapchain` and requires present fences; capabilities are checked every 30 frames; `VK_SUBOPTIMAL_KHR` triggers at most three recreations before the current chain is kept; surface loss and recreation failure stop the loop.
- **Working tree, T21–T23 (agent, uncommitted):** Camera and transform descriptor sets are allocated per component and per image with `FREE_DESCRIPTOR_SET`; `releaseUniformSets`/`releaseTextureSet` return capacity; `invalidatePrimaries`/`CommandEncoder::invalidate` expire recordings; `DrawResources` and `prepareDraw` make writes and recording local to an object; scene changes wait for pending draws, invalidate caches, and retire replaced resources. `Scene::prepareDraws` also visits complete entities, so the typed path now feeds the frame.
- **Working tree, liveness and rollback (agent, uncommitted):** `Device::waitForSubmittedWork` is bounded at 2 s and returns a result; device loss counts as completion; `Renderable::SetTransform` refuses replacement when completion cannot be confirmed; the one-shot upload keeps its command buffer when completion is unconfirmed; an abandoned acquire is drained with a dedicated signaled fence; present retirement is bounded at 2 s; framebuffers, pipeline layout, image, memory, and view are released on partial construction failure.
- **Working tree, GPU timing (agent, uncommitted):** Opt-in timestamp queries record start/end per image, force a re-record while active, read results only after the image's fence was observed, mask by `timestampValidBits`, convert with `timestampPeriod`, and log mean/max every 120 samples.
- **Working tree, documentation (agent):** Architecture chapters reconciled with the current source, including the 1×/MSAA path, present fences, pre-rotation, per-object descriptors, cache invalidation, entity participation, and failure/leak policy.
- **Developer's working-tree Android result (2026-12-06):** Build and run with validation enabled completed. The image was stretched and the aspect ratio was incorrect. Performance was lower with validation enabled; the developer explicitly did not treat this run as a performance benchmark. The report did not include the WSI window/display/image extent log, the surface transform, VUIDs, the device model, or a failure/teardown sequence.
- **Working tree, aspect correction (agent, uncommitted):** `UniformBuffer::updateCameraBuffer` now takes the projection aspect from `displayExtent` (the surface extent in display orientation) instead of the identity-oriented image `extent`. The Y flip, `clipTransform`, image-extent viewport, render targets, descriptors, and synchronization are unchanged. Documentation now states the display-aspect contract and records the regression. No build or device run exists for this correction.

## Pending Tasks

- Rebuild the current working tree and, with validation enabled, check the first frame after the aspect correction: orientation, aspect, texture, and composed image; `currentTransform` versus `preTransform`; and the behavior of `VK_SUBOPTIMAL_KHR` across repeated reacquisitions and recreation. Compare the logged `displayExtent` and image `extent` to confirm the projection used the display ratio.
- Exercise `-PzenithvkMaxSamples=1` (direct 1× path), the default MSAA path, repeated reacquisition with more images than slots, resize, and activity background/foreground with teardown and reopening.
- Verify present-fence retirement on the device: extension availability, no `VUID-VkSwapchainPresentFenceInfoKHR-*` errors, safe repeated recreation, and the no-extension fallback path.
- Run targeted failure checks for fence/acquire timeout, submit failure, surface loss, out-of-date, and recreation failure.
- Add at least one complete entity composition and validate its draw, replacement, and removal through Draw validation.
- With validation and verbose diagnostics off, capture a System Trace and `GPU render span` using `-PzenithvkGpuTiming=true`; compare MSAA coverage and sample shading separately before tuning.

## Architectural Decisions to Carry Forward

- Preserve the [Android/JNI entry point](architecture/android-lifecycle.md#surface-callbacks), the [native renderer lifecycle](architecture/engine-lifecycle-and-ownership.md), Vulkan wrappers, and subsystem boundaries unless the developer approves a change. The demo builds a [`Renderable`](architecture/scene-and-components.md#the-active-renderable-path); the [typed entity path](architecture/scene-and-components.md#the-entity-path) now participates in the frame but needs a runtime test.
- Keep [frame slots, image indices, and presentation completion](architecture/frame-lifecycle-and-synchronization.md#resource-indexing) distinct. A fence proves graphics submission completion, not that the presentation engine has released a semaphore; present fences and `waitForPresentation` cover that distinction.
- Pre-rotation renders into the identity-oriented image extent and applies `clipTransform` to the projection. The projection aspect comes from `displayExtent`, the surface extent in display orientation; do not use the identity-oriented image extent for aspect. The viewport, scissor, render area, and attachments use image `extent`, and `preTransform` must remain supported by the surface.
- Per-object camera/transform sets and the invalidation protocol replace shared descriptor aliases. A structural scene change must wait for pending draws and invalidate affected recordings before releasing resources.
- T18 uses maintenance1 when available but must not require it. The fallback stops the loop on out-of-date and depends on the `Surface` lifecycle; when present fences exist, do not destroy a swapchain whose presentation retirement is unconfirmed. Without them, teardown has only the bounded device-idle evidence, which the documentation states explicitly.
- Preserve the [shader binding interface and manual SPIR-V workflow](architecture/descriptors-and-shaders.md). The checked-in SPIR-V is packaged as-is; the developer regenerates it with the shader script.

## Known Blockers and Unresolved Audit Findings

| Area | Status and evidence to carry forward |
| --- | --- |
| Descriptor capacity and UBO ordering | **Addressed in source (T03/T12/T21–T23); device checks pending.** The pool declares `2 × N × 50 + 50` sets with the free bit; each camera/transform owns its sets; UBOs are written in `prepareDraw` before submit. |
| Presentation semaphore reuse | **Addressed in T13 for steady state; T18 adds present fences.** A device run must confirm retirement during reacquisition and recreation. |
| Frame result handling and recovery | **T11/T19 implemented in source; targeted failure checks pending.** Out-of-date recreates only with present fences; surface loss stops the loop. |
| Surface setup and WSI | **T04/T15 implemented in source; first device run reported stretched geometry.** Loader/queue/feature negotiation, capability checks, pre-rotation, extents, and optional-extension retry need device validation. The projection was using the identity-oriented image `extent` for its aspect; the source now uses `displayExtent`, and revalidation is pending. The persistent `VK_SUBOPTIMAL_KHR` and the earlier `PreTransform` warning remain unexplained on the device. |
| Other Vulkan correctness | **Addressed in source (T07/T16/T17); pending device validation.** Vertex visibility is explicit; color/depth samples are selected together; 1× avoids resolve; shared attachments have a dependency covering color output and depth tests. |
| Scene and components | **Findings 9–13 addressed in source; runtime validation pending.** Entities feed the frame, component inputs are checked, descriptor sets are per object, and scene mutations invalidate recordings. |
| Android lifecycle, memory, and assets | **Partially addressed.** Window ownership, JNI exception containment, insets, CPU metrics, buffer rollback, texture decode lifetime, and teardown leak policy are implemented. Main-thread waits, remaining wrapper rollback, live texture reload, and asset validation in [audit section 5](TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets) remain open. |
| Performance and technical debt | **Pending measurement or follow-up.** See [mobile GPU hypotheses](TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) and [technical debt](TECHNICAL_AUDIT.md#7-technical-debt-and-architectural-direction). |

## Validation Status

- **Agent static validation:** The pinned NDK Clang accepted all 32 native translation units in syntax-only mode for `arm64-v8a` (validation and GPU timing on, maximum 64 samples, sample shading on) and `armeabi-v7a` (all off, 1 sample): 64 of 64 checks passed. This verifies syntax and preprocessor combinations, not linking or runtime behavior.
- **Agent documentation validation:** All 505 local links and generated heading anchors across the 13 Markdown files resolve. The index's source line ranges were rechecked against the current symbols; the historical audit's ranges were excluded because the audit describes the baseline commit. The architecture chapters, index routes, and current symbols were reconciled with the source.
- **Working-tree hygiene:** `git diff --check` passes. The diff touches 66 files; an EOL-insensitive comparison differs by exactly nine line pairs, which are line-ending-only changes in mixed-EOL source files.
- **Developer verification pending for the aspect correction:** The 2026-12-06 run covers the pre-correction working tree and reported only the stretched-image result. Build, link, Android run, validation matrix, WSI retirement, entity path, failure injection, and CPU/GPU measurements remain pending. Do not attribute the `8fc171d` result to the current working tree, and do not treat the validation-enabled run as a performance benchmark.
- **Historical audit line ranges:** Links in [TECHNICAL_AUDIT.md](TECHNICAL_AUDIT.md) intentionally describe commit `92a8d4d`; their line numbers may fall outside the current files and are not evidence about current code.

### T01 Android baseline

The developer's 2026-12-06 Logcat capture confirms that `VK_LAYER_KHRONOS_validation` was active and reported `VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT`. The app reported `sync settings=VK_EXT_layer_settings, debug messenger=active`. The render loop repeatedly reached graphics submission and presentation requests. The device model, Android API level, and layer version were not supplied.

| Logcat evidence | Interpretation |
| --- | --- |
| `VUID-vkQueueSubmit-pSignalSemaphores-00067` | Slot 0 attempted to signal for image 2 using the semaphore previously passed to present image 0, before image 0 had been reacquired. Slot 1 showed the same pattern for images 1 and 3. The graphics fence does not prove the previous present wait has completed. The capture reached the layer's 10-duplicate reporting limit. |
| Repeated `vkQueuePresentKHR` → `VK_SUBOPTIMAL_KHR (1000001003)` | A success status indicating the swapchain can still be used but no longer exactly matches the surface. It is a separate observation from the semaphore VUID. |
| `WARNING-Swapchain-PreTransform` | `preTransform` was `VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR` while the surface's `currentTransform` was `VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR`. The cause of the persistent suboptimal status remains unconfirmed. |
| `WARNING-cache-file-error` | The validation layer reported an unreadable shader validation cache (`/tmp/shader_validation_cache-10449.bin`). This did not prevent the run from reaching present. |

### Working-tree Android result (2026-12-06)

The developer built and ran the uncommitted stabilization tree with Vulkan validation enabled. The image was stretched and the aspect ratio was incorrect; performance was lower and is not a benchmark because validation was enabled. The report did not include the WSI window/display/image extent log, the surface transform, VUIDs, the device model, or a failure/teardown sequence. The projection-aspect correction is now in the working tree; the next run must confirm the composed image and record the logged extents and transform.

## Next Recommended Action

Rebuild and run the corrected tree on the target that reproduced finding #3. Start with validation enabled and the default MSAA path; verify that the square quad keeps its proportions, the composed image is upright, the logged `displayExtent`/image `extent`/`preTransform` match the device, the texture is correct, and no new VUIDs appear. Then repeat with `-PzenithvkMaxSamples=1`, exercise repeated reacquisition, resize, and teardown/reopen, and finally capture CPU/GPU timing with validation disabled. Report the first failure or new VUID, the device's `currentTransform`/`preTransform`, present-fence availability, and the GPU timing summary before any performance tuning.
