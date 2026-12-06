# Frame Lifecycle and CPU/GPU Synchronization

[Index](../README.md) · Previous: [Swapchain, Render Targets, and Graphics Pipeline](render-targets-and-pipeline.md) · Next: [Command Buffer Recording, Caching, and Reuse](command-buffers.md)

The render thread produces work on the CPU, the graphics queue orders GPU work, and WSI presents swapchain images. Those are three different timelines. An API returning to the render thread establishes host control flow, not necessarily completion on either of the other timelines.

## As Implemented

### Resource indexing

[`Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.h#L66-L87) uses `MAX_FRAMES_IN_FLIGHT = 2`. Its [constructor](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L62-L76) creates a fence and two binary semaphores for each slot, with the fences initially signaled so the first wait does not depend on an earlier submission. `m_currentFrame` starts at `0`. The acquire call supplies a separate `m_swapChainImageIndex`.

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

[`Renderer::renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L108-L124) initializes the previous timestamp, sets the atomic `m_running` flag, and launches a thread. The thread checks the flag at the start of each iteration.

Source: [renderer.cpp, render thread body](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L111-L124).

```cpp
m_renderThread = std::thread([this] {
    while (m_running.load()) {
        m_scene->drawScene();
        m_scene->update(m_scene->GetDeltaDeviation(), [] (float deltaTime, Scene* scene) {
            scene->GetObject("cube")->GetTransform()->rotate({0.0f, deltaTime * glm::radians(45.0f), 0.0f});
        });

        m_fps = 1.0f / m_scene->GetDeltaDeviation();
        m_totalFrameTime = m_scene->GetDeltaDeviation();

        g_fps = m_fps;
        g_frameTime = m_scene->GetDeltaDeviation();
    }
});
```

