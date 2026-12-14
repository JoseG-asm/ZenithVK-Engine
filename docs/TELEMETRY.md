# Native Telemetry Contract

This chapter defines the native telemetry foundation introduced by T1 and the JNI/Kotlin transport added by T2. It is the source of truth for the values the runtime editor consumes and for the availability rules the diagnostics cards must preserve.

## Scope and boundaries

T1 adds one typed snapshot, per-frame collection inside the renderer and scene, and a periodic publisher. T2 adds one JNI read per collection cycle and immutable Kotlin models in `data/engine`; it does not change rendering, synchronization, shaders, dependencies, layout, dimensions or card composition. The renderer remains the only writer of rendering state; telemetry only observes sources that already exist.

The native contract lives in:

- [`telemetry_types.h`](../app/src/main/cpp/src/zenith/telemetry/telemetry_types.h): snapshot, sections, availability wrapper and feature states.
- [`telemetry.h`](../app/src/main/cpp/src/zenith/telemetry/telemetry.h): single-slot publisher.
- [`telemetry.cpp`](../app/src/main/cpp/src/zenith/telemetry/telemetry.cpp): publisher implementation.

The T2 transport lives in:

- [`EngineTelemetry.kt`](../app/src/main/java/com/mcdev/zenithengine/data/engine/EngineTelemetry.kt): typed Kotlin DTOs and enum mapping.
- [`EngineBridge.kt`](../app/src/main/java/com/mcdev/zenithengine/data/engine/EngineBridge.kt): single guarded JNI read per poll.
- [`jni_transport.cpp`](../app/src/main/cpp/src/zenith/telemetry/jni_transport.cpp): native DTO construction and cached JNI bindings.
- [`native-lib.cpp`](../app/src/main/cpp/native-lib.cpp): the `getTelemetry` entry point.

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

## T2 transport contract

T2 adds one JNI read per collection cycle and maps the native snapshot into immutable Kotlin models. The editor keeps its existing 500 ms lifecycle-aware polling; no UI layout or card composition changed in this batch.

### Chosen representation: typed Kotlin DTO built by JNI

The transport returns a `com.mcdev.zenithengine.data.engine.EngineTelemetry` object. JNI constructs the nested data classes after copying the shared snapshot; it never exposes the C++ struct, a packed byte layout or a raw pointer.

| Alternative | Assessment |
| --- | --- |
| Raw binary POD/buffer | Lowest call overhead, but every field needs a manual offset, width, alignment, endianness and version check. A layout mismatch silently corrupts values, and nullable/availability state would need a parallel wire format. At 2 Hz the overhead saved over objects is irrelevant. Rejected. |
| Text CSV or JSON | Human-readable and easy to log, but requires escaping, parsing, number formatting and a schema parser; malformed input and locale/format drift become runtime failures. It also adds parsing allocations on the Kotlin side. Rejected for this contract. |
| Typed Kotlin DTO built by JNI | Chosen. The public boundary is typed and nullable where the native section is unavailable; enums preserve the four feature states; 64-bit counters map directly to `Long`; the Kotlin compiler and `javap` verify constructor signatures. The cost is one small object graph per 500 ms poll, which is negligible and never runs on the render thread. |

The JNI entry is:

```kotlin
external fun getTelemetry(): EngineTelemetry?
```

A null result means the native engine is not alive (or the DTO could not be built); the repository then reports an unavailable sample instead of retaining old values. The DTO still carries `schemaVersion`, so a future transport change can be rejected or adapted explicitly.

### C++ to Kotlin mapping

