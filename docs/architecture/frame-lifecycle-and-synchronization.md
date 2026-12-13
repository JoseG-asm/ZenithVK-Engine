# Frame Lifecycle and CPU/GPU Synchronization

[Index](../README.md) · Previous: [Swapchain, Render Targets, and Graphics Pipeline](render-targets-and-pipeline.md) · Next: [Command Buffer Recording, Caching, and Reuse](command-buffers.md)

The render thread produces work on the CPU, the graphics queue orders GPU work, and WSI presents swapchain images. Those are three different timelines. An API returning to the render thread establishes host control flow, not necessarily completion on either of the other timelines.

## As Implemented

### Resource indexing

[`Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.h) sizes its frame slots from `RendererConfig::requested.maxFramesInFlight` (default `2`), clamped to the swapchain image count because the presentation engine cannot feed more slots than images. Its [constructor](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L105-L265) creates one initially signaled fence and one acquire semaphore per slot, one initially signaled fence used only to drain an abandoned acquire, one render-finished semaphore per actual swapchain image (`SwapchainDetails::imageCount`), and one present-retirement fence per image when the device exposes `VK_KHR_swapchain_maintenance1` or `VK_EXT_swapchain_maintenance1`. A scene owns `F` graphics fences, `F + N` binary semaphores, `N` present fences, and one drain fence for `N` images and `F` slots; it logs `Frame slots: requested=... effective=... images=...`. `m_currentFrame` starts at `0`; acquire produces a separate local image index.

| Resource | Index in this implementation | What it is used for |
| --- | --- | --- |
| `m_inFlightFences[f]` | Frame slot `f`, modulo the effective frame-slot count `F` | Wait before reusing the graphics submission slot; reset and pass to the next graphics submit. |
| `m_submittedImages[f]` | Frame slot `f` | Identifies the image last submitted on that slot when completion has not yet been observed. A successful fence wait clears the association before that fence can be reused. |
| `m_imageAvailableSemaphores[f]` | Slot `f` | Signal from acquire; wait in the graphics submission at `VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT`. This links swapchain image availability to color attachment access. |
| `m_renderFinishedSemaphores[i]` | Swapchain image `i` | Signal from the graphics submit for `i`; wait in `vkQueuePresentKHR` for `i`. The next submit for `i` waits on the acquisition of that image before signaling this semaphore again. |
| `m_presentFences[i]` | Swapchain image `i`, when present fences are available | Passed as `VkSwapchainPresentFenceInfoKHR::pFences` with the present for `i`. A signaled fence means the presentation engine has taken a reference to the semaphore and swapchain objects; `pending` records whether the host must still observe it. |
| `m_acquireDrainFence` | Single fence | Submission and host-wait target for a wait-only batch that consumes an acquire semaphore when a frame is abandoned before its graphics submit. It never aliases a slot fence. |
| Framebuffer and primary command buffer | Image `i` out of actual swapchain images `N` | Select `framebuffer[i]` when recording and submit `primary[i]`. |
| Secondary command buffer | Renderable or entity encoder, and image `i` | Record each object's draw for that image's framebuffer and descriptor selection. |
| Camera and transform UBOs and sets | Image `i`; each draw-capable component allocates its own UBOs and its own `N` set handles | Descriptor lookup and writes both use `i`; the sets are no longer shared between objects. See [descriptor allocation](descriptors-and-shaders.md#writing-descriptors-and-replacing-components). |
| Texture descriptor set | Texture loader instance | Used for every image for that object. |
| Depth and multisampled color | One instance of each shared by the framebuffers | Their use spans different values of `i`; image indices alone do not isolate those attachments. At 1× there is no multisampled color attachment. |

The effective frame-slot count limits the graphics submissions in flight. It is not the number of swapchain images the presentation engine supplies, and the two indices are never used interchangeably: the slot index is computed modulo `F` at the end of `drawScene`, while the image index comes from `vkAcquireNextImageKHR`. The resources allocated before the frame loop and their owners are listed in [Engine Lifetime](engine-lifecycle-and-ownership.md#ownership-and-dependencies).

### One frame through the source

[`Renderer::renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L60-L64) starts the frame thread. The thread calls `initialize()` first and then `runFrames()`; `Application::onInitRenderer` only constructs the renderer. The update callback rotates the `"cube"` object. [`Renderer::runFrames`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L245-L364) owns result handling and recreation; it publishes an interval only after an accepted frame.

