# Benchmark Builds and Frame Measurement

This document defines the measurement instrument used to compare renderer revisions on a device. It does not define a performance target; it exists so a difference between two revisions can be attributed to a phase instead of to an impression.

The instrument is opt-in at compile time (`zenithvkBenchmark=true`, definition `ZENITHVK_BENCHMARK`). When the option is off, [`benchmark.cpp`](../app/src/main/cpp/src/zenith/graphics/benchmark.cpp#L1-L3) compiles to an empty translation unit and every call site resolves to an inline no-op declared in [`benchmark.h`](../app/src/main/cpp/src/zenith/graphics/benchmark.h#L44-L50), so shipping builds pay nothing.

## What One Run Records

During initialization the renderer prints the measured environment. Afterwards it prints one report per window of completed submissions.

```
BENCHMARK state display=2400x970 image=970x2400 preTransform=0x4 images=6 presentMode=1 requestedPresent=1 samples=4 requestedMaxSamples=64 requestedImages=0 sampleShading=1 framesInFlight=2 stressObjects=0 stressDynamic=0 stressChurn=0 validation=0 gpuTiming=1
BENCHMARK interval n=600 p50=2.105 p95=2.480 p99=6.310 max=9.870 mean=2.240 skipped=0 ms
BENCHMARK phases mean_ms fence=0.101 acquire=0.182 image=0.043 present=0.041 prepare=0.038 submit=0.026 presentCall=0.118 presentCallP99=0.420 other=0.240 wsiCheck=0.310 wsiMax=1.420 wsiCount=20 wsiQuery=0.000 wsiQueryMax=0.000 wsiQueryCount=0
BENCHMARK prepare retire=0.004 churn=0.002 uploadSubmit=0.010 uploadWait=0.250 arena=0.000 transform=0.030 record=0.120 draws=103 recordings=1 uploads=1 churnCreated=1 churnRetired=1
BENCHMARK gpu n=597 p50=1.980 p95=2.210 p99=2.400 max=2.900 mean=1.995 ms
```

| Line | Meaning |
| --- | --- |
| `state` | Everything that changes the workload or the cost model. Two runs are comparable only when this line matches, except for `gpuTiming`, which must be identical in both runs but may be either value. `framesInFlight` is the effective frame-slot count (requested clamped to the image count), so a revision that changes it is not comparable at the same queue depth. `stressObjects`, `stressDynamic` and `stressChurn` identify an attribution scene; a run with any of them non-zero is a stress measurement, not the reference scene. |
| `interval` | Time between consecutive entries of [`Scene::drawScene`](../app/src/main/cpp/src/zenith/core/components/scene.cpp#L484-L612), including iterations that end early. This is the **submission cadence**, not the displayed frame rate. `skipped` counts frames that returned before `vkQueuePresentKHR`. |
| `phases` | Mean host time per phase. `fence`, `acquire`, `image`, `present`, `prepare`, `submit`, `presentCall`, and `other` partition one full frame cycle; `presentCall` is the `vkQueuePresentKHR` call itself and its `p99` exposes the tail where the presentation queue has no free slot. `other` is measured directly as the time between the last present returning and the next frame entry, so `interval = Σ phases + other` holds exactly for every accounted frame instead of leaving an unassigned remainder. `wsiCheck` is the mean cost of the surface-capability poll, `wsiCount` is how many polls the window contained, and `wsiQuery`/`wsiQueryMax`/`wsiQueryCount` cover only the polls that reached the driver (the cheap extent gate reports zero queries). A poll only queries the driver when the window extent differs from the recorded window extent of the swapchain. |
| `gpu` | Distribution of render-pass spans reported by the GPU timing instrument. `n` is lower than the window when a sample was not yet available; a missing sample never blocks the host. |

### Phases and Their Marks

Each phase is one `steady_clock` pair taken at a boundary already present in the frame; the marks do not reorder or duplicate any Vulkan work.

| Phase | Starts after | Ends at |
| --- | --- | --- |
| `fence` | frame entry | the slot fence was observed retired and the GPU sample for the completed submission was read |
| `acquire` | slot fence | `vkAcquireNextImageKHR` returned a usable image |
| `image` | acquire | the fence of the submission that last used this image retired |
| `present` | image retired | the present fence of this image was retired and reset, or found not pending |
| `prepare` | present slot ready | update callback, uniform writes, and `begin`/`end` of the primary buffer finished |
| `submit` | recording finished | `vkQueueSubmit` returned |
| `presentCall` | `vkQueueSubmit` returned | `vkQueuePresentKHR` returned |
| `other` | the last present returned | the next frame entry; measured directly, it covers the loop tail (metric publication, scheduler) and is not a remainder computed by subtraction |

The `fence` bucket includes the non-blocking `vkGetQueryPoolResults` read, so leave `zenithvkGpuTiming` at the same value in both compared runs.

### Window and Warmup

The first 300 completed submissions are discarded because pipeline creation, shader-cache population, and clock ramp-up distort the first seconds. Each report then covers 600 completed submission cycles and resets its own distributions ([`WARMUP_FRAMES`, `SAMPLE_WINDOW`](../app/src/main/cpp/src/zenith/graphics/benchmark.cpp#L18-L20)). A cycle is accounted at the next frame entry, because only then does the tail after the present call exist; a window therefore contains 600 frames that were both presented and followed by another frame. At roughly 2 ms per submission a report appears about every 1.2 s; the number is a sample count, not a duration.

Benchmark builds also stop the demo rotation so the workload is identical between revisions. This is a deliberate deviation from normal demo behavior; it is not active in any other build.

## Capturing a Run

1. Build both revisions with identical properties: same variant, `zenithvkVulkanValidation=false`, `zenithvkGpuTiming` set the same way, the default `RendererConfig` (automatic image count, `Mailbox` present mode, 64-sample limit, sample shading and anisotropic filtering on), and `-PzenithvkBenchmark=true` in both.
2. Confirm the configure log printed `benchmark=ON` and the native option line, then confirm the first `BENCHMARK state` line and the `Renderer config requested: ... | negotiated: ...` line.
3. Install, launch the Vulkan backend, leave the app in the foreground, and wait for at least three `interval` reports.
4. Capture with `adb logcat -d -s ZenithVK:I`, keep the captured text, and record the device, Android version, ambient conditions, and whether the device was charging.
5. Repeat the launch at least three times per revision. Compare medians of the per-window `p50` values, not the best single window.

A window is only usable when `n=600`, `skipped=0`, and `gpu n` is close to 600. Discard and rerun otherwise.

## Interpreting a Difference

| Observation | Reading |
| --- | --- |
| `gpu` mean close to `interval` mean | The loop is limited by render-pass execution; host phases are a minority of the frame. |
| `fence`, `acquire`, `image`, or `present` mean is a large share of `interval` | The host is blocked on queue or presentation serialization, not on CPU preparation. `present` dominant means the presentation engine or compositor is pacing the loop. |
| `prepare` or `submit` mean grew | Host-side work regressed: traversal, uniform writes, or recording. Check whether recordings are still cached. |
| `presentCall` mean or `p99` is a large share of `interval` | The present call itself is blocking, so the presentation queue had no free slot; compare against the image count and `acquire` before blaming CPU work. A high `p99` with a low mean is a queue that fills only during bursts. |
| `other` mean is a large share of `interval` | Time is spent between the present returning and the next frame entry: loop tail, metric publication, or scheduler preemption. It is measured, not inferred, so a large value points outside the frame body. Compare against `wsiMax`/`wsiCount` before suspecting rendering. |
| `interval p99` and `max` far above `p50`, `wsiMax` comparable to the spike | The periodic surface-capability poll explains the oscillation; its frequency is `wsiCount` per 600 frames. |
| `skipped` above zero | Timeouts or aborts occurred; the window mixes aborted frames and is not a performance sample. |
| `gpu n` well below 600 with no skip line | Samples were not ready at readback; timing is still non-blocking but the distribution is thinner. |

Because `interval` measures submission cadence, a value of 400–600 per second on a device whose display refreshes at 60–120 Hz describes how often the loop submits, not how often a frame is scanned out. With `MAILBOX` presentation and several swapchain images the compositor can drop submissions. Treat `interval` as a throughput metric and use `dumpsys SurfaceFlinger --latency` or a Perfetto `gfx` trace to see displayed frames.

## Changing the Workload Deliberately

`RendererConfig::requested.maxSamples` and `requested.sampleShading` are the fields that isolate the two largest fixed costs: multisample resolve and bandwidth, and per-sample fragment shading. A run with a lower sample count or without sample shading is an experiment that attributes cost; it is not an acceptable shipping configuration and must never be reported as a performance fix. Keep the compared configuration at the quality the project intends to ship. Because the configuration is native, comparing a non-default value requires building a revision whose initialization passes `RendererConfig` with that field changed; the `BENCHMARK state` line records the requested and negotiated values so the capture identifies itself.

### Controlling swapchain queue depth

`RendererConfig::requested.swapchainImages` replaces the derived request with an explicit image count; `0` keeps the derived value. The derived request is `minImageCount + 1` for FIFO-style modes and `max(minImageCount, 6)` for `MAILBOX`, clamped to `maxImageCount` in both cases; the deeper `MAILBOX` queue exists because the presentation engine may replace a pending image instead of scanning it out, so extra images keep `acquire` from stalling on a queue the compositor has not drained. The request is clamped to `minImageCount`/`maxImageCount`, so the driver may still return a different count than requested. Both are printed: the creation line carries `images=` (returned by the driver), `requested=` (passed to `vkCreateSwapchainKHR`) and `requestedPresent=`, and `BENCHMARK state` carries `images=`, `requestedImages=` and `requestedPresent=`.

`RendererConfig::requested.maxFramesInFlight` is a separate knob: it sets how many submission slots (fences and acquire semaphores) the scene allocates, clamped to the swapchain image count. Frame slots and swapchain images are distinct indices, so changing the slot count changes host/GPU overlap without touching the render pass. The effective value appears as `framesInFlight=` in `BENCHMARK state` and as `Frame slots: requested=... effective=... images=...` in the initialization log. Keep it identical between compared runs.

This knob changes queue depth, not rendering: the render pass, its attachments, and the resolve path are untouched, so the GPU span is expected to stay the same. Its evidence value is in `acquire` and `presentCall`. Compare runs that differ only in this property; the state lines will differ in `images`, which is the controlled variable.

Queue depth is not free. Each additional image reserves a full-size color target plus its views and framebuffer, roughly 9.3 MB per image at 2400×970 in `B8G8R8A8_SRGB`, so moving from four to six images costs about 18.6 MB of graphics memory on a device where that budget competes with textures. A deeper queue also adds presentation latency: a submitted frame may wait behind more queued frames before it is scanned out, which is invisible in `interval` but visible to the user. Treat a deeper queue as a measured trade-off, not a default improvement, and keep `0` for shipped builds.

## Attribution and Stress Scenes

The reference scene is a single object. Scaling questions cannot be answered from it, so `RendererConfig::requested` exposes opt-in scenes that stay off by default and change nothing when unset.

| Field | Default | Effect |
| --- | --- | --- |
| `stressObjects` | `0` | Adds that many one-unit cubes on a centered horizontal grid in the XY plane, with Z as the vertical axis and 2.0 units between centers. Every cube shares one 24-vertex/36-index mesh and the statue texture of the demo object and uses its own transform slot. With `stressDynamic` off every cube has the same orientation; with it on each cube rotates around its own center using the frame delta, so positions never change. The spacing exceeds the cube diagonal (sqrt(3) = 1.732), so spinning cubes never interpenetrate. The grid is framed automatically from its bounding sphere, the field of view and the display aspect, and the shared free-fly camera takes over (left joystick moves and strafes, right joystick yaws and pitches, with a configurable deadzone, sensitivity and speed). While it is non-zero the demo quad is not drawn, so the draw count is the requested cube count plus any churn meshes. `0` keeps the reference scene. |
| `stressDynamic` | `false` | Animates the stress draws every frame, which exercises the per-frame transform write path without re-recording the command buffer. |
| `instancing` | `false` | Groups draws that share the vertex buffer, index buffer and texture into one `vkCmdDrawIndexed` with `instanceCount` = group size and `firstInstance` = the group's first transform slot. The per-instance model matrix travels through binding 1 of the image transform arena. Off by default so the traditional path is the reference; enabling it requires the recompiled `triangle.vert.spv`. |
| `stressChurn` | `false` | Creates and retires small indexed and non-indexed quads while frames are in flight, exercising uploads during rendering, arena slice reuse and deferred destruction. The indexed quad has four vertices and six indices; the non-indexed path expands the same quad into six vertices, because `vkCmdDraw` draws `count / 3` triangles. Both use counter-clockwise winding, per-face UVs and the shared vertex layout, and the pipeline assembles `VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST`, so the index or vertex sequence is read as whole triangles, and the auxiliary quads stand upright in their own row beyond the +Y edge of the grid, so they never overlap a cube and stay identifiable. Every retired mesh waits for the slots that may still read it before its slices are returned. |

Initialization prints `Stress scene: objects=... dynamic=...` or `Stress churn: enabled`, the first stress frame prints the layout (`Stress camera: grid=WxH plane=XY spacing=... radius=... distance=... near=... far=...`) and the effective draw count (`Stress draws: requested=... created=... recorded=... grid=WxH plane=XY spacing=... radius=... churn=... capacity=...`). `created` counts the cubes the layout instantiates, `recorded` the draws actually appended, and `churn` the auxiliary churn draws, so the three are distinguishable. `recorded` below `requested` means the transform arena capacity was exhausted, which is a scene limit, not a rendering failure. The same frame logs the first five cubes once (`Stress draw[i]: slot=... stride=... dynamicOffset=... position=(...) frame=...`), and `CommandEncoder` logs the first five emitted draws once (`Draw emit: image=... slot=... stride=... dynamicOffset=... draw=indexed|array count=...`). The lines are the evidence that each draw reaches the driver with a different transform slot; a repeated `dynamicOffset` means the binding is wrong, because the texture set contributes no dynamic descriptor and the transform set contributes exactly one. Churn reports `Stress churn: created=... retired=... active=...`, and the first four creations also log `Stress churn mesh[i]: indexed=... vertices=... indices=...`, which is the evidence that an indexed quad carries four vertices with six indices and a non-indexed quad carries six vertices with no indices. The stress animation runs in benchmark builds too: the frame delta is published every frame, so only the demo rotation is frozen. Compare animated runs only with other animated runs of the same stress fields.
The `BENCHMARK prepare` line splits the preparation stage (values are clamped at zero and an upload timing is only attributed to a frame that submitted a batch): `retire` is the RetirementQueue work drained by `completeSubmission`, `churn` the mesh creation and retirement, `uploadSubmit` and `uploadWait` the two halves of the synchronous upload batch (zero when the device supports timeline semaphores), `arena` a TransformArena growth, `transform` the transform-arena writes, and `record` the remaining begin/append/end recording time. `objects`, `instances`, `draws`, `groups`, `descriptorBinds`, `bufferBinds`, `recordings`, `uploads`, `churnCreated` and `churnRetired` are per-window totals. A stale recording shows up as `recordings=0` while `draws` still changes. `collect`, `group` and `animate` are exclusive phases of the same loop: collecting candidates, grouping and recording them, and computing animated matrices. `record` is measured directly and inclusively from `beginDraws` to `endDraws`; `transform` is the exclusive subset spent writing arena slots and is never subtracted from `record`, so `residual` (prepare minus every split) exposes bookkeeping gaps instead of hiding them. With `instancing=true`, `draws` drops to one per compatible group and `instances` stays equal to `objects`; with `instancing=false` every object is its own draw.

A stress run is compared only against another run with the same stress fields and answers a scaling question; it is never the configuration used to accept a change to the reference scene. Because the replicated draws share one mesh and one texture, growth in `prepare`, `submit` or `gpu` isolates per-draw cost from asset cost.

## Optional Pacing and Memory Reporting

`RendererConfig::requested.maxPresentsInFlight` (`0`, off by default) caps how many presents may be outstanding. When present wait is available, `queuePresent` attaches an id and the loop waits on the oldest id before queueing another frame; a wait that times out abandons pacing instead of stalling, and the state is per swapchain generation. Initialization prints `Present pacing: requested=... effective=... presentWait=...`. Pacing reduces queueing latency and variance; it does not raise `interval` throughput and must not be reported as an FPS improvement. Presentation completion is not a displayed-frame measurement.

When `VK_EXT_memory_budget` is available, `Memory budget heap[...]` lines report heap usage versus budget at initialization and once per 600 frames. The query never runs per frame.

## Acceptance criteria for a change

A change is accepted as a Phase-2 performance improvement only when all of the following hold. The list exists so that a plausible hypothesis is not mistaken for a measured gain.

1. **Comparable evidence.** At least three windows per side, captured on the same device in the same thermal and charging state, interleaved (`A/B/A/B`), with `n=600`, `skipped=0`, and identical `BENCHMARK state` except for the variable under test.
2. **Signal above noise.** The reported metric moves beyond the spread between windows of the same side, comparing medians of per-window `p50` values. A single window, or a difference smaller than the run-to-run spread, is not evidence.
3. **Questionable regressions excluded.** `gpu p50` must not regress. A host-side change that improves `prepare` but adds a blocking wait is rejected regardless of the average.
4. **Quality unchanged.** Sample count, sample shading, formats, color space, extent, and pre-transform remain those the project intends to ship. Attribution runs that lower them are never the accepted configuration.
5. **Synchronization unchanged or stronger.** `fence`, `acquire`, `image`, `present`, and `presentCall` do not grow, and no new host wait, barrier, or dependency is introduced on the submission path.
6. **Cache preserved.** The command-buffer cache still holds: a change that forces re-recording every frame shows up as growing `prepare` or `submit` and is rejected even when the render pass gets cheaper.
7. **Recorded outcome.** The window numbers, the criterion that moved, and whether the change was kept are recorded in `docs/DEVELOPMENT_STATE.md`, so a later regression can be attributed instead of guessed.

## Limitations

- The instrument reports where time goes; it does not explain why a draw costs what it costs. Per-draw and per-attachment attribution needs GPU counters that this renderer does not collect.
- The GPU span covers the render pass only. Acquire, submit, and `presentCall` are host-side costs of those calls; they do not measure when the compositor scans a frame out.
- Percentiles are per window; a window is 600 samples, so the tail is sampled coarsely.
- Thermal throttling, other foreground GPU work, and charging state dominate long-running differences. Three short runs are more useful than one long one.
- The GPU span steps with the power state: within a single run its `p50` can move by tens of percent (for example from 2.55 ms to 1.80 ms) while the clock ramps. That drift alone makes `interval mean` exceed `interval p50`, so compare per-window `p50` medians from runs in the same thermal and charging state instead of the mean of one drifting window.
- The measurement assumes the tracked `gradle.properties` values are what the compared builds used. Read the `state` line instead of assuming.
