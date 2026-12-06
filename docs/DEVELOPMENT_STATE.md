# ZenithVK Development State

Operational record for resuming development. The [technical audit](TECHNICAL_AUDIT.md) remains the historical baseline; current finding status and validation evidence belong here.

## Current Phase

**Phase 2 — Engine Stabilization**, on `fix/renderer-stability` as reported by the developer. Phase 1 (Agentic Engineering preparation) is complete. Component system improvements and Project Odyssey development remain later phases.

## Current Objective and Approved Scope

The developer approved the stabilization roadmap and authorized **T01 (opt-in Vulkan Debug validation and diagnostics)**, **T11 (frame and WSI result handling)**, and **T13 (per-image presentation semaphore reuse)**. T13 preserves two graphics slots and adds no device-wide or queue-wide wait to the frame loop. Further implementation requires authorization. Prioritize critical Vulkan correctness and CPU/GPU synchronization, bring performance instrumentation and bottleneck investigation forward, and preserve the current architecture and performance mechanisms. Android UI, layouts, and aesthetics are outside scope. The T18 device compatibility restriction is not approved. Builds, runtime testing, and Git commits, pushes, and merges remain under the developer's exclusive control.

## Completed Milestones

- **Developer-confirmed:** Phase 1 was completed, committed, and merged into `main`. Its only implementation-side change was restoring dependency configuration.
- **Project documentation in place:** The [C++ coding standards](CODING_STANDARDS.md), the [technical audit](TECHNICAL_AUDIT.md) at recorded baseline `92a8d4d24c66936419e4e18dd64301e8b89ac1c7`, and the [As-Is architecture book](README.md) with its index and nine chapters are available.
- **T01 implementation (agent):** Added the Debug opt-in and [instance validation negotiation](architecture/engine-lifecycle-and-ownership.md#debug-validation), plus [frame result diagnostics](architecture/frame-lifecycle-and-synchronization.md#debug-frame-diagnostics).
- **T01 device evidence (developer):** The opt-in with the layer present reached repeated submit and present calls on Android and reproduced audit finding #3. See the [T01 Android baseline](#t01-android-baseline).
- **T11 implementation (agent):** The [frame loop checks fence wait, acquire, fence reset, submit, and present results](architecture/frame-lifecycle-and-synchronization.md#frame-result-handling). It retries the same slot on a timeout or acquire `VK_NOT_READY`, accepts `VK_SUBOPTIMAL_KHR`, and stops on other failures. Fence wait and acquire request 50 ms per attempt.
- **T11 build, run, and commit (developer):** Built and ran T11 on Android with validation layers active. The known errors persisted, with no new error types in the captured Logcat. The developer confirmed the previous commit. Individual timeout and terminal failure paths were not reported.
- **T13 implementation (agent):** [`Scene` selects one render-finished semaphore per actual swapchain image](architecture/frame-lifecycle-and-synchronization.md#resource-indexing). Graphics fences and acquire semaphores stay per slot. Scene synchronization creation releases successful allocations on partial failure, and `Renderer` does not start a thread if scene construction fails.

## Pending Tasks

- Complete the T01 comparisons in Android Studio: Debug with the opt-in off and no externally forced layer, and Debug with the opt-in on but the layer absent. Record the first Vulkan failure or VUID, or the last renderer stage reached.
- Run the [T13 presentation semaphore check](architecture/frame-lifecycle-and-synchronization.md#manual-presentation-semaphore-validation) with a fresh capture through repeated reacquisitions. Verify that `VUID-vkQueueSubmit-pSignalSemaphores-00067` no longer appears on the path that reproduced it.
- Complete the [targeted T11 checks](architecture/frame-lifecycle-and-synchronization.md#manual-frame-result-validation) for timeout, submission failure, and controlled exit on surface invalidation. The reported run covered normal rendering with the layer enabled.
- Track persistent `VK_SUBOPTIMAL_KHR` and swapchain recreation under T19, and the observed transform mismatch under T15 (surface capabilities and transform).
- Plan focused CPU/GPU instrumentation before tuning suspected bottlenecks. Collect normal-renderer timings with validation and verbose diagnostics disabled.

## Architectural Decisions to Carry Forward

- Preserve the [Android/JNI entry point](architecture/android-lifecycle.md#surface-callbacks), [native renderer lifecycle](architecture/engine-lifecycle-and-ownership.md), Vulkan wrappers, and existing subsystem boundaries unless the developer approves a change. The [active demo uses `Renderable`](architecture/scene-and-components.md#the-active-renderable-path); the [typed entity path](architecture/scene-and-components.md#the-experimental-entity-path) is experimental and does not feed the frame.
- Keep [frame slots, swapchain image indices, and presentation completion](architecture/frame-lifecycle-and-synchronization.md#resource-indexing) distinct. T13 reuses the existing acquire wait for image `i` to order the next signal of `renderFinished[i]` after the previous present wait. Preserve command buffer reuse and persistent uniform mappings where their lifetime and synchronization contracts are satisfied.
- Preserve the [shader binding interface and manual SPIR-V workflow](architecture/descriptors-and-shaders.md). The checked-in SPIR-V is packaged as-is.

## Known Blockers and Unresolved Audit Findings

T01 addresses the diagnostic setup portion of [audit section 7](TECHNICAL_AUDIT.md#7-technical-debt-and-architectural-direction). T11 addresses the frame result propagation portion of finding #4.

| Area | Status and evidence to carry forward |
| --- | --- |
| Descriptor capacity and UBO ordering | **Open.** The observed present calls do not verify [descriptor pool capacity (#1)](TECHNICAL_AUDIT.md#1-descriptor-pool-capacity-is-below-the-minimum-scene-requirement) or [mapped UBO write ordering (#2, T12)](TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them). |
| Presentation semaphore reuse | **Addressed in T13 for steady-state rendering; device verification pending.** [Finding #3](TECHNICAL_AUDIT.md#3-presentation-semaphore-reuse-relies-on-the-wrong-completion-guarantee) was reproduced before this change. Final presentation retirement and device compatibility remain open under T18. |
| Frame result handling and recovery | **Partially addressed (T11); Android run reported, targeted failure checks pending.** The loop propagates the results in [finding #4](TECHNICAL_AUDIT.md#4-acquire-submit-and-present-lack-failure-propagation-and-recovery). `VK_ERROR_OUT_OF_DATE_KHR` and `VK_ERROR_SURFACE_LOST_KHR` stop the current loop. Recreation remains T19. |
| Surface setup | **Open.** [Finding #8](TECHNICAL_AUDIT.md#8-surface-setup-assumes-dimensions-and-transforms-that-may-not-apply) covers surface capability checks and swapchain parameters. |
| Other Vulkan correctness | **Open.** [Findings 5–7](TECHNICAL_AUDIT.md#5-vertex-upload-has-no-explicit-dependency-for-vertex-fetch) cover vertex upload visibility, the 1× MSAA resolve path, and device negotiation. |
| Scene and components | **Open.** [Findings 9–13](TECHNICAL_AUDIT.md#4-entities-objects-and-scene-scalability) cover the disconnected entity path, component inputs and ownership, descriptor aliasing, and invalidation during scene changes. |
| Android lifecycle, memory, and assets | **Open.** [Audit section 5](TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets) covers surface ownership, main-thread waits, metrics, partial cleanup, and asset loading. |
| Performance and technical debt | **Pending measurement or follow-up.** See [mobile GPU hypotheses](TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) and [technical debt](TECHNICAL_AUDIT.md#7-technical-debt-and-architectural-direction). |

## Validation Status

- **Agent validation:** T01 option wiring and diagnostics reviewed against the source. T11 static checks covered call ordering, retry, abandoned-acquire cleanup, and teardown. T13 static checks covered allocation by actual image count, partial cleanup, matching submit/present semaphores, and preservation of slot synchronization and frame-loop waits. Verified 357 local documentation links and 25 source excerpts; parsed 30 Mermaid diagrams.
- **Developer verification pending:** T13 build and device checks, targeted T11 failures, the two remaining T01 configurations, visible output, reliable teardown and reopen, GPU performance, and packaged SPIR-V correspondence with GLSL.

### T01 Android baseline

The developer's 2026-12-06 Logcat capture confirms that `VK_LAYER_KHRONOS_validation` was active and reported `VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT`. The app reported `sync settings=VK_EXT_layer_settings, debug messenger=active`. The render loop repeatedly reached graphics submission and presentation requests. The device model, Android API level, and layer version were not supplied.

| Logcat evidence | Interpretation |
| --- | --- |
| `VUID-vkQueueSubmit-pSignalSemaphores-00067` | Slot 0 attempted to signal for image 2 using the semaphore previously passed to present image 0, before image 0 had been reacquired. Slot 1 showed the same pattern for images 1 and 3. The graphics fence does not prove the previous present wait has completed. The capture reached the layer's 10-duplicate reporting limit. |
| Repeated `vkQueuePresentKHR` → `VK_SUBOPTIMAL_KHR (1000001003)` | A success status indicating the swapchain can still be used but no longer exactly matches the surface. It is a separate observation from the semaphore VUID. |
| `WARNING-Swapchain-PreTransform` | `preTransform` was `VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR` while the surface's `currentTransform` was `VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR`. The cause of the persistent suboptimal status remains unconfirmed. |
| `WARNING-cache-file-error` | The validation layer reported an unreadable shader validation cache (`/tmp/shader_validation_cache-10449.bin`). This did not prevent the run from reaching present. |

## Next Recommended Action

Run the [T13 validation procedure](architecture/frame-lifecycle-and-synchronization.md#manual-presentation-semaphore-validation) on the target that reproduced finding #3 and record the Logcat result. Recheck teardown separately and retain the [Vulkan Guide's reuse contract](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html) for any subsequent swapchain lifecycle changes.
