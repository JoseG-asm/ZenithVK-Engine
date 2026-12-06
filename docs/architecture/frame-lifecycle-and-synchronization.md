# Frame Lifecycle and CPU/GPU Synchronization

[Index](../README.md) · Previous: [Swapchain, Render Targets, and Graphics Pipeline](render-targets-and-pipeline.md) · Next: [Command Buffer Recording, Caching, and Reuse](command-buffers.md)

The render thread produces work on the CPU, the graphics queue orders GPU work, and WSI presents swapchain images. Those are three different timelines. An API returning to the render thread establishes host control flow, not necessarily completion on either of the other timelines.

## As Implemented

### Resource indexing

[`Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.h) uses `MAX_FRAMES_IN_FLIGHT = 2`. Its [constructor](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L69-L111) creates one initially signaled fence and one acquire semaphore per slot, plus one render-finished semaphore per actual swapchain image (`SwapchainDetails::imageCount`). A scene owns two fences and `2 + N` binary semaphores for `N` images. `m_currentFrame` starts at `0`; acquire produces a separate local image index.

| Resource | Index in this implementation | What it is used for |
| --- | --- | --- |
| `m_inFlightFences[f]` | Frame slot `f`, modulo `2` | Wait before reusing the graphics submission slot; reset and pass to the next graphics submit. |
| `m_submittedImages[f]` | Frame slot `f` | Identifies the image last submitted on that slot when completion has not yet been observed. A successful fence wait clears the association before that fence can be reused. |
| `m_imageAvailableSemaphores[f]` | Slot `f` | Signal from acquire; wait in the graphics submission at `VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT`. This links swapchain image availability to color attachment access. |
| `m_renderFinishedSemaphores[i]` | Swapchain image `i` | Signal from the graphics submit for `i`; wait in `vkQueuePresentKHR` for `i`. The next submit for `i` waits on the acquisition of that image before signaling this semaphore again. |
| Framebuffer and primary command buffer | Image `i` out of actual swapchain images `N` | Select `framebuffer[i]` when recording and submit `primary[i]`. |
| Secondary command buffer | Renderable and image `i` | Record the object's draw for that image's framebuffer and descriptor selection. |
| Camera and transform UBOs and set selection | Image `i`; each active object allocates its UBOs, while the set arrays are shared | Descriptor lookup uses `i`; writes also use `i`. See [descriptor aliasing across objects](descriptors-and-shaders.md#writing-descriptors). |
| Texture descriptor set | Texture loader instance | Used for every image for that object. |
| Depth and multisampled color | One instance of each shared by the framebuffers | Their use spans different values of `i`; image indices alone do not isolate those attachments. |

`MAX_FRAMES_IN_FLIGHT` limits the slots available for graphics submissions. It is not the number of swapchain images the presentation engine supplies. The resources allocated before the frame loop and their owners are listed in [Engine Lifetime](engine-lifecycle-and-ownership.md#ownership-and-dependencies).

### One frame through the source

[`Renderer::renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L138-L170) launches the frame thread after initialization. It provides the demo's update callback to `drawScene`, checks the atomic stop flag, and publishes a frame interval only after an accepted present request.

Source: [renderer.cpp, frame results and interval publication](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L152-L166).

```cpp
while (m_running.load()) {
    const TraceSection trace("ZenithVK frame");
    const VkResult frameResult = m_scene->drawScene(m_running, updateScene);
    if (frameResult == VK_TIMEOUT || frameResult == VK_NOT_READY) {
        continue;
    }
    if (frameResult != VK_SUCCESS && frameResult != VK_SUBOPTIMAL_KHR) {
        __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Render loop stopped after a frame failure");
        break;
    }

    const auto now = Clock::now();
    g_frameTime.store(std::chrono::duration<float>(now - lastFrame).count(), std::memory_order_relaxed);
    lastFrame = now;
}
```