| Native | Kotlin | Contract |
| --- | --- | --- |
| `TelemetrySnapshot` | `EngineTelemetry` | One root immutable object. |
| `u32 schemaVersion` | `Int schemaVersion` | Wire schema version; currently 1. |
| `u64 sequence` | `Long sequence` | Monotonic publication counter. |
| `LifecycleState` | `TelemetryLifecycle` | Starting, Running, Stopping, Stopped, Failed, Unknown. |
| `SceneInfo` | `SceneTelemetry` | Active scene id and requested stress preset. |
| `CumulativeCounters` (six `u64`) | `CumulativeTelemetry` (six `Long`) | Accumulated counters; no truncation. |
| `Metric<double>` | `TelemetryMetricDouble(value, available)` | Per-scalar availability; a valid zero keeps `available=true`. |
| `Metric<FrameMetrics>` | `FrameTelemetry?` | Null when the scene has not presented a frame. |
| `PrimitiveTopology` | `PrimitiveTopology` | Unknown, list, strip, fan, other. |
| `Metric<SurfaceInfo>` | `SurfaceTelemetry?` | Null when no swapchain generation is alive. Vulkan enums stay as integer wire values for T3 to name. |
| `Metric<GraphicsSettings>` | `GraphicsTelemetry?` | Requested and negotiated fields remain separate and explicit. |
| `Metric<MemoryInfo>` | `MemoryTelemetry?` | Totals plus an immutable `List<MemoryHeapTelemetry>` built from usage, budget and heap flags. |
| `Metric<VulkanInfo>` | `VulkanTelemetry?` | Identity, extension booleans, validation state and capability states. |
| `FeatureState` | `VulkanFeatureState` | Unknown, Unsupported, Disabled, Enabled; only Enabled is reported as active. |
| `char deviceName[]` | `String deviceName` | Bounded and sanitized to printable ASCII before `NewStringUTF`. |
| `VkFormat`, `VkColorSpaceKHR`, `VkPhysicalDeviceType`, `VkPresentModeKHR`, sample count | `Int` wire values | T3 names and formats them; the transport does not invent enum labels. |

All optional scalars use `available`, all optional sections are nullable, and `EngineSnapshot.available` describes whether the transport produced a sample. It is not a capability claim. `EngineSnapshot.activeScene`, `fps` and `frameTime` remain derived compatibility properties for the current editor: FPS and frame time come from the last accepted presentation interval, while the full `TimingTelemetry` also exposes the native average and individual GPU sample.

### Ownership, threading and lifecycle

- The JNI entry runs on the main thread, like every existing Activity JNI symbol. It checks `g_engine`, then calls `Engine::getTelemetrySnapshot`, which copies the publisher slot under its lock and returns by value. The lock is released before any Kotlin class is constructed.
- Native class and constructor identifiers are resolved once and cached as JNI global references. The classes are application-lifetime objects; the cache is not touched from the render thread. `proguard-rules.pro` keeps the DTO class names for future minified builds.
- JNI local references are bounded (the snapshot is built as a shallow tree of small objects) and are released automatically when the native method returns. The device name is sanitized to ASCII before `NewStringUTF`.
- If a class lookup, allocation or constructor fails, JNI returns null or leaves its pending exception for Kotlin; `EngineBridge` converts either outcome to `EngineSnapshot(available=false)`. It never exposes a partially built object.
- On teardown, `nativeAvailable` is cleared before the bridge is detached and the Activity is destroyed; `onSurfaceDestroyed` resets `g_engine`. A poll that still observes the engine reports its final lifecycle and unavailable sections, while a poll after destruction returns null.
- The transport reads no Vulkan handle, performs no GPU wait and introduces no queue operation. The only new synchronization is the existing publisher copy once per collection cycle.

## T3 next steps

1. Consume `EditorUiState.telemetry` in the diagnostics cards without changing the layout dimensions; format each value with its own availability and feature state.
2. Map Vulkan format, present mode, device type and sample-count wire values to user-facing labels.
3. Display requested versus negotiated graphics settings and the per-heap memory flags; use `N/A` for null sections and disabled features, never zero.
4. Keep FPS/frame time compatible through `EngineSnapshot` or replace the three derived fields only after the cards use the typed model.
5. Validate on a Vulkan-capable arm64-v8a device: counters against renderer/benchmark logs, cache-hit reuse, scene switch, resize, failure/teardown, GPU timing off/on, optional-feature states, and a device without at least one optional extension. Phase 3 remains blocked.

## Verification status

- **Native syntax:** the pinned NDK Clang accepted every `.cpp` under `app/src/main/cpp/src` plus `native-lib.cpp` for `aarch64-linux-android24` in two passes with validation, GPU timing and benchmark macros all `0` and all `1`: 37 translation units, 74 checks, no diagnostics. Flags were `-std=c++26 -fsyntax-only -Wall -Wextra -Wformat=2` with `src/zenith`, `deps/stb` and `deps/glm` include paths.
- **Kotlin compile:** `:app:compileDebugKotlin` completed successfully with the configured JDK 21 and Gradle wrapper.
- **Signature audit:** `javap` confirmed that the JNI constructor descriptors used by `jni_transport.cpp` match the Kotlin bytecode for the root DTO, frame, graphics, memory, Vulkan and feature sections.
- **Not verified:** no Gradle native link/build, APK, shader compilation or device run was performed. Syntax and Kotlin compilation do not prove JNI linkage at runtime, DTO construction success, or device behavior. The developer must run a full build and device validation before this batch is published.
