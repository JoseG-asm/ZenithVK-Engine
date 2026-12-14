# Native Telemetry Contract

This chapter defines the native telemetry foundation introduced by T1. It is the source of truth for the values the runtime editor will consume in T2. The transport (CSV/text or JSON, JNI and Kotlin mapping) is intentionally not part of T1.

## Scope and boundaries

T1 adds one typed snapshot, per-frame collection inside the renderer and scene, and a periodic publisher. It does not change rendering, synchronization, shaders, dependencies, Kotlin or Compose. The renderer remains the only writer of rendering state; telemetry only observes sources that already exist.

The contract lives in:

- [`telemetry_types.h`](../app/src/main/cpp/src/zenith/telemetry/telemetry_types.h): snapshot, sections, availability wrapper and feature states.
- [`telemetry.h`](../app/src/main/cpp/src/zenith/telemetry/telemetry.h): single-slot publisher.
- [`telemetry.cpp`](../app/src/main/cpp/src/zenith/telemetry/telemetry.cpp): publisher implementation.

The snapshot is a fixed-size plain struct. It owns no heap memory and contains no `std::string`, `std::vector` or other allocating member, so publication neither allocates nor enters Vulkan.

## Threading and publication

`TelemetrySnapshot` has one logical writer, the render thread, and any number of readers. Readers never touch renderer internals; they copy the last published value.

