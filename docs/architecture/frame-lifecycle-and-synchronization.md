# Frame Lifecycle and CPU/GPU Synchronization

[Index](../README.md) · Previous: [Swapchain, Render Targets, and Graphics Pipeline](render-targets-and-pipeline.md) · Next: [Command Buffer Recording, Caching, and Reuse](command-buffers.md)

The render thread produces work on the CPU, the graphics queue orders GPU work, and WSI presents swapchain images. Those are three different timelines. An API returning to the render thread establishes host control flow, not necessarily completion on either of the other timelines.

## As Implemented

### Resource indexing

[`Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.h#L85-L96) uses `MAX_FRAMES_IN_FLIGHT = 2`. Its [constructor](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L67-L109) creates one initially signaled fence and one acquire semaphore per slot, plus one render-finished semaphore per actual swapchain image (`SwapchainDetails::imageCount`). The synchronization objects for a swapchain are allocated once at scene initialization: two fences and `2 + N` binary semaphores for `N` images. `m_currentFrame` starts at `0`. Acquire returns a separate local image index; `m_swapChainImageIndex` is updated for `Scene::update` after an accepted present request.

| Resource | Index in this implementation | What it is used for |
| --- | --- | --- |
| `m_inFlightFences[f]` | Frame slot `f`, modulo `2` | Wait before reusing the graphics submission slot; reset and pass to the next graphics submit. |
| `m_imageAvailableSemaphores[f]` | Slot `f` | Signal from acquire; wait in the graphics submission at `VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT`. This links swapchain image availability to color attachment access. |
| `m_renderFinishedSemaphores[i]` | Swapchain image `i` | Signal from the graphics submit for `i`; wait in `vkQueuePresentKHR` for `i`. The next submit for `i` waits on the acquisition of that image before signaling this semaphore again. |
| Framebuffer and primary command buffer | Image `i` out of actual swapchain images `N` | Select `framebuffer[i]` when recording and submit `primary[i]`. |
| Secondary command buffer | Renderable and image `i` | Record the object's draw for that image's framebuffer and descriptor selection. |
| Camera and transform UBOs and set selection | Image `i`; each active object allocates its UBOs, while the set arrays are shared | Descriptor lookup uses `i`; writes also use `i`. See [descriptor aliasing across objects](descriptors-and-shaders.md#writing-descriptors). |
| Texture descriptor set | Texture loader instance | Used for every image for that object. |
| Depth and multisampled color | One instance of each shared by the framebuffers | Their use spans different values of `i`; image indices alone do not isolate those attachments. |

`MAX_FRAMES_IN_FLIGHT` limits the slots available for graphics submissions. It is not the number of swapchain images the presentation engine supplies. The resources allocated before the frame loop and their owners are listed in [Engine Lifetime](engine-lifecycle-and-ownership.md#ownership-and-dependencies).

### One frame through the source

[`Renderer::renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L114-L144) initializes the previous timestamp, sets the atomic `m_running` flag, and launches a thread if scene construction succeeded. The thread checks the flag at the start of each iteration. The result of `drawScene` determines whether to update the scene, retry, or exit the loop.

Source: [renderer.cpp, render thread body](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L121-L143).

```cpp
m_renderThread = std::thread([this] {
    while (m_running.load()) {
        const VkResult frameResult = m_scene->drawScene();
        if (frameResult == VK_TIMEOUT || frameResult == VK_NOT_READY) {
            continue;
        }
        if (frameResult != VK_SUCCESS && frameResult != VK_SUBOPTIMAL_KHR) {
            __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Render loop stopped after a frame failure");
            break;
        }

        m_scene->update(m_scene->GetDeltaDeviation(), [] (float deltaTime, Scene* scene) {
            scene->GetObject("cube")->GetTransform()->rotate({0.0f, deltaTime * glm::radians(45.0f), 0.0f});
        });

        m_fps = 1.0f / m_scene->GetDeltaDeviation();
        m_totalFrameTime = m_scene->GetDeltaDeviation();

        g_fps = m_fps;
        g_frameTime = m_scene->GetDeltaDeviation();
    }
    m_running.store(false);
});
```