Source: [renderer.cpp, frame results, recreation and interval publication](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L245-L364).

```cpp
while (m_running.load()) {
    const TraceSection trace("ZenithVK frame");
    const VkResult frameResult = m_scene->drawScene(m_running, updateScene);
    if (frameResult == VK_TIMEOUT || frameResult == VK_NOT_READY) continue;
    if (frameResult == VK_ERROR_SURFACE_LOST_KHR) {
        __android_log_print(ANDROID_LOG_WARN, Util::VULKAN_LOG_TAG,
                            "Render loop stopped after surface loss; the Surface lifecycle owns recovery");
        break;
    }
    if (frameResult == VK_ERROR_OUT_OF_DATE_KHR) {
        __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG, "Swapchain out of date; recreating");
        if (!recreateSwapchain()) break;
        continue;
    }
    if (frameResult != VK_SUCCESS && frameResult != VK_SUBOPTIMAL_KHR) break;
    // Periodic capability check and bounded suboptimal recreation follow.
}
```

On the path where the frame is accepted for presentation, [`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L484-L612) proceeds as follows:

1. **Wait and acquire.** `Scene` waits on `inFlightFence[f]`, clears the tracking entry for that slot, and calls `Swapchain::acquireNextImage` with `imageAvailable[f]`. Both waits request 50 ms per attempt. `VK_SUCCESS` and `VK_SUBOPTIMAL_KHR` provide index `i`.
2. **Wait for the prior reader.** If another slot still tracks `i`, wait on that slot's graphics fence and clear its tracking entry. This wait proves the previous primary and secondaries for `i` have completed before recording or submission. If the same slot tracks the image, its fence was already observed at the start of the attempt.
3. **Prepare for presentation reuse.** `preparePresentFence(i)` waits, when marked pending, for the present fence associated with `i`, then resets it. This proves the presentation engine has released the semaphore used by the previous present of this image and satisfies the requirement that the next present receive an unsignaled fence.
4. **Update and record.** Run `onUpdate`, then `prepareDraws(i)`. For each renderable and for each entity with a complete component set, `prepareDraws` writes that object's camera and model UBOs for `i` and appends the draw to the scene's secondary. `CommandBuffer::begin` then records the primary, executing that single secondary.
5. **Submit.** Reset `inFlightFence[f]` immediately before [`CommandBuffer::submit`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L314-L333). Submit `primary[i]` with a wait on `imageAvailable[f]` and a signal of `renderFinished[i]`. A successful submit records `i` against slot `f` before present.
6. **Request presentation.** [`Swapchain::queuePresent`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L327-L341) passes `i`, `renderFinished[i]`, and the retirement fence for `i` when available. `Scene` marks that fence pending for `VK_SUCCESS`, `VK_SUBOPTIMAL_KHR`, `VK_ERROR_OUT_OF_DATE_KHR`, and `VK_ERROR_SURFACE_LOST_KHR`, because those results still enqueue the present queue operations. On success or suboptimal, the slot advances and `Renderer` publishes the elapsed CPU interval.

Source: [scene.cpp, wait for the image's previous graphics submission](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L604-L622).

```cpp
// The acquire semaphore orders GPU access, not host writes to the image's UBOs.
const VkResult imageWaitResult = waitForImageSubmission(imageIndex, running);
if (imageWaitResult != VK_SUCCESS) {
    return abortAcquiredFrame(imageWaitResult, "vkWaitForFences (previous image submission)", imageIndex, running);
}
const VkResult fenceReady = preparePresentFence(imageIndex, running);
if (fenceReady != VK_SUCCESS) return abortAcquiredFrame(fenceReady, "Prepare present fence", imageIndex, running);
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
    opt Present fence for image i is pending
        CPU->>WSI: wait for the previous present retirement of i and reset its fence
    end
    CPU->>CPU: run onUpdate, prepare draws and write per-object camera and model UBOs for i
    CPU->>CPU: record or reuse secondaries and primary[i]
    CPU->>CPU: reset inFlightFence[f] successfully
    CPU->>GPU: enqueue submit of primary[i]
    CPU->>CPU: track image i against slot f after successful submit
    CPU->>WSI: queue present of i with wait on renderFinished[i] and retirement fence i
    WSI-->>CPU: VK_SUCCESS or VK_SUBOPTIMAL_KHR
    CPU->>CPU: mark present fence pending and advance slot f
    par Host call order
        CPU->>CPU: publish CPU interval after the accepted frame
    and Graphics dependencies
        GPU->>GPU: wait on imageAvailable[f] for image i at color output
        GPU->>GPU: finish drawing and resolving to image i
        GPU-->>WSI: signal renderFinished[i]
        GPU->>GPU: signal inFlightFence[f] for host reuse of slot f
    and Presentation dependencies
        WSI->>WSI: process the request after its semaphore wait
        WSI-->>CPU: signal present fence i after taking the objects
    end
    Note over CPU,GPU: Host writes precede the successful submit that consumes them.
```

The fragments represent host call order and GPU/WSI dependencies; vertex shader reads need not wait at the color-output stage. The host submissions establish visibility of the coherent writes made before submit. The next signal of `renderFinished[i]` depends on acquiring and waiting for image `i`, independently of the host wait that protects its UBOs. The present fence is an additional host-visible guarantee for presentation retirement, not a replacement for the acquire dependency during drawing.

### Frame result handling and swapchain recreation

`drawScene` returns the acquire result when the present succeeds, or the present result when it is suboptimal. `Renderer::runFrames` interprets the result:

| Result | Effect on the frame |
| --- | --- |
| Fence wait expires with `VK_TIMEOUT` | Skip acquire and return to the render loop, which checks its stop flag and retries the same slot if still running. |
| Acquire returns `VK_TIMEOUT` or `VK_NOT_READY` | Retry the same slot without resetting its fence. There is no acquired image, present fence reset, record, submission, or update. |
| Acquire returns `VK_SUBOPTIMAL_KHR` | The image is usable. If the present also succeeds, `drawScene` returns suboptimal so the loop can decide whether to recreate. |
| Present returns `VK_SUBOPTIMAL_KHR` | The frame was submitted and the present was accepted, but the chain no longer matches the surface. `drawScene` returns suboptimal. |
| Fence wait or acquire fails, including `VK_ERROR_OUT_OF_DATE_KHR` or `VK_ERROR_SURFACE_LOST_KHR` from acquire | Return the failure. The loop recreates for out-of-date when present fences are available and otherwise stops; surface loss stops the loop and leaves recovery to the Android `Surface` lifecycle. |
| Acquired image index is outside the scene's per-image tables | Abort the frame before indexing image resources or resetting the slot fence. |
| Wait for the previous submission for `i` times out | Retry its fence wait while running, retaining the current acquisition. If the wait times out after a stop request, leave the acquisition through the abort path. |
| Present fence wait or reset fails | Abort the acquired frame; no record, fence reset, submit, or present follows. |
| Prior-image wait fails or frame preparation throws | Stop before resetting the slot fence or submitting the draw. Release the acquire dependency through the wait-only cleanup when possible. |
| Fence reset or graphics submit fails | Stop without presenting. A successful reset followed by a failed submit can leave an unsignaled fence; the renderer exits instead of trying to reuse that slot. A failed submit may already have consumed the acquire semaphore, so the abort path is not used. |
| Present fails with out-of-date or surface lost | The graphics submission was accepted and the present fence is marked pending. The loop recreates or stops according to the result. |
| Present fails with another result | Stop after the accepted graphics submission. Outstanding queue work is handled by teardown. |

Finite waits let the loop check for stop requests; they do not bound `join` or the teardown device wait. On every accepted frame, `Renderer` decrements a 30-frame counter and, when it reaches zero, compares the native window extent with the recorded display extent before calling `Swapchain::needsRecreation(windowExtent())`. The driver capability query costs milliseconds on mobile hardware, so it only runs when the window extent changed; a resize normally arrives through the Surface callback, which rebuilds the renderer. A changed capability set triggers the same in-place recreation path as `VK_ERROR_OUT_OF_DATE_KHR`.

[`Renderer::recreateSwapchain`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L160-L188) requires the device to expose present fences. It calls `Device::waitForSubmittedWork()` (a bounded `vkDeviceWaitIdle` loop), then `Scene::waitForPresentation()`, then `createSwapchainResources()`, which passes the current swapchain as `oldSwapchain`. If either confirmation fails, or if creation throws, the loop stops and teardown decides whether the generation can be destroyed. For suboptimal results, recreation is attempted at most three times; after that the loop logs once and keeps rendering the current chain. Without present fences, the loop warns once about suboptimal and continues, and an out-of-date result stops the loop instead of recreating. The loop also compares capabilities once after the first successful present, when the surface has published its settled image-count range, and afterwards every thirty frames only while the native window extent differs from the recorded display extent; the driver queries cost milliseconds and are skipped otherwise.

When dropping an acquired image before a successful graphics submit, [`Scene::abortAcquiredFrame`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L656-L687) waits for `m_acquireDrainFence`, resets it, and enqueues a wait-only batch that consumes the acquire semaphore. It then waits up to two seconds for that batch. The batch uses no frame fence, command buffer, or signal semaphore; the acquired image is left to swapchain teardown. Using a dedicated fence means a failed reset or submit that left the slot fence unsignaled never conflicts with the drain. A failed cleanup submit is logged and returns a error that stops the loop, leaving acquire completion to the teardown device wait. On device loss the function returns immediately because destruction of the lost device's objects is safe.

### Present retirement and teardown

`VkSwapchainPresentFenceKHR` signals after the present queue operations execute and after the presentation engine has taken a reference to the semaphore and swapchain. It may not mean that the image has been displayed or released for display, but it is the guarantee needed to reuse or destroy the binary semaphore payload and the swapchain generation. `preparePresentFence` waits and resets before the next present for that image, satisfying `VUID-VkSwapchainPresentFenceInfoKHR-pFences-07758`.

`vkDeviceWaitIdle` alone does not establish presentation retirement. [`Renderer::releaseResources`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L366-L403) therefore performs two confirmations before destroying a generation:

1. `Device::waitForSubmittedWork()` retries `vkDeviceWaitIdle` for up to two seconds. `VK_ERROR_DEVICE_LOST` counts as completion because the lost device terminates work.
2. `Scene::waitForPresentation()` waits up to two seconds for every present fence marked pending. Device loss counts as retirement.

If either returns false, the renderer logs and **abandons** the scene, pipeline, descriptors, swapchain, command buffers, device, physical device, surface, and instance by releasing the `unique_ptr`s without invoking their destructors. Vulkan requires children to be destroyed before `vkDestroyDevice`, but destroying objects that the GPU or WSI may still reference is the greater risk. The leak is a last-resort path for an unconfirmable lifetime. When both confirmations succeed, the members are reset in dependency order.

On a device without present fences, `Scene::waitForPresentation()` has no fences to inspect and returns true. The bounded device wait remains the only teardown evidence. This is why the in-place recreation path is disabled when the extension is unavailable and why an out-of-date result stops the loop.

When `RendererConfig::requested.maxPresentsInFlight` is non-zero and present wait is available, `Scene::drawScene` waits on the oldest tracked present id before queueing a new present. The wait is bounded (100 ms) and a timeout drops the tracked ids instead of stalling the loop; with the default `0` the check is one comparison and issues no Vulkan call. Presentation completion is not a displayed-frame measurement.

### Deferred retirement of replaced resources

A resource recorded into an image's command buffer cannot be destroyed until the frame slot that last submitted that image has retired. [`RetirementQueue`](../../app/src/main/cpp/src/zenith/graphics/synchronization/retirement_queue.h) encodes that rule: `enqueue(slot, release)` runs the closure when that slot's fence is observed signaled, and `enqueueAll(release)` runs it after every slot has drained through a shared countdown. [`Scene::completeSubmission`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L624-L632) drains one slot right after the fence wait, so retirement is driven by evidence, never by a timer or by `vkDeviceWaitIdle`.

Three paths use it:

- **Transform arena growth.** A larger draw count replaces the per-image uniform buffers and rebuilds the transform descriptor sets. The previous generation is kept in the arena's retired list and its sets are released only after every slot retires; growth no longer waits for the device. The command cache is invalidated because cached recordings referenced the old sets.
- **Object and entity removal.** `removeObject`, `removeEntity` and the replacement branch of `addObject` drop the recording that referenced the resources, flush any staged copies, and defer the destructors through `enqueueAll`. The deferred closure waits for upload completion only when batches are still outstanding, and keeps the resources alive if completion cannot be confirmed. Entity components are detached with `ComponentManager::take`, so their destructors run at that point instead of at member teardown.
- **Churn stress.** With `requested.stressChurn`, small meshes are created and retired while frames are in flight; their arena slices return to the free list only after the deferral, which is what makes slice reuse safe to exercise.

Teardown stays explicit: `~Scene` confirms uploads, clears renderables and component managers while the mesh arena is alive, then drains the queue with `collectAll()` after the renderer has already confirmed submissions and presentation. The one remaining blocking removal path is `addComponent<T>` replacement, which waits for draws before overwriting a component whose resources a cached recording may still reference.

### Debug frame diagnostics

`Scene` logs frame-stopping results under `ZenithVK` with the failing operation, `slot=f`, and `image=i` when the current attempt acquired one. A fence wait or a failed acquire uses `image=unavailable`. The renderer also logs the loop exit on a frame error, every recreation decision, and any failure to confirm completion.

The [Debug opt-in](engine-lifecycle-and-ownership.md#build-time-diagnostics) also logs `VK_TIMEOUT`, `VK_NOT_READY`, `VK_SUBOPTIMAL_KHR`, and successful acquire/present calls. Application result logs work even without the Khronos layer; layer messages such as `VUID-*` and `SYNC-HAZARD-*` describe validation failures.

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
    CPU->>WSI: present image 2 with renderFinished[2] and present fence 2
    CPU->>CPU: wait successfully on slot 1 fence, initially signaled
    CPU->>WSI: acquire with imageAvailable[1] and finite timeout
    WSI-->>CPU: i = 0
    CPU->>GPU: submit primary[0] waiting on imageAvailable[1] and signaling renderFinished[0]
    CPU->>WSI: present image 0 with renderFinished[0] and present fence 0
    CPU->>CPU: wait successfully on slot 0 fence before reusing slot 0
    CPU->>WSI: acquire with imageAvailable[0] and finite timeout
    WSI-->>CPU: i = 1
    CPU->>GPU: submit primary[1] waiting on imageAvailable[0] and signaling renderFinished[1]
    CPU->>WSI: present image 1 with renderFinished[1] and present fence 1
    CPU->>CPU: wait successfully on slot 1 fence before reusing slot 1
    CPU->>WSI: acquire with imageAvailable[1] and finite timeout
    WSI-->>CPU: i = 2 again
    CPU->>CPU: wait on present fence 2 and reset it before reusing image 2
    CPU->>GPU: submit primary[2] waiting on imageAvailable[1] and signaling renderFinished[2]
    WSI-->>GPU: acquire signal for image 2 after its previous presentation wait
    GPU->>GPU: wait on imageAvailable[1] before signaling renderFinished[2] again
    CPU->>WSI: present image 2 with renderFinished[2] and present fence 2
```

This example elides recording, fence resets, updates, and metrics. At the fourth acquire, the previous graphics submission for image 2 has already been observed complete during slot 0 reuse. If image 1 were acquired instead while slot 0 still tracks its submission, the host would wait on slot 0 before writing its UBOs. The WSI-to-GPU arrow represents the separate acquire dependency already present in the graphics submit; the per-image presentation semaphores require no additional queue or device wait. The present-fence wait is an additional host-side guarantee before overwriting the present resources of that image.

### What the frame metrics measure

`Renderer` samples `std::chrono::steady_clock` after each accepted frame and publishes the elapsed seconds since the last sample through a relaxed atomic `float`. The first interval starts at thread entry. The renderer publishes zero before the first sample and when the thread exits. FPS derives from the interval, which includes host waits, acquire, UBO work, recording or cache lookup, submit, present calls, retries, and any recreation that precedes the publication. It is neither GPU execution time nor a count of displayed frames.

### Submission throughput and phase attribution

With `MAILBOX` presentation and several swapchain images, the loop can submit far more often than the display scans out, so the published interval describes submission cadence. A `zenithvkBenchmark=true` build measures the same boundaries in more detail: [`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L484-L612) marks frame entry, the slot fence, the acquired image, retirement of that image's previous submission, the present slot, the end of preparation, the end of `vkQueueSubmit`, and the return of `vkQueuePresentKHR`. [`Benchmark::EndFrame`](../../app/src/main/cpp/src/zenith/graphics/benchmark.cpp#L205-L229) records the durations between consecutive marks, and the next frame entry adds the interval together with the tail measured between the last present returning and that entry, so `interval = Σ phases + other` holds by construction and `other` is a measured span rather than a subtraction; `presentCall` is the measured cost of the `vkQueuePresentKHR` call itself, reported with its `p99` because a full presentation queue shows up in the tail before it moves the mean. It discards 300 warmup submissions and reports percentiles of the submission interval, means per phase, and the GPU span distribution every 600 submissions, preceded by the WSI and attachment state that produced them. The option freezes the demo animation so two revisions run the same work, and it is compiled out entirely when disabled.

A window only supports a comparison when its `state` line matches the other run in device, extents, `preTransform`, image count, present mode, sample count, and sample-shading state, and when `skipped=0`. The interval is still a throughput metric: displayed frames need `dumpsys SurfaceFlinger --latency` or a Perfetto trace. [Benchmark builds and measurement](../BENCHMARKING.md) defines the phases and the interpretation.

### CPU trace and GPU baseline

Record an Android Studio System Trace from opening the backend through sustained rendering and exit. Find `ZenithVK initialize` and `ZenithVK teardown` on the main or render thread and `ZenithVK frame` on the native thread. Each frame slice covers one attempt, including time blocked in Vulkan; the published interval can span multiple attempts. The native trace calls are gated by `ATrace_isEnabled()`.

With `zenithvkGpuTiming=true`, both variants create a timestamp query pool with two queries per image when the command buffers are created; `release` keeps validation off and pins the sample settings but honors this property because it adds measurement commands only. The query reset and the start/end timestamp writes are part of each cached primary recording, so they execute on every submission without invalidating the cache. The start at `COLOR_ATTACHMENT_OUTPUT_BIT` cannot execute before the acquire-semaphore wait for the frame; the end at `BOTTOM_OF_PIPE_BIT` follows the render pass. `Scene::completeSubmission` reads a completed image's range only after its fence wait has succeeded. The read requests `VK_QUERY_RESULT_64_BIT` without `VK_QUERY_RESULT_WAIT_BIT`, so it never adds a host stall; a non-ready range skips one sample and is reported once. The value is converted with `timestampValidBits` and `timestampPeriod`. The renderer logs the first successful sample immediately and then mean and maximum render-pass spans every 120 samples. Initialization logs `GPU timing enabled` with the valid bits, period, query count, and window, or `disabled at build time`/`unavailable` with the reason. The span measures the recorded color/depth work for that image, not acquire, present, composition, or display pacing.

For comparisons, record the device, API level, window/display/image extents, image count, present mode, sample count, sample-shading state, and build properties. Collect a CPU trace and, when available, a device GPU trace or counters with validation and verbose diagnostics disabled. GPU execution time, attachment bandwidth, and display pacing need separate evidence.

## Vulkan Contract

| Mechanism | What it establishes | What still needs a separate guarantee |
| --- | --- | --- |
| Submit fence and `vkWaitForFences` | Completion of the graphics submission associated with the fence, after a successful wait. This includes consumption of the slot's acquire semaphore by that submission, so it can be used again for a future acquire. | Completion of presentation or another submission associated with an image/resource; a successful next submit after resetting the fence. |
| Acquire semaphore | Availability of the acquired swapchain image when the consuming queue waits at the appropriate pipeline stage. | A host wait for previous shader reads of a mapped buffer, or validity of an image index on an acquire error. Current acquire does not signal a fence for the host. |
| Submit signal `renderFinished[i]` consumed by `vkQueuePresentKHR` | Presentation waits for the image `i` to be produced. On reuse, the next graphics submit for `i` waits for that image's acquisition before signaling `renderFinished[i]` again. | Completion of the last presentation when there will be no subsequent acquire for `i`, such as on shutdown. |
| Present fence `m_presentFences[i]` | After signal, the presentation engine has taken a reference to the semaphore and present resources. Waiting and resetting before reuse makes a binary semaphore payload safe to reuse; pending fences can be retired before destroying the generation. | Display completion or release of the image for display. Device loss terminates the wait and makes destruction safe. |
| Coherent mapped memory | No explicit flush is needed for coherent host writes. | Wait for prior readers before overwriting data and finish host writes before submitting the GPU work meant to consume them. Coherence is not a scheduling dependency. |
| `vkDeviceWaitIdle` during teardown | A successful return waits for the device queue work covered by the call. Joining the render thread first prevents further submissions from it. | A presentation fence for retiring WSI resources. Frame-loop timeouts do not bound this device wait, so the renderer bounds its own retry window. |

For a valid frame, the chosen primary and secondaries must describe the acquired image, referenced resources must stay valid until execution completes, and host writes intended for the draw must already be published. Reacquiring **the same image** and waiting on its acquire semaphore, or observing its present fence, establishes that the previous presentation operation for that image has completed its semaphore wait. An unrelated slot fence or the returned image index alone cannot substitute for that proof.

Vulkan references: [vkAcquireNextImageKHR](https://docs.vulkan.org/refpages/latest/refpages/source/vkAcquireNextImageKHR.html), [vkQueueSubmit](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueueSubmit.html), [vkQueuePresentKHR](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueuePresentKHR.html), [Swapchain Semaphore Reuse](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html), and [VkSwapchainPresentFenceInfoKHR](https://docs.vulkan.org/refpages/latest/refpages/source/VkSwapchainPresentFenceInfoKHR.html).

## Inferred Intent

Two slots let the render thread prepare and enqueue work without waiting for the whole device on every frame. Resource indexing by image for framebuffer-dependent commands and uniforms avoids reproducing the entire render target set per slot. Combining them requires clarity about whether a particular resource belongs to the graphics submission, the acquired image, or the WSI use of that image. Present fences add an explicit presentation-retirement proof used before recreation and teardown; the per-image waits are not on the steady-state fast path unless the image comes back before its previous present retires. More overlap is not automatically lower latency, and the current slot count is not a profiling result.

## Known Issues and Validation

- [Audit finding 2](../TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them): the active frame waits for a tracked reader and writes the updated transform before every consuming submit, including the first draw for each image. Validate the ordering in a native debugger; the layer may not see writes to persistent mappings.
- [Audit finding 3](../TECHNICAL_AUDIT.md#3-presentation-semaphore-reuse-relies-on-the-wrong-completion-guarantee): per-image render-finished semaphores and the acquire dependency address reuse during drawing. Final presentation retirement now uses present fences when the device exposes maintenance1; without that extension the loop does not recreate in place and teardown has no explicit presentation proof. Validate both extension-present and extension-absent configurations.
- [Audit finding 4](../TECHNICAL_AUDIT.md#4-acquire-submit-and-present-lack-failure-propagation-and-recovery): the frame loop propagates results, recreates for out-of-date when present fences are available, and stops on surface loss. Surface-loss recovery still depends on the Android `Surface` lifecycle. Device validation of recreation under repeated reacquisition, resize, and teardown is pending (T19).

### Manual frame-result validation

1. With the [Debug validation opt-in](engine-lifecycle-and-ownership.md#manual-debug-validation-in-android-studio), open **Zenith backend** and filter Logcat for `ZenithVK`. Check that draws continue after `VK_SUBOPTIMAL_KHR` and record any validation errors.
2. Resize or otherwise recreate the surface. With present fences available, expect `Swapchain out of date; recreating` or a capability-driven recreation, followed by `Swapchain recreated`. Without the extension, expect the loop to stop on an out-of-date result and the Android lifecycle to rebuild the renderer. A surface-loss message must stop the loop without reaching command recording or fence reset.
3. To check rare errors with a temporary Debug-only fault injection, skip the selected Vulkan call when substituting its result; changing a result after a successful call leaves its synchronization effects in place. Inject a fence or acquire timeout and confirm the next attempt uses the same slot without an intervening fence reset, scene update, or metric sample. With a successful acquire, inject `VK_ERROR_OUT_OF_HOST_MEMORY` in the fence reset or graphics submit and confirm the loop stops without presenting. The only cleanup batch for that frame waits on the acquire semaphore without using the slot fence.
4. With a native breakpoint at `CommandEncoder::appendDraw`, verify writes target the acquired image before the fence reset and submit. On reacquiring an image still tracked by the other slot, verify its graphics fence wait succeeds before those writes; on an image with a pending present fence, verify that wait and reset occur before recording.
5. If injecting a previous-image fence timeout, request shutdown during the retry and confirm that the loop drains the acquire dependency without resetting the current slot's fence. To exercise the C++ error path, throw from the Debug demo callback after acquire and confirm the same cleanup and a logged frame failure.
6. Force teardown while a present is outstanding and confirm that the renderer logs presentation confirmation or abandons the generation rather than destroying it after an unconfirmed wait.

### Manual presentation semaphore validation

1. Use the same Android target as the T01/T11 runs with the Khronos layer and synchronization validation active. Start a fresh app process and capture Logcat before opening **Zenith backend** to include the first frames, before any duplicate-message suppression.
2. Let the renderer submit and present through repeated reacquisitions. Prefer the configuration that reproduced the issue with more images than slots. Use `slot` and `image` in frame diagnostics when available, or inspect them and `renderFinished` in the debugger. A given image should select the same semaphore across slots, and distinct images should select different semaphores.
3. Expect no `VUID-vkQueueSubmit-pSignalSemaphores-00067` during sustained rendering through those reacquisitions. Record separately any `VK_SUBOPTIMAL_KHR`, transform warnings, present-fence waits, or teardown errors observed when exiting and reopening.
4. To exercise partial initialization in a Debug-only fault injection, skip a render-finished `vkCreateSemaphore` call after at least one render-finished semaphore has been created and return `VK_ERROR_OUT_OF_HOST_MEMORY` instead. Confirm that `Scene` destroys the already-created synchronization handles, reports the failed operation, and no render thread starts.

Validation is not a measurement of frame cost and may not detect host writes to a mapped buffer. Use a CPU trace for frame blocking, GPU timings for execution cost, and presentation statistics for display pacing. Collect performance baselines with validation and verbose diagnostics disabled. The timelines above contain no measured durations.

## Future Considerations

An explicit presentation-completion mechanism now covers devices with swapchain maintenance1. A fallback for devices without it would need a different ownership strategy for the swapchain and semaphores, because the current path intentionally stops rather than destroying unconfirmed WSI resources. Measure the frequency of the per-image host fence waits, the cost of the 30-frame capability query, and the time spent in recreation before changing the slot or UBO allocation strategy.
