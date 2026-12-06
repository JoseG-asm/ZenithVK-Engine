# Frame Lifecycle and CPU/GPU Synchronization

[Index](../README.md) · Previous: [Swapchain, Render Targets, and Graphics Pipeline](render-targets-and-pipeline.md) · Next: [Command Buffer Recording, Caching, and Reuse](command-buffers.md)

The render thread produces work on the CPU, the graphics queue orders GPU work, and WSI presents swapchain images. Those are three different timelines. An API returning to the render thread establishes host control flow, not necessarily completion on either of the other timelines.

## As Implemented

### Resource indexing

[`Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.h#L68-L89) uses `MAX_FRAMES_IN_FLIGHT = 2`. Its [constructor](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L67-L81) creates a fence and two binary semaphores for each slot, with the fences initially signaled so the first wait does not depend on an earlier submission. `m_currentFrame` starts at `0`. Acquire returns a separate local image index; `m_swapChainImageIndex` is updated for `Scene::update` after an accepted present request.

| Resource | Index in this implementation | What it is used for |
| --- | --- | --- |
| `m_inFlightFences[f]` | Frame slot `f`, modulo `2` | Wait before reusing the graphics submission slot; reset and pass to the next graphics submit. |
| `m_imageAvailableSemaphores[f]` | Slot `f` | Signal from acquire; wait in the graphics submission at `VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT`. This links swapchain image availability to color attachment access. |
| `m_renderFinishedSemaphores[f]` | Slot `f` **in the source** | Signal from graphics submit; wait in `vkQueuePresentKHR`. Its safe reuse requires a presentation guarantee that the slot fence alone does not provide. |
| Framebuffer and primary command buffer | Image `i` out of actual swapchain images `N` | Select `framebuffer[i]` when recording and submit `primary[i]`. |
| Secondary command buffer | Renderable and image `i` | Record the object's draw for that image's framebuffer and descriptor selection. |
| Camera and transform UBOs and set selection | Image `i`; each active object allocates its UBOs, while the set arrays are shared | Descriptor lookup uses `i`; writes also use `i`. See [descriptor aliasing across objects](descriptors-and-shaders.md#writing-descriptors). |
| Texture descriptor set | Texture loader instance | Used for every image for that object. |
| Depth and multisampled color | One instance of each shared by the framebuffers | Their use spans different values of `i`; image indices alone do not isolate those attachments. |

`MAX_FRAMES_IN_FLIGHT` limits the slots available for graphics submissions. It is not the number of swapchain images the presentation engine supplies. The resources allocated before the frame loop and their owners are listed in [Engine Lifetime](engine-lifecycle-and-ownership.md#ownership-and-dependencies).

### One frame through the source

[`Renderer::renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L108-L134) initializes the previous timestamp, sets the atomic `m_running` flag, and launches a thread. The thread checks the flag at the start of each iteration. The result of `drawScene` determines whether to update the scene, retry, or exit the loop.

Source: [renderer.cpp, render thread body](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L111-L133).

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