On the path where the frame is accepted for presentation, [`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L296-L368) proceeds as follows:

1. **Wait and acquire.** `Scene` waits on `inFlightFence[f]` and requires `VK_SUCCESS` before calling `Swapchain::acquireNextImage` with `imageAvailable[f]`. Both calls request a 50 ms timeout per attempt. Acquire supplies a semaphore and `VK_NULL_HANDLE` for its fence. `VK_SUCCESS` and `VK_SUBOPTIMAL_KHR` deliver index `i`; the acquire semaphore is the device-side availability dependency. Getting the index is not itself a host wait for all work involving that image.
2. **Record or reuse.** Clear the scratch list of secondary handles. For each renderable, call its encoder for `i` and collect the secondary. Call `CommandBuffer::begin/end` for `i`; those functions may skip recording if the primary is already recorded. The details are in [Command Buffers](command-buffers.md#primary-recording).
3. **Submit.** Fetch `primary[i]` and select `renderFinished[i]`. `Scene` resets `inFlightFence[f]` just before submitting and requires the reset to succeed. [`CommandBuffer::submit`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L169-L188) sets `imageAvailable[f]` as a wait and `renderFinished[i]` as a signal, then submits on the graphics queue using that fence.
4. **Request presentation.** After a successful submit, `Swapchain::queuePresent` submits a `VkPresentInfoKHR` for the swapchain and `i` on the present queue. It waits on the same `renderFinished[i]` selected for the submit. Graphics and present can be the same underlying queue; their responsibilities remain distinct. See [`acquireNextImage` and `queuePresent`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L406-L435).
5. **Publish the image, advance the slot, and calculate CPU delta.** With `VK_SUCCESS` or `VK_SUBOPTIMAL_KHR` from present, `Scene` saves `i`, advances `f` modulo 2, and calculates `m_deltaTime` from the previous timestamp.
6. **Write uniforms and then apply the demo update.** Back in the render thread, `Scene::update` writes camera and model data for `i` to mapped buffers for every renderable, then calls `onUpdate`. The lambda rotates the model around Y using the elapsed time. The source places uniform writes **after** the submit and present request and the transform change **after** the upload. The next host operation does not imply that the GPU has finished or not yet begun its read. See [Transforms and Camera](transforms-and-camera.md#per-frame-upload-and-animation).

Source: [scene.cpp, per-image semaphore selection, fence reset, submit, and present](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L337-L356).

```cpp
const VkCommandBuffer commandBuffer = m_commandBuffers->GetCommandBuffer(imageIndex);
// Waiting on this image's acquire semaphore orders the prior present wait before the next signal.
const VkSemaphore renderFinished = m_renderFinishedSemaphores[imageIndex];

// Leave the slot fence untouched until the frame is ready to submit.
const VkResult resetResult = m_resetFences(device, 1, &inFlightFence);
if (resetResult != VK_SUCCESS) {
    return abortAcquiredFrame(resetResult, "vkResetFences (frame)", imageIndex);
}

const VkResult submitResult = m_commandBuffers->submit(commandBuffer, imageAvailable, renderFinished, inFlightFence);
if (submitResult != VK_SUCCESS) {
    return abortAcquiredFrame(submitResult, "vkQueueSubmit", imageIndex);
}

const VkResult presentResult = m_vulkanSwapchain->queuePresent(renderFinished, imageIndex);
if (presentResult != VK_SUCCESS && presentResult != VK_SUBOPTIMAL_KHR) {
    Util::logVkResult(presentResult, "vkQueuePresentKHR", m_currentFrame, imageIndex);
    return presentResult;
}
```

```mermaid
sequenceDiagram
    participant CPU as Native render thread
    participant GPU as Graphics queue and GPU
    participant WSI as WSI and presentation queue
    CPU->>CPU: wait successfully on inFlightFence[f] with a 50 ms timeout
    CPU->>WSI: vkAcquireNextImageKHR with imageAvailable[f] and a 50 ms timeout
    WSI-->>CPU: VK_SUCCESS or VK_SUBOPTIMAL_KHR with image index i
    CPU->>CPU: collect secondaries and record or reuse primary[i]
    CPU->>CPU: reset inFlightFence[f] successfully
    CPU->>GPU: enqueue submit of primary[i]
    par Host call order
        CPU->>WSI: queue present of i with wait on renderFinished[i]
        WSI-->>CPU: VK_SUCCESS or VK_SUBOPTIMAL_KHR
        CPU->>CPU: save i, advance slot f, and measure CPU delta
        CPU->>CPU: write camera and model UBOs for i
        CPU->>CPU: run onUpdate and rotate the quad
    and Graphics dependencies
        GPU->>GPU: wait on imageAvailable[f] for image i at color output
        GPU->>GPU: finish drawing and resolving to image i
        GPU-->>WSI: signal renderFinished[i]
        GPU->>GPU: signal inFlightFence[f] for host reuse of slot f
    and Presentation dependencies
        WSI->>WSI: process the request after its semaphore wait
    end
    Note over CPU,GPU: The UBO write has no explicit ordering against this GPU read.
```

The repeated use of `f` in the graphics lane refers to the slot captured at submit. The fragments represent the order within each path and the dependencies between them; they do not prescribe actual overlap or place the vertex shader's uniform reads after the color-output wait. The fence signals after the submission's semaphore signal. The next signal of `renderFinished[i]` depends on reacquiring and waiting for image `i`, independently of when the previous slot fence signals.

### Frame result handling

| Result | Effect on the frame |
| --- | --- |
| Fence wait expires with `VK_TIMEOUT` | Skip acquire and return to the render loop, which checks its stop flag and retries the same slot if still running. |
| Acquire returns `VK_TIMEOUT` or `VK_NOT_READY` | Retry the same slot without resetting its fence. There is no acquired image to record, submit, or update. |
| Acquire or present returns `VK_SUBOPTIMAL_KHR` | An acquired image can be drawn and presented; an accepted suboptimal present lets the loop continue. `drawScene` preserves the status if the other operations succeed. |
| Fence wait or acquire fails, including `VK_ERROR_OUT_OF_DATE_KHR` or `VK_ERROR_SURFACE_LOST_KHR` from acquire | Stop the loop without recording or submitting a frame from that attempt. |
| Acquired image index is outside the scene's per-image semaphore table | Abort the frame before indexing image resources or resetting the slot fence. |
| Fence reset or graphics submit fails | Stop without presenting. A successful reset followed by a failed submit can leave an unsignaled fence; the renderer exits instead of trying to reuse that slot. |
| Present fails, including `VK_ERROR_OUT_OF_DATE_KHR` or `VK_ERROR_SURFACE_LOST_KHR` | Stop after the accepted graphics submission. Outstanding queue work is handled by teardown. |

Retries and failures return before publishing an image index, advancing the slot, or updating uniforms, animation, or metrics. The finite timeouts let the loop check for stop requests between attempts. They do not impose a wall-clock limit on the entire frame, `join`, or the teardown device wait.

If the scene rejects an acquired index, or the reset or submit fails after a successful acquire, [`Scene::abortAcquiredFrame`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L370-L378) attempts to enqueue a wait-only batch on the graphics queue, except on device loss. When accepted, this batch gives the teardown device wait a submitted operation that consumes the acquire semaphore. The batch uses no frame fence, command buffer, or signal semaphore; the acquired image is left to swapchain teardown. A failed cleanup submit is logged alongside the original error and leaves acquire completion unconfirmed. Retirement of earlier presentation requests requires its own guarantee.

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

This example elides recording, fence resets, updates, and metrics. The final WSI-to-GPU arrow represents a dependency: the signal can complete before or after the host queues the submit. The same-image wait is already part of the graphics submission. Allocating the semaphores by image adds no host wait or extra submission to the normal frame.

### What the frame metrics measure

`computeDeltaDeviation` initializes `m_lastTime` using `std::chrono::high_resolution_clock`. After an accepted present request, `drawScene` subtracts the previous timestamp and stores the result in `std::chrono::duration<float>` in seconds. The interval includes host waiting, acquire, recording or cache lookup, submit and present calls, retries, and the work between samples. The code reports `1.0f / deltaTime` as FPS and the same delta as frame time. It does not sample GPU timestamps, count actual display presentations, or average the FPS over the UI's one-second polling interval. See [Android metric polling](android-lifecycle.md#thread-and-metrics-boundary).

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

- [Audit finding 2](../TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them): the first draw for an image may use an unwritten UBO, and subsequent writes can race a GPU reader. The transform callback also runs after the model copy.
- [Audit finding 3](../TECHNICAL_AUDIT.md#3-presentation-semaphore-reuse-relies-on-the-wrong-completion-guarantee): per-image render-finished semaphores and the acquire dependency address reuse during drawing. Final presentation retirement still requires a separate completion guarantee. See [teardown](engine-lifecycle-and-ownership.md#teardown).
- [Audit finding 4](../TECHNICAL_AUDIT.md#4-acquire-submit-and-present-lack-failure-propagation-and-recovery): the frame loop now propagates results and stops on surface loss or an out-of-date swapchain. Drawing can resume only through a new renderer on the current Android lifecycle path; in-place swapchain recreation remains pending.

### Manual frame-result validation

1. With the [Debug validation opt-in](engine-lifecycle-and-ownership.md#manual-debug-validation-in-android-studio), open **Zenith backend** and filter Logcat for `ZenithVK`. Check that draws continue after `VK_SUBOPTIMAL_KHR` and record any validation errors.
2. Resize or otherwise recreate the surface, then exit and reopen the viewport. If the driver reports `VK_ERROR_OUT_OF_DATE_KHR` or `VK_ERROR_SURFACE_LOST_KHR`, look for the operation result followed by `Render loop stopped after a frame failure`. An acquire failure must not reach command recording or fence reset. A present failure follows a successful submit but must not trigger another frame on that renderer.
3. To check rare errors with a temporary Debug-only fault injection, skip the selected Vulkan call when substituting its result; changing a result after a successful call leaves its synchronization effects in place. Inject a fence or acquire timeout and confirm the next attempt uses the same slot without an intervening fence reset, scene update, or metric sample. With a successful acquire, inject `VK_ERROR_OUT_OF_HOST_MEMORY` in the fence reset or graphics submit and confirm the loop stops without presenting. The only cleanup batch for that frame waits on the acquire semaphore without using the slot fence.

### Manual presentation semaphore validation

1. Use the same Android target as the T01/T11 runs with the Khronos layer and synchronization validation active. Start a fresh app process and capture Logcat before opening **Zenith backend** to include the first frames, before any duplicate-message suppression.
2. Let the renderer submit and present through repeated reacquisitions. Prefer the configuration that reproduced the issue with more images than slots. Use `slot` and `image` in frame diagnostics when available, or inspect them and `renderFinished` in the debugger. A given image should select the same semaphore across slots, and distinct images should select different semaphores.
3. Expect no `VUID-vkQueueSubmit-pSignalSemaphores-00067` during sustained rendering through those reacquisitions. Record separately any `VK_SUBOPTIMAL_KHR`, transform warnings, or teardown errors observed when exiting and reopening. The semaphore reuse check covers drawing; shutdown and swapchain recreation have separate lifetime contracts.
4. To exercise partial initialization in a Debug-only fault injection, skip a render-finished `vkCreateSemaphore` call after at least one render-finished semaphore has been created and return `VK_ERROR_OUT_OF_HOST_MEMORY` instead. Confirm that `Scene` destroys the already-created synchronization handles, reports the failed operation, and no render thread starts.

Validation is not a measurement of frame cost and may not detect host writes to a mapped buffer. Use a CPU trace for frame blocking, GPU timings for execution cost, and presentation statistics for display pacing. Collect performance baselines with validation and verbose diagnostics disabled. The timelines above contain no measured durations.

## Future Considerations

An explicit presentation completion mechanism can cover teardown and swapchain recreation, where an image may never be reacquired. UBO publication before the consuming submit and a guard against overwriting an in-use range can preserve mapped memory and cached commands.
