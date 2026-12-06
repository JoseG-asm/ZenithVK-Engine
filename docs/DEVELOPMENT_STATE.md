# ZenithVK Development State

Operational record for resuming development. The [technical audit](TECHNICAL_AUDIT.md) remains the historical baseline; current finding status and validation evidence belong here.

## Current Phase

**Phase 2 — Engine Stabilization**, on `fix/renderer-stability`. The current startup and frame baseline is ready for its first Android validation. Phase 1 (Agentic Engineering preparation) is complete. Engine component integration is in scope after its descriptor and recording dependencies; Project Odyssey gameplay remains out of scope.

## Current Objective and Approved Scope

The developer authorized autonomous, incremental work on the remaining stabilization roadmap, including CPU/GPU profiling and existing entity/component integration. Prioritize critical Vulkan correctness and synchronization before device-dependent tuning. Preserve the engine architecture, two graphics slots, command caching, shader interface, and application appearance. Major architecture or compatibility decisions still require the developer; the T18 device restriction is not approved. The developer owns builds, device tests, shader compilation, and Git operations.

## Completed Milestones

- **Developer-confirmed:** Phase 1 was completed, committed, and merged into `main`. Its only implementation-side change was restoring dependency configuration.
- **Project documentation in place:** The [C++ coding standards](CODING_STANDARDS.md), the [technical audit](TECHNICAL_AUDIT.md) at recorded baseline `92a8d4d24c66936419e4e18dd64301e8b89ac1c7`, and the [As-Is architecture book](README.md) with its index and nine chapters are available.
- **T01 implementation (agent):** Added the Debug opt-in and [instance validation negotiation](architecture/engine-lifecycle-and-ownership.md#debug-validation), plus [frame result diagnostics](architecture/frame-lifecycle-and-synchronization.md#debug-frame-diagnostics).
- **T01 device evidence (developer):** The opt-in with the layer present reached repeated submit and present calls on Android and reproduced audit finding #3. See the [T01 Android baseline](#t01-android-baseline).
- **T11 implementation (agent):** The [frame loop checks fence wait, acquire, fence reset, submit, and present results](architecture/frame-lifecycle-and-synchronization.md#frame-result-handling). It retries the same slot on a timeout or acquire `VK_NOT_READY`, accepts `VK_SUBOPTIMAL_KHR`, and stops on other failures. Fence wait and acquire request 50 ms per attempt.
- **T11 build, run, and commit (developer):** Built and ran T11 on Android with validation layers active. The known errors persisted, with no new error types in the captured Logcat. The developer confirmed the previous commit. Individual timeout and terminal failure paths were not reported.
- **T13 (agent implementation; local commit `ecb02bf` observed):** [`Scene` selects one render-finished semaphore per actual swapchain image](architecture/frame-lifecycle-and-synchronization.md#resource-indexing). Graphics fences and acquire semaphores stay per slot. Scene synchronization creation releases successful allocations on partial failure. Device verification is pending.
- **Startup and frame baseline (agent, working tree):** T02 gives the JNI callbacks one window owner and each `Application` its renderer, serializes replacement, and catches startup exceptions. T05 uses compatible system bar insets across the declared API range. T03 sizes and checks descriptor allocations. T12 waits for the relevant earlier graphics submission and writes UBOs before submit; a preparation exception enters the abandoned-acquire path. T14 publishes a monotonic CPU frame interval atomically and exposes initialization, frame, and teardown trace slices.
- **Memory and upload work (agent, working tree):** Buffer creation, binding, and mapping roll back on failure (T06). Vertex upload records an explicit transfer-to-vertex-input dependency (T07). Texture load frees decoded pixels after staging and rolls back the uploaded image if view creation or set allocation fails. `TextureLoader::load` is constructor-only. General image creation rollback, one-shot failure handling, upload batching, and safe texture replacement/recycling remain pending.

## Pending Tasks

- Complete the T01 comparisons in Android Studio: Debug with the opt-in off and no externally forced layer, and Debug with the opt-in on but the layer absent. Record the first Vulkan failure or VUID, or the last renderer stage reached.
- Validate first-frame rendering, surface replacement and reopening, and metric publication using the [Android smoke test](architecture/android-lifecycle.md#known-issues-and-validation). Check uniform and texture descriptor allocation failures using the [descriptor validation procedure](architecture/descriptors-and-shaders.md#known-issues-and-validation).
- Run the [T13 presentation semaphore check](architecture/frame-lifecycle-and-synchronization.md#manual-presentation-semaphore-validation) with a fresh capture through repeated reacquisitions. Verify that `VUID-vkQueueSubmit-pSignalSemaphores-00067` no longer appears on the path that reproduced it.
- Complete the [targeted T11 checks](architecture/frame-lifecycle-and-synchronization.md#manual-frame-result-validation) for timeout, submission failure, and controlled exit on surface invalidation. The reported run covered normal rendering with the layer enabled.
- Track persistent `VK_SUBOPTIMAL_KHR` and swapchain recreation under T19, and the observed transform mismatch under T15 (surface capabilities and transform).
- Collect a CPU System Trace with validation and verbose diagnostics disabled. Establish GPU timestamps or device GPU traces before changing MSAA, sample shading, or attachment storage for performance.
- Next implementation after the baseline: device and surface capability checks (T04/T15), render-target correctness (T16/T17), and remaining allocation and upload failure handling. Presentation retirement and recreation depend on a validated WSI lifecycle; descriptor isolation and cache invalidation precede rendering experimental entities.

## Architectural Decisions to Carry Forward

- Preserve the [Android/JNI entry point](architecture/android-lifecycle.md#surface-callbacks), [native renderer lifecycle](architecture/engine-lifecycle-and-ownership.md), Vulkan wrappers, and existing subsystem boundaries unless the developer approves a change. The [active demo uses `Renderable`](architecture/scene-and-components.md#the-active-renderable-path); the [typed entity path](architecture/scene-and-components.md#the-experimental-entity-path) is experimental and does not feed the frame.
- Keep [frame slots, swapchain image indices, and presentation completion](architecture/frame-lifecycle-and-synchronization.md#resource-indexing) distinct. T13 reuses the existing acquire wait for image `i` to order the next signal of `renderFinished[i]` after the previous present wait. Preserve command buffer reuse and persistent uniform mappings where their lifetime and synchronization contracts are satisfied.
- Preserve the [shader binding interface and manual SPIR-V workflow](architecture/descriptors-and-shaders.md). The checked-in SPIR-V is packaged as-is.

## Known Blockers and Unresolved Audit Findings

T01 addresses the diagnostic setup portion of [audit section 7](TECHNICAL_AUDIT.md#7-technical-debt-and-architectural-direction). T11 addresses the frame result propagation portion of finding #4.

| Area | Status and evidence to carry forward |
| --- | --- |
| Descriptor capacity and UBO ordering | **Addressed in source (T03/T12); device checks pending.** [Finding #1](TECHNICAL_AUDIT.md#1-descriptor-pool-capacity-is-below-the-minimum-scene-requirement): `2N` uniform descriptors, 50 texture descriptors, and `2N + 50` sets. [Finding #2](TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them): wait for the last tracked graphics reader of `i` before writing its mapped ranges, then submit. |
| Presentation semaphore reuse | **Addressed in T13 for steady-state rendering; device verification pending.** [Finding #3](TECHNICAL_AUDIT.md#3-presentation-semaphore-reuse-relies-on-the-wrong-completion-guarantee) was reproduced before this change. Final presentation retirement and device compatibility remain open under T18. |
| Frame result handling and recovery | **Partially addressed (T11); Android run reported, targeted failure checks pending.** The loop propagates the results in [finding #4](TECHNICAL_AUDIT.md#4-acquire-submit-and-present-lack-failure-propagation-and-recovery). `VK_ERROR_OUT_OF_DATE_KHR` and `VK_ERROR_SURFACE_LOST_KHR` stop the current loop. Recreation remains T19. |
| Surface setup | **Open.** [Finding #8](TECHNICAL_AUDIT.md#8-surface-setup-assumes-dimensions-and-transforms-that-may-not-apply) covers surface capability checks and swapchain parameters. |
| Other Vulkan correctness | **Partially addressed.** The vertex upload dependency in [finding #5](TECHNICAL_AUDIT.md#5-vertex-upload-has-no-explicit-dependency-for-vertex-fetch) is recorded. The 1× MSAA resolve path and device negotiation (#6–#7) remain open. |
| Scene and components | **Open.** [Findings 9–13](TECHNICAL_AUDIT.md#4-entities-objects-and-scene-scalability) cover the disconnected entity path, component inputs and ownership, descriptor aliasing, and invalidation during scene changes. |
| Android lifecycle, memory, and assets | **Partially addressed.** Window ownership, JNI exception containment, insets compatibility, CPU metric publication, buffer rollback, and texture decode lifetime are implemented for the paths above. Main-thread waits, remaining wrapper rollback, texture reload, and asset validation in [audit section 5](TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets) are open. |
| Performance and technical debt | **Pending measurement or follow-up.** See [mobile GPU hypotheses](TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) and [technical debt](TECHNICAL_AUDIT.md#7-technical-debt-and-architectural-direction). |

## Validation Status

- **Agent static validation:** Checked frame ordering, stop/abort paths, descriptor capacity, rollback, window ownership, metric publication, and the vertex upload dependency. The pinned NDK Clang accepted all 32 native translation units in syntax-only mode for `arm64-v8a` with validation on and `armeabi-v7a` with it off. Checked local documentation links and 25 source excerpts, parsed 30 Mermaid diagrams, and passed `git diff --check`. This did not link the app or exercise Vulkan.
- **Developer verification pending:** Startup/frame baseline build and device checks (including T13), targeted T11 failures, the two remaining T01 configurations, visible output, reliable teardown and reopen, CPU/GPU measurements, and packaged SPIR-V correspondence with GLSL. No build or device test for this baseline has been reported.

### T01 Android baseline

The developer's 2026-12-06 Logcat capture confirms that `VK_LAYER_KHRONOS_validation` was active and reported `VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT`. The app reported `sync settings=VK_EXT_layer_settings, debug messenger=active`. The render loop repeatedly reached graphics submission and presentation requests. The device model, Android API level, and layer version were not supplied.

| Logcat evidence | Interpretation |
| --- | --- |
| `VUID-vkQueueSubmit-pSignalSemaphores-00067` | Slot 0 attempted to signal for image 2 using the semaphore previously passed to present image 0, before image 0 had been reacquired. Slot 1 showed the same pattern for images 1 and 3. The graphics fence does not prove the previous present wait has completed. The capture reached the layer's 10-duplicate reporting limit. |
| Repeated `vkQueuePresentKHR` → `VK_SUBOPTIMAL_KHR (1000001003)` | A success status indicating the swapchain can still be used but no longer exactly matches the surface. It is a separate observation from the semaphore VUID. |
| `WARNING-Swapchain-PreTransform` | `preTransform` was `VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR` while the surface's `currentTransform` was `VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR`. The cause of the persistent suboptimal status remains unconfirmed. |
| `WARNING-cache-file-error` | The validation layer reported an unreadable shader validation cache (`/tmp/shader_validation_cache-10449.bin`). This did not prevent the run from reaching present. |

## Next Recommended Action

Validate the startup and frame baseline on the target that reproduced finding #3: check the first frame, repeated reacquisitions with more images than slots, surface changes, and exit/reopen with validation enabled. Report the first failure or new VUID, if any, and capture CPU timing with validation disabled. This establishes the device baseline for the next device negotiation and swapchain/render-target changes.