On the path where the frame is accepted for presentation, [`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L294-L379) proceeds as follows:

1. **Wait and acquire.** `Scene` waits on `inFlightFence[f]`, clears the tracking entry for that slot, and calls `Swapchain::acquireNextImage` with `imageAvailable[f]`. Both waits request 50 ms per attempt. `VK_SUCCESS` and `VK_SUBOPTIMAL_KHR` provide index `i`.
2. **Wait for the prior reader and publish uniforms.** If another slot still tracks `i`, wait on that slot's graphics fence and clear its tracking entry. Then run `onUpdate` to advance the demo transform and write the camera/model UBOs for `i`. If no slot tracks `i`, no additional fence wait is needed. This wait also proves the previous primary and secondaries for `i` have completed before recording or submission.
3. **Record or reuse.** Collect the secondaries and prepare `primary[i]`. The [command cache](command-buffers.md#primary-recording) can keep its recordings when only the mapped bytes change.
4. **Submit.** Reset `inFlightFence[f]` immediately before [`CommandBuffer::submit`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L169-L188). Submit `primary[i]` with a wait on `imageAvailable[f]` and a signal of `renderFinished[i]`. A successful submit records `i` against slot `f` before present.
5. **Request presentation.** [`Swapchain::queuePresent`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L421-L435) passes `i` and `renderFinished[i]` to the present queue. With `VK_SUCCESS` or `VK_SUBOPTIMAL_KHR`, `Scene` advances the slot and `Renderer` publishes the elapsed CPU interval.

Source: [scene.cpp, wait for the image's previous graphics submission](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L328-L332).

```cpp
// The acquire semaphore orders GPU access, not host writes to the image's UBOs.
const VkResult imageWaitResult = waitForImageSubmission(imageIndex, running);
if (imageWaitResult != VK_SUCCESS) {
    return abortAcquiredFrame(imageWaitResult, "vkWaitForFences (previous image submission)", imageIndex);
}
```

```mermaid
sequenceDiagram
    participant CPU as Native render thread
    participant GPU as Graphics queue and GPU
    participant WSI as WSI and presentation queue
    CPU->>CPU: wait successfully on inFlightFence[f], then clear the slot association
    CPU->>WSI: vkAcquireNextImageKHR with imageAvailable[f] and a 50 ms timeout
    WSI-->>CPU: VK_SUCCESS or VK_SUBOPTIMAL_KHR with image index i
    opt Another slot still tracks image i
        CPU->>CPU: wait for that slot's submission fence, then clear its image association
    end
    CPU->>CPU: run onUpdate and write camera and model UBOs for i
    CPU->>CPU: collect secondaries and record or reuse primary[i]
    CPU->>CPU: reset inFlightFence[f] successfully
    CPU->>GPU: enqueue submit of primary[i]
    CPU->>CPU: track image i against slot f after successful submit
    par Host call order
        CPU->>WSI: queue present of i with wait on renderFinished[i]
        WSI-->>CPU: VK_SUCCESS or VK_SUBOPTIMAL_KHR
        CPU->>CPU: advance slot f and publish CPU interval
    and Graphics dependencies
        GPU->>GPU: wait on imageAvailable[f] for image i at color output
        GPU->>GPU: finish drawing and resolving to image i
        GPU-->>WSI: signal renderFinished[i]
        GPU->>GPU: signal inFlightFence[f] for host reuse of slot f
    and Presentation dependencies
        WSI->>WSI: process the request after its semaphore wait
    end
    Note over CPU,GPU: Host writes precede the successful submit that consumes them.
```

The fragments represent host call order and GPU/WSI dependencies; vertex shader reads need not wait at the color-output stage. The host submissions establish visibility of the coherent writes made before submit. The next signal of `renderFinished[i]` depends on acquiring and waiting for image `i`, independently of the host wait that protects its UBOs.

### Frame result handling

| Result | Effect on the frame |
| --- | --- |
| Fence wait expires with `VK_TIMEOUT` | Skip acquire and return to the render loop, which checks its stop flag and retries the same slot if still running. |
| Acquire returns `VK_TIMEOUT` or `VK_NOT_READY` | Retry the same slot without resetting its fence. There is no acquired image to record, submit, or update. |
| Acquire or present returns `VK_SUBOPTIMAL_KHR` | An acquired image can be drawn and presented; an accepted suboptimal present lets the loop continue. `drawScene` preserves the status if the other operations succeed. |
| Fence wait or acquire fails, including `VK_ERROR_OUT_OF_DATE_KHR` or `VK_ERROR_SURFACE_LOST_KHR` from acquire | Stop the loop without recording or submitting a frame from that attempt. |
| Acquired image index is outside the scene's per-image semaphore table | Abort the frame before indexing image resources or resetting the slot fence. |
| Wait for the previous submission for `i` times out | Retry its fence wait while running, retaining the current acquisition. If the wait times out after a stop request, leave the acquisition through the abort path. |
| Prior-image wait fails or frame preparation throws | Stop before resetting the slot fence or submitting the draw. Release the acquire dependency through the wait-only cleanup when possible. |
| Fence reset or graphics submit fails | Stop without presenting. A successful reset followed by a failed submit can leave an unsignaled fence; the renderer exits instead of trying to reuse that slot. |
| Present fails, including `VK_ERROR_OUT_OF_DATE_KHR` or `VK_ERROR_SURFACE_LOST_KHR` | Stop after the accepted graphics submission. Outstanding queue work is handled by teardown. |

Retries before acquire leave uniforms and animation untouched. An error after publication but before an accepted present leaves no new metric sample or slot advance. Finite waits let the loop check for stop requests; they do not bound `join` or the teardown device wait.

When dropping an acquired image before a successful graphics submit, [`Scene::abortAcquiredFrame`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L401-L409) attempts to enqueue a wait-only batch except on device loss. When accepted, this batch gives the teardown device wait a submitted operation that consumes the acquire semaphore. The batch uses no frame fence, command buffer, or signal semaphore; the acquired image is left to swapchain teardown. A failed cleanup submit is logged and leaves acquire completion unconfirmed. Retirement of earlier presentations requires its own guarantee.

### Debug frame diagnostics

`Scene` logs frame-stopping results under `ZenithVK` with the failing operation, `slot=f`, and `image=i` when the current attempt acquired one. A fence wait or a failed acquire uses `image=unavailable`. The renderer also logs the loop exit on a frame error and any non-success result from its teardown `vkDeviceWaitIdle`, regardless of build variant.

The [Debug opt-in](engine-lifecycle-and-ownership.md#debug-validation) also logs `VK_TIMEOUT`, `VK_NOT_READY`, and `VK_SUBOPTIMAL_KHR`. Application result logs work even without the Khronos layer; `VK_SUCCESS` produces no entry. Layer messages such as `VUID-*` and `SYNC-HAZARD-*` describe validation failures, while application result logs report what the Vulkan calls returned.

### Two slots and independent image indices

For a **hypothetical** swapchain with `N = 3`, four successful acquisitions could return images `2`, `0`, `1`, and `2`. The CPU submission slots are `0`, `1`, `0`, and `1`, regardless of the order in which WSI returns images. Slot 0 serves both images 2 and 1, each with its own render-finished semaphore. Image 2 uses `renderFinished[2]` in both slots.

```mermaid
sequenceDiagram
    participant CPU as Native render thread
    participant GPU as Graphics queue and GPU
    participant WSI as WSI and presentation queue
    Note over CPU,WSI: Example only: two slots and three swapchain images
    CPU->>CPU: wait successfully on slot 0 fence, initially signaled
    CPU->>WSI: acquire with imageAvailable[0] and finite timeout
    WSI-->>CPU: i = 2
    CPU->>GPU: submit primary[2] waiting on imageAvailable[0] and signaling renderFinished[2]
    CPU->>WSI: enqueue present of image 2 waiting on renderFinished[2]
    CPU->>CPU: wait successfully on slot 1 fence, initially signaled
    CPU->>WSI: acquire with imageAvailable[1] and finite timeout
    WSI-->>CPU: i = 0
    CPU->>GPU: submit primary[0] waiting on imageAvailable[1] and signaling renderFinished[0]
    CPU->>WSI: enqueue present of image 0 waiting on renderFinished[0]
    CPU->>CPU: wait successfully on slot 0 fence before reusing slot 0
    CPU->>WSI: acquire with imageAvailable[0] and finite timeout
    WSI-->>CPU: i = 1
    CPU->>GPU: submit primary[1] waiting on imageAvailable[0] and signaling renderFinished[1]
    CPU->>WSI: enqueue present of image 1 waiting on renderFinished[1]
    CPU->>CPU: wait successfully on slot 1 fence before reusing slot 1
    CPU->>WSI: acquire with imageAvailable[1] and finite timeout
    WSI-->>CPU: i = 2 again
    CPU->>GPU: submit primary[2] waiting on imageAvailable[1] and signaling renderFinished[2]
    WSI-->>GPU: acquire signal for image 2 after its previous presentation wait
    GPU->>GPU: wait on imageAvailable[1] before signaling renderFinished[2] again
    CPU->>WSI: enqueue present of image 2 waiting on renderFinished[2]
```

This example elides recording, fence resets, updates, and metrics. At the fourth acquire, the previous graphics submission for image 2 has already been observed complete during slot 0 reuse. If image 1 were acquired instead while slot 0 still tracks its submission, the host would wait on slot 0 before writing its UBOs. The WSI-to-GPU arrow represents the separate acquire dependency already present in the graphics submit; the per-image presentation semaphores require no additional queue or device wait.

### What the frame metrics measure

`Renderer` samples `std::chrono::steady_clock` after each accepted present request and publishes the elapsed seconds since the last sample through a relaxed atomic `float`. The first interval starts at thread entry. The renderer publishes zero before the first sample and when the thread exits. FPS derives from the interval, which includes host waits, acquire, UBO work, recording or cache lookup, submit, present calls, and retries. It is neither GPU execution time nor a count of displayed frames.

### CPU trace and GPU baseline

Record an Android Studio System Trace from opening the backend through sustained rendering and exit. Find `ZenithVK initialize` and `ZenithVK teardown` on the main thread and `ZenithVK frame` on the native thread. Each frame slice covers one attempt, including time blocked in Vulkan; the published interval can span multiple attempts. The native trace calls are gated by `ATrace_isEnabled()`.

For comparisons, record the device, API level, swapchain extent, image count, present mode, and sample count. Collect a CPU trace and, when available, a device GPU trace or counters with validation and verbose diagnostics disabled. GPU execution time, attachment bandwidth, and display pacing need separate evidence. Native Vulkan timestamp collection is pending.

## Vulkan Contract

| Mechanism | What it establishes | What still needs a separate guarantee |
| --- | --- | --- |
| Submit fence and `vkWaitForFences` | Completion of the graphics submission associated with the fence, after a successful wait. This includes consumption of the slot's acquire semaphore by that submission, so it can be used again for a future acquire. | Completion of presentation or another submission associated with an image/resource; a successful next submit after resetting the fence. |
| Acquire semaphore | Availability of the acquired swapchain image when the consuming queue waits at the appropriate pipeline stage. | A host wait for previous shader reads of a mapped buffer, or validity of an image index on an acquire error. Current acquire does not signal a fence for the host. |
| Submit signal `renderFinished[i]` consumed by `vkQueuePresentKHR` | Presentation waits for the resolved image `i` to be produced. On reuse, the next graphics submit for `i` waits for that image's acquisition before signaling `renderFinished[i]` again. | Completion of the last presentation when there will be no subsequent acquire for `i`, such as on shutdown. |
| Coherent mapped memory | No explicit flush is needed for coherent host writes. | Wait for prior readers before overwriting data and finish host writes before submitting the GPU work meant to consume them. Coherence is not a scheduling dependency. |
| `vkDeviceWaitIdle` during teardown | A successful return waits for the device queue work covered by the call. Joining the render thread first prevents further submissions from it. | A presentation fence for retiring WSI resources. Frame-loop timeouts do not bound this device wait. |

For a valid frame, the chosen primary and secondaries must describe the acquired image, referenced resources must stay valid until execution completes, and host writes intended for the draw must already be published. Reacquiring **the same image** and waiting on its acquire semaphore or fence establishes that the previous presentation operation for that image has completed its semaphore wait. An unrelated slot fence or the returned image index alone cannot substitute for that proof.

Vulkan references: [vkAcquireNextImageKHR](https://docs.vulkan.org/refpages/latest/refpages/source/vkAcquireNextImageKHR.html), [vkQueueSubmit](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueueSubmit.html), [vkQueuePresentKHR](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueuePresentKHR.html), and [Swapchain Semaphore Reuse](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html).

## Inferred Intent

Two slots let the render thread prepare and enqueue work without waiting for the whole device on every frame. Resource indexing by image for framebuffer-dependent commands and uniforms avoids reproducing the entire render target set per slot. Combining them requires clarity about whether a particular resource belongs to the graphics submission, the acquired image, or the WSI use of that image. More overlap is not automatically lower latency, and the current slot count is not a profiling result.

## Known Issues and Validation

- [Audit finding 2](../TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them): the active frame now waits for a tracked reader and writes the updated transform before every consuming submit, including the first draw for each image. Validate the ordering in a native debugger; the layer may not see writes to persistent mappings.
- [Audit finding 3](../TECHNICAL_AUDIT.md#3-presentation-semaphore-reuse-relies-on-the-wrong-completion-guarantee): per-image render-finished semaphores and the acquire dependency address reuse during drawing. Final presentation retirement still requires a separate completion guarantee. See [teardown](engine-lifecycle-and-ownership.md#teardown).
- [Audit finding 4](../TECHNICAL_AUDIT.md#4-acquire-submit-and-present-lack-failure-propagation-and-recovery): the frame loop now propagates results and stops on surface loss or an out-of-date swapchain. Drawing can resume only through a new renderer on the current Android lifecycle path; in-place swapchain recreation remains pending.

### Manual frame-result validation

1. With the [Debug validation opt-in](engine-lifecycle-and-ownership.md#manual-debug-validation-in-android-studio), open **Zenith backend** and filter Logcat for `ZenithVK`. Check that draws continue after `VK_SUBOPTIMAL_KHR` and record any validation errors.
2. Resize or otherwise recreate the surface, then exit and reopen the viewport. If the driver reports `VK_ERROR_OUT_OF_DATE_KHR` or `VK_ERROR_SURFACE_LOST_KHR`, look for the operation result followed by `Render loop stopped after a frame failure`. An acquire failure must not reach command recording or fence reset. A present failure follows a successful submit but must not trigger another frame on that renderer.
3. To check rare errors with a temporary Debug-only fault injection, skip the selected Vulkan call when substituting its result; changing a result after a successful call leaves its synchronization effects in place. Inject a fence or acquire timeout and confirm the next attempt uses the same slot without an intervening fence reset, scene update, or metric sample. With a successful acquire, inject `VK_ERROR_OUT_OF_HOST_MEMORY` in the fence reset or graphics submit and confirm the loop stops without presenting. The only cleanup batch for that frame waits on the acquire semaphore without using the slot fence.
4. With a native breakpoint at `Scene::updateUniforms`, verify writes target the acquired image before the fence reset and submit. On reacquiring an image still tracked by the other slot, verify its graphics fence wait succeeds before those writes.
5. If injecting a previous-image fence timeout, request shutdown during the retry and confirm that the loop drains the acquire dependency without resetting the current slot's fence. To exercise the C++ error path, throw from the Debug demo callback after acquire and confirm the same cleanup and a logged frame failure.

### Manual presentation semaphore validation

1. Use the same Android target as the T01/T11 runs with the Khronos layer and synchronization validation active. Start a fresh app process and capture Logcat before opening **Zenith backend** to include the first frames, before any duplicate-message suppression.
2. Let the renderer submit and present through repeated reacquisitions. Prefer the configuration that reproduced the issue with more images than slots. Use `slot` and `image` in frame diagnostics when available, or inspect them and `renderFinished` in the debugger. A given image should select the same semaphore across slots, and distinct images should select different semaphores.
3. Expect no `VUID-vkQueueSubmit-pSignalSemaphores-00067` during sustained rendering through those reacquisitions. Record separately any `VK_SUBOPTIMAL_KHR`, transform warnings, or teardown errors observed when exiting and reopening. The semaphore reuse check covers drawing; shutdown and swapchain recreation have separate lifetime contracts.
4. To exercise partial initialization in a Debug-only fault injection, skip a render-finished `vkCreateSemaphore` call after at least one render-finished semaphore has been created and return `VK_ERROR_OUT_OF_HOST_MEMORY` instead. Confirm that `Scene` destroys the already-created synchronization handles, reports the failed operation, and no render thread starts.

Validation is not a measurement of frame cost and may not detect host writes to a mapped buffer. Use a CPU trace for frame blocking, GPU timings for execution cost, and presentation statistics for display pacing. Collect performance baselines with validation and verbose diagnostics disabled. The timelines above contain no measured durations.

## Future Considerations

An explicit presentation completion mechanism can cover teardown and swapchain recreation, where an image may never be reacquired. Measure the frequency of the per-image host fence wait before considering a different UBO allocation strategy.