On the successful acquire and submit path, [`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L252-L289) proceeds as follows:

1. **Wait and acquire.** Pass `imageAvailable[f]` and a pointer to the slot fence to `Swapchain::acquireNextImage`. The wrapper calls `vkWaitForFences` on that fence with `UINT64_MAX` before calling `vkAcquireNextImageKHR`, also with an unbounded timeout. Acquire supplies a semaphore and `VK_NULL_HANDLE` for its fence. When acquire succeeds, it returns index `i`; the acquire semaphore is the device-side availability dependency. Getting the index is not itself a host wait for all work involving that image.
2. **Record or reuse.** Clear the scratch list of secondary handles. For each renderable, call its encoder for `i` and collect the secondary. Call `CommandBuffer::begin/end` for `i`; those functions may skip recording if the primary is already recorded. The details are in [Command Buffers](command-buffers.md#primary-recording).
3. **Submit.** Fetch `primary[i]`. [`CommandBuffer::submit`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L169-L188) sets `imageAvailable[f]` as a wait and `renderFinished[f]` as a signal, resets `inFlightFence[f]`, then submits on the graphics queue using that fence. The fence reset happens here, not in the acquire wrapper.
4. **Request presentation.** `Swapchain::queuePresent` submits a `VkPresentInfoKHR` for the swapchain and `i` on the present queue. It specifies `renderFinished[f]` as a wait. Graphics and present can be the same underlying queue; their responsibilities remain distinct. See [`acquireNextImage` and `queuePresent`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L408-L436).
5. **Advance the slot and calculate CPU delta.** `f` advances modulo 2; `i` remains the image just selected. `m_deltaTime` is calculated from the time since the previous timestamp.
6. **Write uniforms and then apply the demo update.** Back in the render thread, `Scene::update` writes camera and model data for `i` to mapped buffers for every renderable, then calls `onUpdate`. The lambda rotates the model around Y using the elapsed time. The source places uniform writes **after** the submit and present request and the transform change **after** the upload. The next host operation does not imply that the GPU has finished or not yet begun its read. See [Transforms and Camera](transforms-and-camera.md#per-frame-upload-and-animation).

Source: [scene.cpp, submission through CPU timestamp](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L272-L288).

```cpp
// get pre recorded command buffer to submit
auto cmdFrame = m_commandBuffers->GetCommandBuffer(m_swapChainImageIndex);

// submit the frame command buffer + secondary buffers of scene objects
m_commandBuffers->submit(cmdFrame, m_imageAvailableSemaphores[m_currentFrame], m_renderFinishedSemaphores[m_currentFrame],
                         m_inFlightFences[m_currentFrame]);

// present frame
m_vulkanSwapchain->queuePresent(m_renderFinishedSemaphores[m_currentFrame], &m_swapChainImageIndex);

// next frame
m_currentFrame = (m_currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;

// delta time deviation
m_actualTime = std::chrono::high_resolution_clock::now();
m_deltaTime = m_actualTime - m_lastTime;
m_lastTime = m_actualTime;
```

```mermaid
sequenceDiagram
    participant CPU as Native render thread
    participant GPU as Graphics queue and GPU
    participant WSI as WSI and presentation queue
    CPU->>CPU: wait inFlightFence[f]
    CPU->>WSI: vkAcquireNextImageKHR with imageAvailable[f]
    WSI-->>CPU: return image index i on success
    CPU->>CPU: collect secondaries and record or reuse primary[i]
    CPU->>CPU: reset inFlightFence[f]
    CPU->>GPU: enqueue submit of primary[i]
    par Host call order
        CPU->>WSI: queue present of i with wait on renderFinished[f]
        CPU->>CPU: advance slot f and measure CPU delta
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

### Two slots and independent image indices

For a **hypothetical** swapchain with `N = 3`, the first three successful acquisitions could return images `2`, `0`, and `1`. These are example indices, not a required WSI sequence. The CPU submission slots are `0`, `1`, and `0`, regardless of that order.

```mermaid
sequenceDiagram
    participant CPU as Native render thread
    participant GPU as Graphics queue and GPU
    participant WSI as WSI and presentation queue
    Note over CPU,WSI: Example only: two slots and three swapchain images
    CPU->>CPU: wait slot 0 fence, initially signaled
    CPU->>WSI: acquire with imageAvailable[0]
    WSI-->>CPU: i = 2
    CPU->>GPU: submit primary[2] with slot 0 fence and signals
    CPU->>WSI: enqueue present of image 2 using renderFinished[0]
    CPU->>CPU: wait slot 1 fence, initially signaled
    CPU->>WSI: acquire with imageAvailable[1]
    WSI-->>CPU: i = 0
    CPU->>GPU: submit primary[0] with slot 1 fence and signals
    CPU->>WSI: enqueue present of image 0 using renderFinished[1]
    CPU->>CPU: wait slot 0 fence before reusing slot 0
    Note over CPU,WSI: Slot 0 fence does not prove that WSI consumed renderFinished[0].
    CPU->>WSI: acquire with imageAvailable[0]
    WSI-->>CPU: i = 1
    CPU->>GPU: submit primary[1] with slot 0 fence and signals
    CPU->>WSI: enqueue present of image 1 using renderFinished[0]
```

This example elides recording, updates, and metrics to expose the reuse of slot 0 for two different images. The host can submit slot 1 before waiting again on slot 0, subject to acquire and the device's actual progress.

### What the frame metrics measure

`computeDeltaDeviation` initializes `m_lastTime` using `std::chrono::high_resolution_clock`. At the end of `drawScene`, it subtracts the previous timestamp and stores the result in `std::chrono::duration<float>` in seconds. The interval includes host waiting, acquire, recording or cache lookup, submit and present calls, and the work between samples. The code reports `1.0f / deltaTime` as FPS and the same delta as frame time. It does not sample GPU timestamps, count actual display presentations, or average the FPS over the UI's one-second polling interval. See [Android metric polling](android-lifecycle.md#thread-and-metrics-boundary).

## Vulkan Contract

| Mechanism | What it establishes | What still needs a separate guarantee |
| --- | --- | --- |
| Submit fence and `vkWaitForFences` | Completion of the graphics submission associated with the fence, after a successful wait. This includes consumption of the slot's acquire semaphore by that submission, so it can be used again for a future acquire. | Completion of presentation or another submission associated with an image/resource; a successful next submit after resetting the fence. |
| Acquire semaphore | Availability of the acquired swapchain image when the consuming queue waits at the appropriate pipeline stage. | A host wait for previous shader reads of a mapped buffer, or validity of an image index on an acquire error. Current acquire does not signal a fence for the host. |
| Submit signal consumed by `vkQueuePresentKHR` | Presentation waits for the resolved image to be produced. | Safe resignal of the binary semaphore: a previous presentation must have consumed the wait. A submit fence or the return from `vkQueuePresentKHR` alone does not establish that. |
| Coherent mapped memory | No explicit flush is needed for coherent host writes. | Wait for prior readers before overwriting data and finish host writes before submitting the GPU work meant to consume them. Coherence is not a scheduling dependency. |
| `vkDeviceWaitIdle` during teardown | A successful return waits for the device queue work covered by the call. Joining the render thread first prevents further submissions from it. | A presentation fence for WSI operations, and a way to interrupt a host thread already blocked in an indefinite acquire or fence wait. |

For a valid frame, the chosen primary and secondaries must describe the acquired image, referenced resources must stay valid until execution completes, and host writes intended for the draw must already be published. Reacquiring **the same image** and waiting on its acquire semaphore or fence establishes that the previous presentation operation for that image has completed its semaphore wait. An unrelated slot fence or the returned image index alone cannot substitute for that proof.

Vulkan references: [vkAcquireNextImageKHR](https://docs.vulkan.org/refpages/latest/refpages/source/vkAcquireNextImageKHR.html), [vkQueueSubmit](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueueSubmit.html), [vkQueuePresentKHR](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueuePresentKHR.html), and [Swapchain Semaphore Reuse](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html).

## Inferred Intent

Two slots let the render thread prepare and enqueue work without waiting for the whole device on every frame. Resource indexing by image for framebuffer-dependent commands and uniforms avoids reproducing the entire render target set per slot. Combining them requires clarity about whether a particular resource belongs to the graphics submission, the acquired image, or the WSI use of that image. More overlap is not automatically lower latency, and the current slot count is not a profiling result.

## Known Issues and Validation

- [Audit finding 2](../TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them): the first draw for an image may use an unwritten UBO, and subsequent writes can race a GPU reader. The transform callback also runs after the model copy.
- [Audit finding 3](../TECHNICAL_AUDIT.md#3-presentation-semaphore-reuse-relies-on-the-wrong-completion-guarantee): the presentation wait semaphore is keyed by the graphics slot rather than by a proven presentation completion event.
- [Audit finding 4](../TECHNICAL_AUDIT.md#4-acquire-submit-and-present-lack-failure-propagation-and-recovery): acquire and present results are discarded; wait, reset, and submit results are not checked. `VK_SUBOPTIMAL_KHR` can deliver a valid image, while `VK_ERROR_OUT_OF_DATE_KHR` does not justify using the old index. An unsignaled wait after a failed operation can prevent the render loop from reaching its next stop-flag check.

On a Vulkan device, a run with the Khronos validation layer and synchronization validation enabled can check the reported hazards during startup, sustained drawing, resize, and reopen. The current [`Instance(false)` call](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L26-L30) does not enable that layer. Use a CPU trace for frame blocking, GPU timings for execution cost, and presentation statistics for display pacing. The timelines above contain no measured durations.

## Future Considerations

Graphics slots and image-specific resources can be kept while assigning presentation semaphore reuse to a completion proof tied to the presented image (or equivalent WSI support). UBO publication before the consuming submit and a guard against overwriting an in-use range can preserve mapped memory and cached commands. These options do not add a wait that is currently present in the As-Is diagrams.