On the path where the frame is accepted for presentation, [`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L257-L325) proceeds as follows:

1. **Wait and acquire.** `Scene` waits on `inFlightFence[f]` and requires `VK_SUCCESS` before calling `Swapchain::acquireNextImage` with `imageAvailable[f]`. Both calls request a 50 ms timeout per attempt. Acquire supplies a semaphore and `VK_NULL_HANDLE` for its fence. `VK_SUCCESS` and `VK_SUBOPTIMAL_KHR` deliver index `i`; the acquire semaphore is the device-side availability dependency. Getting the index is not itself a host wait for all work involving that image.
2. **Record or reuse.** Clear the scratch list of secondary handles. For each renderable, call its encoder for `i` and collect the secondary. Call `CommandBuffer::begin/end` for `i`; those functions may skip recording if the primary is already recorded. The details are in [Command Buffers](command-buffers.md#primary-recording).
3. **Submit.** Fetch `primary[i]`. `Scene` resets `inFlightFence[f]` just before submitting and requires the reset to succeed. [`CommandBuffer::submit`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L169-L188) sets `imageAvailable[f]` as a wait and `renderFinished[f]` as a signal, then submits on the graphics queue using that fence.
4. **Request presentation.** After a successful submit, `Swapchain::queuePresent` submits a `VkPresentInfoKHR` for the swapchain and `i` on the present queue. It specifies `renderFinished[f]` as a wait. Graphics and present can be the same underlying queue; their responsibilities remain distinct. See [`acquireNextImage` and `queuePresent`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L406-L435).
5. **Publish the image, advance the slot, and calculate CPU delta.** With `VK_SUCCESS` or `VK_SUBOPTIMAL_KHR` from present, `Scene` saves `i`, advances `f` modulo 2, and calculates `m_deltaTime` from the previous timestamp.
6. **Write uniforms and then apply the demo update.** Back in the render thread, `Scene::update` writes camera and model data for `i` to mapped buffers for every renderable, then calls `onUpdate`. The lambda rotates the model around Y using the elapsed time. The source places uniform writes **after** the submit and present request and the transform change **after** the upload. The next host operation does not imply that the GPU has finished or not yet begun its read. See [Transforms and Camera](transforms-and-camera.md#per-frame-upload-and-animation).

Source: [scene.cpp, fence reset, submission, and presentation checks](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L298-L313).

```cpp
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
        CPU->>WSI: queue present of i with wait on renderFinished[f]
        WSI-->>CPU: VK_SUCCESS or VK_SUBOPTIMAL_KHR
        CPU->>CPU: save i, advance slot f, and measure CPU delta
        CPU->>CPU: write camera and model UBOs for i
        CPU->>CPU: run onUpdate and rotate the quad
    and Graphics dependencies
        GPU->>GPU: wait on imageAvailable[f] at color output
        GPU->>GPU: finish drawing and resolving to image i
        GPU-->>WSI: signal renderFinished[f]
        GPU->>GPU: signal inFlightFence[f] for host reuse of slot f
    and Presentation dependencies
        WSI->>WSI: process the request after its semaphore wait
    end
    Note over CPU,GPU: The UBO write has no explicit ordering against this GPU read.
```

The repeated use of `f` in the graphics lane refers to the slot captured at submit. The fragments represent the order within each path and the dependencies between them; they do not prescribe actual overlap or place the vertex shader's uniform reads after the color-output wait. The fence signals after the submission's semaphore signal, but there is no edge from the fence to completion of WSI's wait. The host can continue after the present call without either completion guarantee.

### Frame result handling

| Result | Effect on the frame |
| --- | --- |
| Fence wait expires with `VK_TIMEOUT` | Skip acquire and return to the render loop, which checks its stop flag and retries the same slot if still running. |
| Acquire returns `VK_TIMEOUT` or `VK_NOT_READY` | Retry the same slot without resetting its fence. There is no acquired image to record, submit, or update. |
| Acquire or present returns `VK_SUBOPTIMAL_KHR` | An acquired image can be drawn and presented; an accepted suboptimal present lets the loop continue. `drawScene` preserves the status if the other operations succeed. |
| Fence wait or acquire fails, including `VK_ERROR_OUT_OF_DATE_KHR` or `VK_ERROR_SURFACE_LOST_KHR` from acquire | Stop the loop without recording or submitting a frame from that attempt. |
| Fence reset or graphics submit fails | Stop without presenting. A successful reset followed by a failed submit can leave an unsignaled fence; the renderer exits instead of trying to reuse that slot. |
| Present fails, including `VK_ERROR_OUT_OF_DATE_KHR` or `VK_ERROR_SURFACE_LOST_KHR` | Stop after the accepted graphics submission. Outstanding queue work is handled by teardown. |

Retries and failures return before publishing an image index, advancing the slot, or updating uniforms, animation, or metrics. The finite timeouts let the loop check for stop requests between attempts. They do not impose a wall-clock limit on the entire frame, `join`, or the teardown device wait.

After a successful acquire followed by a reset or submit error, [`Scene::abortAcquiredFrame`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L327-L335) attempts to enqueue a wait-only batch on the graphics queue, except on device loss. When accepted, this batch gives the teardown device wait a submitted operation that consumes the acquire semaphore. The batch uses no frame fence, command buffer, or signal semaphore; the acquired image is left to swapchain teardown. A failed cleanup submit is logged alongside the original error and leaves acquire completion unconfirmed. Retirement of earlier presentation requests requires its own guarantee.

### Debug frame diagnostics

`Scene` logs frame-stopping results under `ZenithVK` with the failing operation, `slot=f`, and `image=i` when the current attempt acquired one. A fence wait or a failed acquire uses `image=unavailable`. The renderer also logs the loop exit on a frame error and any non-success result from its teardown `vkDeviceWaitIdle`, regardless of build variant.

The [Debug opt-in](engine-lifecycle-and-ownership.md#debug-validation) also logs `VK_TIMEOUT`, `VK_NOT_READY`, and `VK_SUBOPTIMAL_KHR`. Application result logs work even without the Khronos layer; `VK_SUCCESS` produces no entry. Layer messages such as `VUID-*` and `SYNC-HAZARD-*` describe validation failures, while application result logs report what the Vulkan calls returned.

### Two slots and independent image indices

For a **hypothetical** swapchain with `N = 3`, the first three successful acquisitions could return images `2`, `0`, and `1`. These are example indices, not a required WSI sequence. The CPU submission slots are `0`, `1`, and `0`, regardless of that order.

```mermaid
sequenceDiagram
    participant CPU as Native render thread
    participant GPU as Graphics queue and GPU
    participant WSI as WSI and presentation queue
    Note over CPU,WSI: Example only: two slots and three swapchain images
    CPU->>CPU: wait successfully on slot 0 fence, initially signaled
    CPU->>WSI: acquire with imageAvailable[0] and finite timeout
    WSI-->>CPU: i = 2
    CPU->>GPU: submit primary[2] with slot 0 fence and signals
    CPU->>WSI: enqueue present of image 2 using renderFinished[0]
    CPU->>CPU: wait successfully on slot 1 fence, initially signaled
    CPU->>WSI: acquire with imageAvailable[1] and finite timeout
    WSI-->>CPU: i = 0
    CPU->>GPU: submit primary[0] with slot 1 fence and signals
    CPU->>WSI: enqueue present of image 0 using renderFinished[1]
    CPU->>CPU: wait successfully on slot 0 fence before reusing slot 0
    Note over CPU,WSI: Slot 0 fence does not prove that WSI consumed renderFinished[0].
    CPU->>WSI: acquire with imageAvailable[0] and finite timeout
    WSI-->>CPU: i = 1
    CPU->>GPU: submit primary[1] with slot 0 fence and signals
    CPU->>WSI: enqueue present of image 1 using renderFinished[0]
```

This example assumes successful fence operations, acquires, submits, and present requests, and elides recording, fence resets, updates, and metrics to expose the reuse of slot 0 for two different images. The host can submit slot 1 before waiting again on slot 0, subject to acquire and the device's actual progress.

### What the frame metrics measure

`computeDeltaDeviation` initializes `m_lastTime` using `std::chrono::high_resolution_clock`. After an accepted present request, `drawScene` subtracts the previous timestamp and stores the result in `std::chrono::duration<float>` in seconds. The interval includes host waiting, acquire, recording or cache lookup, submit and present calls, retries, and the work between samples. The code reports `1.0f / deltaTime` as FPS and the same delta as frame time. It does not sample GPU timestamps, count actual display presentations, or average the FPS over the UI's one-second polling interval. See [Android metric polling](android-lifecycle.md#thread-and-metrics-boundary).

## Vulkan Contract

| Mechanism | What it establishes | What still needs a separate guarantee |
| --- | --- | --- |
| Submit fence and `vkWaitForFences` | Completion of the graphics submission associated with the fence, after a successful wait. This includes consumption of the slot's acquire semaphore by that submission, so it can be used again for a future acquire. | Completion of presentation or another submission associated with an image/resource; a successful next submit after resetting the fence. |
| Acquire semaphore | Availability of the acquired swapchain image when the consuming queue waits at the appropriate pipeline stage. | A host wait for previous shader reads of a mapped buffer, or validity of an image index on an acquire error. Current acquire does not signal a fence for the host. |
| Submit signal consumed by `vkQueuePresentKHR` | Presentation waits for the resolved image to be produced. | Safe resignal of the binary semaphore: a previous presentation must have consumed the wait. A submit fence or the return from `vkQueuePresentKHR` alone does not establish that. |
| Coherent mapped memory | No explicit flush is needed for coherent host writes. | Wait for prior readers before overwriting data and finish host writes before submitting the GPU work meant to consume them. Coherence is not a scheduling dependency. |
| `vkDeviceWaitIdle` during teardown | A successful return waits for the device queue work covered by the call. Joining the render thread first prevents further submissions from it. | A presentation fence for retiring WSI resources. Frame-loop timeouts do not bound this device wait. |

For a valid frame, the chosen primary and secondaries must describe the acquired image, referenced resources must stay valid until execution completes, and host writes intended for the draw must already be published. Reacquiring **the same image** and waiting on its acquire semaphore or fence establishes that the previous presentation operation for that image has completed its semaphore wait. An unrelated slot fence or the returned image index alone cannot substitute for that proof.

Vulkan references: [vkAcquireNextImageKHR](https://docs.vulkan.org/refpages/latest/refpages/source/vkAcquireNextImageKHR.html), [vkQueueSubmit](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueueSubmit.html), [vkQueuePresentKHR](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueuePresentKHR.html), and [Swapchain Semaphore Reuse](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html).

## Inferred Intent

Two slots let the render thread prepare and enqueue work without waiting for the whole device on every frame. Resource indexing by image for framebuffer-dependent commands and uniforms avoids reproducing the entire render target set per slot. Combining them requires clarity about whether a particular resource belongs to the graphics submission, the acquired image, or the WSI use of that image. More overlap is not automatically lower latency, and the current slot count is not a profiling result.

## Known Issues and Validation

- [Audit finding 2](../TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them): the first draw for an image may use an unwritten UBO, and subsequent writes can race a GPU reader. The transform callback also runs after the model copy.
- [Audit finding 3](../TECHNICAL_AUDIT.md#3-presentation-semaphore-reuse-relies-on-the-wrong-completion-guarantee): the presentation wait semaphore is keyed by the graphics slot rather than by a proven presentation completion event.
- [Audit finding 4](../TECHNICAL_AUDIT.md#4-acquire-submit-and-present-lack-failure-propagation-and-recovery): the frame loop now propagates results and stops on surface loss or an out-of-date swapchain. Drawing can resume only through a new renderer on the current Android lifecycle path; in-place swapchain recreation remains pending.

### Manual frame-result validation

1. With the [Debug validation opt-in](engine-lifecycle-and-ownership.md#manual-debug-validation-in-android-studio), open **Zenith backend** and filter Logcat for `ZenithVK`. Check that draws continue after `VK_SUBOPTIMAL_KHR` and separately record any validation errors, including the known presentation semaphore VUID.
2. Resize or otherwise recreate the surface, then exit and reopen the viewport. If the driver reports `VK_ERROR_OUT_OF_DATE_KHR` or `VK_ERROR_SURFACE_LOST_KHR`, look for the operation result followed by `Render loop stopped after a frame failure`. An acquire failure must not reach command recording or fence reset. A present failure follows a successful submit but must not trigger another frame on that renderer.
3. To check rare errors with a temporary Debug-only fault injection, skip the selected Vulkan call when substituting its result; changing a result after a successful call leaves its synchronization effects in place. Inject a fence or acquire timeout and confirm the next attempt uses the same slot without an intervening fence reset, scene update, or metric sample. With a successful acquire, inject `VK_ERROR_OUT_OF_HOST_MEMORY` in the fence reset or graphics submit and confirm the loop stops without presenting. The only cleanup batch for that frame waits on the acquire semaphore without using the slot fence.

Validation is not a measurement of frame cost and may not detect host writes to a mapped buffer. Use a CPU trace for frame blocking, GPU timings for execution cost, and presentation statistics for display pacing. Collect performance baselines with validation and verbose diagnostics disabled. The timelines above contain no measured durations.

## Future Considerations

Graphics slots and image-specific resources can be kept while assigning presentation semaphore reuse to a completion proof tied to the presented image (or equivalent WSI support). UBO publication before the consuming submit and a guard against overwriting an in-use range can preserve mapped memory and cached commands. These options do not add a wait that is currently present in the As-Is diagrams.