1. **Per-frame collection.** `Scene::drawScene` fills a pending `FrameMetrics` while preparing a frame. `Scene::prepareDraws` reuses the cached structural counters on a recording cache hit, so a hit reports the submitted workload rather than zeros. The pending metrics become the last valid frame only after presentation is accepted (`VK_SUCCESS` or `VK_SUBOPTIMAL_KHR`).
2. **Timing collection.** `Renderer::recordFrameTiming` samples the interval between accepted presentations into a fixed 120-entry ring. It is called once per accepted frame and performs no allocation.
3. **Periodic publication.** `Renderer::maybePublishTelemetry` runs once per frame and asks `Publisher::IsDue`. `Publisher` publishes at most every `250 ms` (twice the editor's 500 ms collection rate). Building and copying the snapshot happens only when due.
4. **Event publication.** The renderer forces a publication after startup, after each lifecycle transition, after a successful swapchain rebuild, after a successful or failed scene switch, and after teardown.
5. **Sharing.** `Publisher::Publish` copies the struct into a single slot under a short `std::mutex`. `Publisher::Read` copies it out under the same mutex. The mutex is never taken per frame and is not part of metric collection.
6. **Sequence.** Every publication increments `sequence` under the mutex. A consumer can compare sequences to detect a fresh snapshot without trusting wall-clock timestamps.

This design was chosen instead of a per-frame mutex because the 500 ms consumer does not need per-frame coherence, and it was chosen instead of lock-free double buffering because a single 250 ms copy is cheaper and simpler than an atomic publication protocol. No Vulkan query, device wait, queue operation, fence or allocation was added to the publication path.

## Availability

`Metric<T>` contains a value and an `available` flag:

- `available == true, value == 0` is a valid zero.
- `available == false` means the source has not produced a trustworthy value yet, is not compiled in, or is no longer valid after teardown.

The flag is per metric, not per snapshot. An initialized renderer can publish a surface while frame metrics are still unavailable, and a failed or stopped renderer can publish cumulative counters while surface, frame and Vulkan metrics are unavailable.

`FeatureState` distinguishes four cases:

| State | Meaning |
| --- | --- |
| `Unknown` | The information has not been queried yet, or the source is no longer alive. Never used to claim support. |
| `Unsupported` | The device or build cannot expose the feature. |
| `Disabled` | The feature is supported by the device/build but is not enabled in this process. |
| `Enabled` | The feature was successfully negotiated and is active. |

Vulkan optional features are classified by comparing the physical-device support flags with the effective device flags after the optional-extension retry. For example, timeline semaphores enabled by `PhysicalDevice` but removed by a successful `Device` retry report `Disabled`, not `Enabled`. GPU timing is `Unsupported` when `ZENITHVK_GPU_TIMING` is off or the queue reports zero timestamp-valid bits, `Disabled` when the build is capable but the query pool was not created, and `Enabled` only when the pool exists.

## Snapshot sections and metric origins

| Section | Fields | Source and semantics |
| --- | --- | --- |
| Runtime | `lifecycle`, `sequence`, `schemaVersion`, `uptimeSeconds` | Render-thread lifecycle transitions; `uptimeSeconds` is measured from renderer construction and is always available while the renderer object exists. |
| Frame timing | `fps`, `frameIntervalMs`, `averageFrameIntervalMs` | Interval between accepted presentations, 120-frame ring. `fps` is `1000 / average`, available only after the second accepted presentation. This is a display/presentation interval, not CPU time. |
| GPU time | `gpuFrameMs` | Last successful timestamp readback in `CommandBuffer::collectGpuTime`, published only when the query pool exists and the readback succeeded. No `VK_QUERY_RESULT_WAIT_BIT` was added. |
| Frame work | `frame.objects`, `draws`, `instances`, `groups`, `triangles`, `descriptorBinds`, `bufferBinds`, `recordings`, `uploads`, `churnCreated`, `churnRetired`, `prepareMs`, `uploadWaitMs`, `recordMs`, `topology`, `cacheHit` | `Scene::prepareDraws`; structural counters come from the recording that actually produced the submitted secondary. `prepareMs` excludes a synchronous upload wait; `uploadWaitMs` reports that wait separately; `recordMs` is nonzero only for a real recording. |
| Scene | `activeSceneId`, `stressObjects`, `stressDynamic`, `stressChurn`, `instancingRequested` | Renderer configuration plus `SceneManager::Active()`. The stress values describe the configured preset even when Scene 1 is active. Instancing is reported as requested; `RendererConfig::Negotiated` has no instancing field yet. |
| Cumulative | `presentedFrames`, `failedFrames`, `swapchainRecreations`, `sceneSwitches`, `sceneSwitchFailures`, `sceneSwitchRejections` | Monotonic counters since renderer construction. A frame in `VK_TIMEOUT`/`VK_NOT_READY` is not a failure; an accepted `VK_SUBOPTIMAL_KHR` presentation is presented. Rejections currently count render-thread scene requests rejected before destruction. |
| Surface | `format`, `colorSpace`, `extentWidth/Height`, `displayWidth/Height`, `preTransform`, `compositeAlpha`, `imageCount` | Current `SwapchainDetails`; unavailable when no generation is alive. Display extent remains distinct from the identity-oriented image extent. |
| Graphics | Requested and negotiated present mode, image count, samples, sample shading, anisotropic filtering and level, frames in flight, presents in flight, pipeline topology | `RendererConfig` plus the values recorded during the last successful generation. Topology is read from the pipeline, not assumed. |
| Memory | `heapCount`, `totalUsage/Budget`, per-heap usage/budget/flags | Cached by the existing startup and 600-frame `logMemoryBudget` path from `VK_EXT_memory_budget`. No extra device query is issued per publication. |
| Vulkan | API versions, vendor/device ids, device type/name, timestamp properties, surface-maintenance and properties2 extensions, validation/messenger/synchronization-validation state, and feature states | Instance, physical-device and device getters. Validation fields distinguish requested, layer available, layer enabled and debug messenger active. |

### Draw, instance and triangle accounting

The scene groups consecutive draw items with the same geometry and texture into one recorded draw when instancing is enabled. The telemetry follows the submission, not the object count:

- `draws` counts `vkCmdDraw*` calls, including a grouped instanced call as one draw.
- `instances` counts the instance sum, so a grouped run of `n` objects contributes `n`.
- `groups` counts only runs with more than one instance.
- `descriptorBinds` and `bufferBinds` follow the recorded bind calls; the cached value includes the per-image camera bind.
- `triangles` uses the effective draw path. Indexed draws use the index count; non-indexed draws use the vertex count. The value is multiplied by the instance count and passed through `TriangleCount` for the pipeline topology.
- A recording cache hit copies the cached structural counters, including triangles, and reports `recordings = 0`, `recordMs = 0` and `cacheHit = true`.

The current pipeline is fixed to `VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST` with primitive restart disabled. `TriangleCount` also handles triangle strips and fans for future pipelines; other topologies report zero and remain identifiable through `topology`. A strip/fan with primitive restart would need an adjusted count.

### Valid zero, stale values and failure

- A scene that has just been created reports `frame.available == false`; it never reports the previous scene's counters.
- A frame that fails before presentation does not replace `Scene::m_lastFrameMetrics`.
- A GPU timing sample may describe an earlier submitted image than the last presented frame because the readback is attached to slot retirement. It is published only as the last valid sample; it is not fabricated per frame.
- Memory is a low-frequency cache. It is marked unavailable when the device is gone, even if the last budget was valid.
- At teardown, the final snapshot is published after `releaseResources`, so frame, surface, graphics, memory and Vulkan sections are unavailable. Lifecycle ends as `Stopped` or `Failed`; cumulative counters remain as history.
- `sequence` always increases, including forced publications, so a reader can distinguish a new lifecycle snapshot from a repeated poll.

## Lifecycle and consistency

| Event | Publication behavior |
| --- | --- |
| Render thread starts | `Starting`, then `Running` after initialization succeeds. |
| Initialization failure | `Failed` before teardown and `Failed` as the final state. |
| Swapchain rebuild | Forced publication after the new generation is installed. The new scene has no frame metrics until it presents. |
| Scene switch success | Forced publication after `SceneManager::SetActive` and the switch log; the new scene reports `frame.available == false` until its first accepted frame. |
| Scene switch rejection/failure | Forced publication; the old scene keeps rendering and its metrics remain valid. |
| Frame failure/device loss | `Failed` is set, the loop stops, and teardown publishes the final state. |
| Normal shutdown | `Stopping` while sources are still alive, then `Stopped` after release. |

No snapshot is published while the publisher's mutex is held by a reader beyond the single struct copy. Publication is O(size of snapshot), not O(objects), and does not walk scene containers.

## T2 next steps

1. Define the transport contract from `TelemetrySnapshot`: a single read at 500 ms (or on sequence change), with schema versioning and explicit availability for every optional field.
2. Add one JNI entry that copies the snapshot into a transport-owned buffer or serializes it; no JNI call may occur per frame.
3. Map enums and fixed arrays in Kotlin (`EngineSnapshot`/`EditorTelemetry`) and keep N/A distinct from zero.
4. Validate on a Vulkan-capable arm64-v8a device: counters against the existing renderer/benchmark logs, cache-hit reuse, scene switch and resize transitions, GPU timing off/on, feature states on a device with and without optional extensions, and teardown behavior.
5. Keep Phase 3 blocked until T1 and T2 are validated.

## Verification status

The native sweep used the pinned NDK Clang with `-std=c++26 -fsyntax-only -Wall -Wextra -Wformat=2` over every `.cpp` under `app/src/main/cpp/src` plus `native-lib.cpp`, for `aarch64-linux-android24`, in two passes with validation, GPU timing and benchmark macros all `0` and all `1`: 36 translation units, 72 checks, no diagnostics. This verifies syntax and preprocessor combinations only. No Gradle build, link, shader compilation or device run was performed by the agent.
