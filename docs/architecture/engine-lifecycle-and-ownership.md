# Engine Lifetime and Resource Ownership

[Index](../README.md) · Previous: [Android, JNI, and the Render Thread](android-lifecycle.md) · Next: [Swapchain, Render Targets, and Graphics Pipeline](render-targets-and-pipeline.md)

The native engine assembles concrete subsystem wrappers around a single renderer. This chapter traces their construction and destruction and distinguishes C++ ownership from Vulkan handle dependencies. The [Android chapter](android-lifecycle.md#surface-callbacks) explains where the window reference originates; [Frame Lifecycle](frame-lifecycle-and-synchronization.md) explains which work can still be pending after a call returns.

## As Implemented

### Entry and dispatch

[`Engine::Engine`](../../app/src/main/cpp/src/zenith/core/engine.cpp#L7-L19) stores a `unique_ptr<Application>`. `Engine::run` calls initialization first and the main loop entry second; it does not instantiate a thread itself. `Engine` and `Application` implement `IEngine` and `IApplication`. The active path constructs and destroys their concrete types.

Source: [application.cpp, renderer ownership and entry](../../app/src/main/cpp/src/zenith/core/application.cpp#L5-L23).

```cpp
void ZenithVK::Core::Application::onInitRenderer() {
    m_renderer.reset();
    m_renderer = std::make_unique<Graphics::Renderer>(m_androidNativeWindow, m_assetDirectory);
}

void ZenithVK::Core::Application::onMainLoop() {
    m_renderer->renderer();
}

void ZenithVK::Core::Application::onCleanup() {
    // destroy renderer
    m_renderer.reset();
}
```

`Application` borrows the window pointer and owns its renderer in `m_renderer`. JNI owns the native window and active engine. On a second `surfaceChanged`, it destroys the previous engine and joins its renderer before creating a replacement for the same window. The renderer constructor is now cheap: context creation happens inside the render thread.

### Initialization

[`Renderer::Renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L60-L64) only stores the borrowed window, the asset directory, and a stopped state. [`Renderer::renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L60-L64) sets the running flag and launches a `std::thread` that performs initialization, the frame loop, and teardown in sequence. [`Renderer::initialize`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L73-L86) constructs the instance, surface, physical device, and logical device, then calls `createSwapchainResources()`. Follow the dependency order:

| Step | What the code does | Why it is needed at that point |
| --- | --- | --- |
| 1. Instance and surface | Creates `Instance` with the native Debug opt-in flag and constructs `Android::Surface` from the borrowed window. | A Vulkan instance gives scope to physical-device queries and creates the WSI surface backed by the existing window. The [optional validation configuration](#build-time-diagnostics) is selected before creating the instance. |
| 2. Physical device | Enumerates candidates and selects the first one that has `VK_KHR_swapchain`, a graphics queue, a present-capable queue, and non-empty surface format and present-mode lists. It copies the supported sample-rate-shading and sampler-anisotropy features, records the graphics family's timestamp bits, and optionally enables swapchain maintenance1. | Presentation support is queried against the actual surface. A candidate that cannot present is skipped rather than selected optimistically. |
| 3. Logical device and queues | Creates `Device`, which deduplicates the graphics and present family indices, requests one queue per distinct family, enables only the supported features in the selected feature set, and appends the enabled device extensions. | Queue and feature selection must match what the candidate reported. If optional present fences fail to enable, device creation retries with the required swapchain extension only. |
| 4. Command wrapper and pool | Constructs `CommandBuffer`, which creates its `CommandPool` and the fence used for one-shot uploads. | Uploads share one staging arena and are submitted once per flush; a timeline semaphore retires the batch without a host wait, and the pool must precede per-image primary recordings. |
| 5. Swapchain and render targets | Passes the current swapchain handle as `oldSwapchain` when recreating and constructs `Swapchain` with the native window extent. `Swapchain` creates images and views, then `Msaa`, `DepthBuffer`, `Renderpass`, and `Framebuffer`. | The actual image count, image extent, format, sample count, render pass, and views are inputs to later allocations and graphics state. See [Render Targets](render-targets-and-pipeline.md). |
| 6. Per-image command buffers | Calls `createCommandBuffers()` using the established image count. | The actual `N` fixes the number of primary command buffers and timestamp query pairs. |
| 7. Descriptor layouts and pipeline | Creates `DescriptorSet`, including its layouts and pool, then creates `Pipeline`, loading the two packaged shader modules and forming a pipeline layout. | The pipeline needs the descriptor layouts and compatible render pass; individual descriptor sets are allocated as draw resources are constructed. |
| 8. Scene, renderable, and commit | Constructs `Scene` with its slot and image synchronization, constructs one `Renderable`, adds it under `"cube"`, and commits the new generation in dependency order. | A renderable allocates its own camera/transform UBOs, set handles, texture set, mesh, and secondaries. The commit order releases the previous scene first, then the pipeline and descriptor owners it borrowed. |

Source: [renderer.cpp, construction and commit order](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L100-L158).

```cpp
auto commandBuffers = std::make_unique<Graphics::CommandBuffer>(m_vulkanDeviceInstance.get());
auto swapchain = std::make_unique<Graphics::Swapchain>(extent, m_vulkanDeviceInstance.get(),
        m_vulkanSurfaceInstance.get(), commandBuffers.get(), oldSwapchain);
// Once vkCreateSwapchainKHR succeeds, the old chain is retired and cannot be used again.
if (!m_running.load()) return false;
commandBuffers->createCommandBuffers(swapchain.get());

auto descriptors = std::make_unique<DescriptorSet>(m_vulkanDeviceInstance.get(), swapchain.get());
auto pipeline = std::make_unique<Graphics::Pipeline>(...);
auto scene = std::make_unique<Scene>(...);
auto object = std::make_unique<Renderable>(...);
scene->addObject({"cube", std::move(object)});

// Commit in dependency order; each assignment releases the previous generation.
m_scene = std::move(scene);
m_vulkanPipelineInstance = std::move(pipeline);
m_descriptorSetsInstance = std::move(descriptors);
m_vulkanCommandBufferInstance = std::move(commandBuffers);
m_vulkanSwapchainInstance = std::move(swapchain);
```

The local `unique_ptr`s unwind if construction throws. Their destructors release partially created graphics objects, and the renderer catches the exception at the thread boundary. If the stop flag is observed after a successful swapchain creation, the new local generation is destroyed and the old handle is already retired; the loop will not run again with either. [`Scene` synchronizes this transition inside its constructor](scene-and-components.md#what-scene-owns): if any semaphore or fence creation fails, it destroys the handles already created before rethrowing.

```mermaid
sequenceDiagram
    participant E as Engine
    participant A as Application
    participant R as Renderer and render thread
    participant D as Vulkan instance and device wrappers
    participant C as CommandBuffer and CommandPool
    participant S as Swapchain
    participant P as Descriptors and Pipeline
    participant O as Scene and Renderable
    E->>A: onInitRenderer
    A->>R: make_unique Renderer and store
    E->>A: onMainLoop
    A->>R: renderer starts native thread
    R->>D: create Instance with optional Debug validation
    R->>D: create Surface, select PhysicalDevice and create Device
    R->>C: create pool and one-shot fence
    R->>S: create swapchain and views, MSAA, depth, render pass, framebuffers
    S->>C: flush the staged texture and vertex batch in one one-shot submit
    R->>C: allocate per-image primary buffers
    R->>P: create descriptor layouts and pool, then Pipeline
    R->>O: create Scene with slot, image and present synchronization
    alt Initialization succeeds
        R->>O: create Renderable and addObject, then commit the generation
        R->>R: enter frame loop
    else Initialization fails
        Note over R,O: Completed owners unwind. The thread logs the exception and calls teardown.
    end
```

### Instance, device, and queue negotiation

[`Instance::createInstance`](../../app/src/main/cpp/src/zenith/graphics/devices/instance.cpp#L93-L236) uses the API version reported by `vkEnumerateInstanceVersion` when available and requests [`VK_KHR_surface` and `VK_KHR_android_surface`](../../app/src/main/cpp/src/zenith/graphics/devices/instance.cpp#L11-L15). When the global extensions advertise surface maintenance1, it also requests `VK_KHR_get_surface_capabilities2` and the matching `VK_KHR_surface_maintenance1` or `VK_EXT_surface_maintenance1`; those are optional and are dropped consistently if instance creation rejects them. An instance scopes enumeration and surfaces; it does not create queues.

1. [`PhysicalDevice::selectCandidate`](../../app/src/main/cpp/src/zenith/graphics/devices/physical_device.cpp#L33-L101) enumerates extensions per candidate and requires `VK_KHR_swapchain`.
2. It scans queue families and prefers a family that supports both graphics and presentation in the same index. Failing that, it records the first graphics family and the first present-capable family and requires both to exist. Presentation support is queried separately for each family against the current surface.
3. It queries surface format and present-mode counts and rejects a candidate with either list empty.
4. It copies the supported `sampleRateShading` and `samplerAnisotropy` booleans into the feature set used at device creation. Other optional features remain disabled.
5. If the instance enabled surface maintenance1 and the device advertises the matching swapchain maintenance1 extension, it queries `VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR` through `vkGetPhysicalDeviceFeatures2` (core 1.1) or `vkGetPhysicalDeviceFeatures2KHR` (with the properties2 extension). It enables present fences only when the feature is supported.
6. It records the graphics family's `timestampValidBits` for optional GPU timing and stores the selected physical device. A Vulkan 1.0 instance and device are accepted; features2 is only used when the corresponding version or extension exists.

[`Device::createLogicalDevice`](../../app/src/main/cpp/src/zenith/graphics/devices/device.cpp#L61-L124) deduplicates the two family indices and requests one queue of priority `1.0` from each distinct family. It passes the selected feature booleans, the required swapchain extension, and the optional present-fence extension with `VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR` in `pNext`. A `VK_ERROR_FEATURE_NOT_PRESENT` or `VK_ERROR_EXTENSION_NOT_PRESENT` on that optional path retries with the swapchain extension alone and clears `pNext`; the successful retry leaves present fences disabled. [`Device::HasPresentFences`](../../app/src/main/cpp/src/zenith/graphics/devices/device.cpp#L114) reflects the actual result, not the requested extension.

For example, with graphics family `0` and present family `1`, graphics commands and uploads use a pool for family `0`. The present wrapper uses queue `0` **of family `1`**. A family index identifies a set of supported operations; a queue index selects an enabled queue within that family. The different indices do not predict how much work will overlap on the hardware.

### Configuration ownership

[`EngineConfig`](../../app/src/main/cpp/src/zenith/graphics/engine_config.h) is the only object the developer hands to `Engine`. It aggregates four blocks with different lifetimes:

| Block | Scope | Owners and consumers |
| --- | --- | --- |
| `renderer` (`RendererConfig`) | global | `Renderer` validates it and forwards `Requested` to `Swapchain`, `Msaa`, `Pipeline`, `Sampler2D` and `Scene` frame slots. It never contains scene parameters. |
| `camera` (`CameraConfig`) | global | `Scene` builds the one `CameraController` from it; near, far, field of view, speeds and joystick response stay identical across scene switches. |
| `stressScene` (`StressSceneConfig`) | scene preset | Read only when the active scene is `SceneId::Stress`. The preset survives while `Scene 1` is active, so switching back needs no reconfiguration. |
| `scene1` (`Scene1Config`) | scene preset | Empty today; it exists so Scene 1 parameters have a stable home without inventing knobs. |

`initialScene` selects the generation built at startup. Scene identity is stable (`Scene1 = 0`, `Stress = 1`) and travels to the JNI boundary, the benchmark state and the logs. `SceneManager` only stores the pending request and the active id: it never mutates the configuration, so a switch cannot change global renderer or camera settings.

`CameraController::frameSphere` positions the camera for the stress grid but leaves the projection alone. The near plane comes from `CameraConfig`, which is why flying close to a large lattice no longer clips: deriving it from the orbit distance produced near planes of tens of units.
### Vulkan validation diagnostics

Validation is a build-time decision. `app/build.gradle.kts` reads `zenithvkVulkanValidation` and forwards `-DZENITHVK_ENABLE_VULKAN_VALIDATION=ON/OFF`; the release variant always forces `OFF`, the debug variant follows the property. `Instance` logs the decisive values before creating the instance:

- `Vulkan validation: buildFlag=... requested=... layerAvailable=...` — `buildFlag` is the compiled `ZENITHVK_ENABLE_VULKAN_VALIDATION`, `requested` the constructor argument and `layerAvailable` what `vkEnumerateInstanceLayerProperties` reports. A `buildFlag=0` means the binary was compiled without validation (release, or a debug build configured while the property was false); `buildFlag=1` with `layerAvailable=0` means the loader did not find `VK_LAYER_KHRONOS_validation` (for 64-bit devices the layer is packaged at `app/src/main/jniLibs/arm64-v8a/libVkLayer_khronos_validation.so`).
- `Vulkan validation effective: enabled=... layer=... sync=... debugMessenger=...` — the final state, including which extension carried the synchronization validation setting and whether the debug messenger was installed.

`BENCHMARK state ... validation=` still reports the compiled flag, not the effective instance state; use the two lines above to tell a build without validation from a layer that failed to load.
### Renderer configuration

[`RendererConfig`](../../app/src/main/cpp/src/zenith/graphics/renderer_config.h#L24-L112) holds every renderer preference. It is a plain structure, not a global: [`Engine`](../../app/src/main/cpp/src/zenith/core/engine.h#L76-L86) accepts an optional instance during initialization (default-constructed means the defaults below), [`Application`](../../app/src/main/cpp/src/zenith/core/application.h#L20-L35) copies it, and [`Renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.h#L29-L32) validates it and forwards the `Requested` values to the subsystems that negotiate capabilities: `Swapchain` (present mode and image count), `Msaa` (coverage samples), `Pipeline` (sample shading), `Sampler2D` (anisotropic filtering) and `Scene` (frame slots). The renderer stores the values the device granted in `RendererConfig::Negotiated`, so requested and effective settings are distinct quantities. There is no runtime mutation: changing a preference recreates the engine.

| Field (default) | Effect and negotiation |
| --- | --- |
| `requested.swapchainImages` (`0`) | `0` keeps the automatic policy: `minImageCount + 1` for FIFO-style modes and `max(minImageCount, 6)` for `MAILBOX`. A positive value replaces the request and is clamped to the surface's `minImageCount`/`maxImageCount`; the driver may still return a different count. Each image costs about 9.3 MB at 2400×970 and deepens presentation latency. |
| `requested.presentMode` (`Mailbox`) | Preference among FIFO, MAILBOX, IMMEDIATE and FIFO_RELAXED. The swapchain uses it when the surface advertises it and otherwise falls back to FIFO, which Vulkan requires. The image-count policy is derived from the mode that was actually granted. |
| `requested.maxSamples` (`64`) | Upper bound on coverage samples. The value must be one of 1, 2, 4, 8, 16, 32 or 64; the MSAA path intersects that mask with the color/depth format capabilities and picks the highest common power of two. `1` selects the direct 1× path. Lowering it changes image quality and must not be used to mask a performance regression. |
| `requested.sampleShading` (`true`) | Requests full per-sample fragment shading when the logical device enabled `sampleRateShading` and the negotiated sample count is greater than 1×. |
| `requested.anisotropicFiltering` (`true`) | Enables anisotropic filtering when the device enabled `samplerAnisotropy` and its `maxSamplerAnisotropy` is greater than one. |
| `requested.maxAnisotropy` (`0.0`) | Requested level; `0` selects the device maximum. The sampler clamps the value to the device limit. |
| `requested.maxFramesInFlight` (`2`) | Frame slots, each owning one graphics fence and one acquire semaphore. Values are clamped to the swapchain image count because the presentation engine cannot feed more slots than images, and the effective count is logged as `Frame slots: requested=... effective=... images=...`. Frame slots are independent of swapchain images and of the presentation queue depth. |
| `requested.maxPresentsInFlight` (`0`) | Optional pacing: caps how many presents may be outstanding. Requires `VK_KHR_present_id` and `VK_KHR_present_wait`; without them the effective value is `0`. `0` never waits and issues no Vulkan call, which is the default. The effective value is logged as `Present pacing: requested=... effective=... presentWait=...`. Pacing lowers queueing latency and variance; it does not raise submission throughput. |
| `requested.stressObjects` (`0`) | Opt-in attribution scene: that many one-unit cubes on a centered horizontal grid in the XY plane (Z is up) with 2.0 units between centers and identical orientation; the spacing exceeds the cube diagonal so rotating cubes never interpenetrate. The cubes share one indexed mesh and the statue texture and use independent transform slots. While non-zero the demo quad is not drawn; the shared free-fly camera frames the lattice once and then navigates it like any other scene. `0` keeps the demo. |
| `requested.stressDynamic` (`false`) | Animates the stress draws every frame, exercising the transform write path without re-recording. |
| `requested.stressChurn` (`false`) | Opt-in churn scene: small indexed and non-indexed quads are created and retired while frames are in flight, exercising uploads during rendering, arena slice reuse and deferred destruction. They stand upright in a separate row beyond the +Y edge of the grid. The non-indexed path expands the quad into six vertices because a draw consumes whole triangles. |
| `requested.cameraMoveSpeed` (`4.0`) | Free-fly movement speed in world units per second at full stick deflection, integrated from the frame delta time. || `requested.cameraLookSpeed` (`1.6`) | Yaw and pitch rate in radians per second at full stick deflection. |
| `requested.joystickDeadzone` (`0.15`) | Radial stick magnitude ignored before the response starts; valid range is [0, 0.95). |
| `requested.joystickSensitivity` (`1.0`) | Multiplier applied to the post-deadzone stick response for both sticks. The right stick is right-positive: pushing it right decreases the counter-clockwise yaw, which turns the view right. |

Initialization logs the whole negotiation: [`Renderer::createSwapchainResources`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L136-L150) prints one `Renderer config requested: ... || negotiated: ...` line, and the subsystems print their own evidence (`WSI ... requestedPresent=`, `MSAA requestedLimit=... negotiatedSamples=...`, `GPU=... sampleShading=...`, `Sampler requestedAnisotropy=...`, `Frame slots: requested=... effective=...`, `Present pacing: requested=... effective=...`). Those lines identify the configuration behind a capture and are the first values to record when comparing devices.

Optional device features never gate a rendering preference; they only change how work is scheduled or diagnosed. `PhysicalDevice::selectCandidate` negotiates timeline semaphores (Vulkan 1.2 core or `VK_KHR_timeline_semaphore`), `synchronization2` (Vulkan 1.3 core or `VK_KHR_synchronization2`), `VK_KHR_present_id` with `VK_KHR_present_wait`, and `VK_EXT_memory_budget`, and prints one `Optional feature <name>: <reason>` line per feature so a disabled feature explains itself instead of being indistinguishable from a driver that never advertised it. `Device::createLogicalDevice` prints `Optional features: timelineSemaphores=... presentWait=... memoryBudget=... synchronization2=...`, and if a device creation retry drops the optional feature chain it prints `Device retry without optional features: timelineSemaphores and synchronization2 disabled`. When `VK_EXT_memory_budget` is present, `Memory budget heap[...]` reports heap usage versus budget at initialization and once per 600 frames.

### Touch input

The Android side owns presentation only. `ZenithBackendActivity` adds a `VirtualJoysticksView` over the `SurfaceView`; the view assigns each pointer to the left or right half of the screen and reports normalized offsets through `handleSticks` (and `handleSticksReset` when a pointer lifts, on cancel, on pause and on focus loss). The JNI entry calls `Engine::onSticks` -> `Application::onSticks` -> `Renderer::onSticks`, which normalizes the axes and stores them in [`CameraInput`](../../app/src/main/cpp/src/zenith/graphics/input/camera_input.h#L16-L53), a mutex-protected transport between the UI thread and the render thread. No camera policy lives in Kotlin: deadzone, sensitivity, speeds and pose live in [`CameraController`](../../app/src/main/cpp/src/zenith/graphics/camera/camera_controller.cpp#L14-L102), which the scene consumes once per frame and which is shared by the demo and the stress scene. [`RendererConfig`](../../app/src/main/cpp/src/zenith/graphics/renderer_config.h#L60-L70) exposes `cameraMoveSpeed`, `cameraLookSpeed`, `joystickDeadzone` and `joystickSensitivity`, so any scene can be navigated with the same controller and the harness stays independent of it.

### Build-time diagnostics

[`app/build.gradle.kts`](../../app/build.gradle.kts#L9-L11) reads three Gradle properties at configuration time and forwards them to CMake. They only control instrumentation; none of them selects a rendering preference, which lives in `RendererConfig` and works identically in Debug and Release.

| Property (default) | Compile definition | Effect and cost |
| --- | --- | --- |
| `zenithvkVulkanValidation` (`false`) | `ZENITHVK_ENABLE_VULKAN_VALIDATION=ON/OFF` | Requests the Khronos validation layer, synchronization validation, and the debug messenger; also enables verbose frame-result logging. The `release` variant forces it off. Validation adds substantial CPU/GPU overhead and must be disabled for measurements. |
| `zenithvkGpuTiming` (`false`) | `ZENITHVK_GPU_TIMING=ON/OFF` | Creates a timestamp query pool and logs render-pass spans. Both variants honor it. Off adds no query commands or host reads. On adds one query reset and two timestamp writes per frame plus one non-blocking readback per completed submission; it adds no queue wait and does not force command-buffer re-recording. |
| `zenithvkBenchmark` (`false`) | `ZENITHVK_BENCHMARK=ON/OFF` | Logs one `BENCHMARK` report per window of 600 completed submissions after a 300-frame warmup: submission interval percentiles, one duration per frame phase, the GPU span distribution, and the WSI capability poll cost, preceded by a `BENCHMARK state` line with the measured environment and the requested `RendererConfig` values. It also freezes the demo animation so revisions run the same workload. Off compiles the logger's translation unit to nothing and every call site to an inline no-op; on adds eight `steady_clock` reads per frame. See [benchmark builds and measurement](../BENCHMARKING.md). |

The repository's tracked `gradle.properties` currently sets `zenithvkGpuTiming=true` and `zenithvkBenchmark=true`, so builds from this branch include the timing instrumentation in both variants and the benchmark logger until those lines are removed or set to `false`. Each distinct combination produces a separate CMake build directory under `app/.cxx`; changing a property triggers a native reconfigure. The configure log prints `ZenithVK native options: validation=... gpuTiming=... benchmark=...`. The renderer then prints `GPU timing enabled`, `GPU timing disabled at build time`, or `GPU timing unavailable` with the reason (`timestampValidBits=0`, a non-positive `timestampPeriod`, or query-pool creation failure) during initialization. Check those lines before interpreting a capture.

1. **The layer checks API use.** With the opt-in enabled, [`Instance::checkValidationLayerSupport`](../../app/src/main/cpp/src/zenith/graphics/devices/instance.cpp#L80-L91) looks for `VK_LAYER_KHRONOS_validation`. Missing or unsuccessful discovery leaves the layer list empty. Instance enumeration retries `VK_INCOMPLETE` a bounded number of times.
2. **Layer settings request synchronization checks.** [`Instance::createInstance`](../../app/src/main/cpp/src/zenith/graphics/devices/instance.cpp#L134-L235) enumerates instance extensions both globally and for the named layer. It requests `validate_sync` through `VK_EXT_layer_settings` if the Khronos layer advertises it, otherwise it uses `VK_EXT_validation_features` if advertised. If neither is available, core validation can still run. Structures in `VkInstanceCreateInfo::pNext` are supplied with their enabled extensions and remain alive for the call. If creation returns `VK_ERROR_LAYER_NOT_PRESENT` or `VK_ERROR_EXTENSION_NOT_PRESENT` with the layer requested, the renderer logs the result and retries once with the base WSI extensions. If the optional WSI extensions themselves are rejected, a second retry drops their state, the validation `pNext` chain, and the debug-utils extension together.
3. **The messenger routes messages.** When `VK_EXT_debug_utils` is advertised, the instance create info includes the debug callback for creation and destruction diagnostics. After successful creation, [`Instance::setupDebugMessenger`](../../app/src/main/cpp/src/zenith/graphics/devices/instance.cpp#L238-L261) resolves and checks both messenger functions before registering the persistent messenger. If unavailable or creation fails, the instance can still run and the layer's own log output may be available. The callback sends message type, ID (including VUIDs when supplied), and text to Logcat under `ZenithVK`, and returns `VK_FALSE`. The instance destroys the messenger before destroying the instance, and only if a messenger was created.

```mermaid
flowchart TD
    Request{"Debug opt-in enabled?"}
    Layer{"Khronos validation layer available?"}
    Configure["Request validation and select advertised sync settings and debug utils"]
    Create["Call vkCreateInstance with the selected diagnostics"]
    Retry{"Layer or validation extension missing?"}
    Required["Retry with base WSI extensions and no validation pNext"]
    Optional{"Optional WSI extension rejected?"}
    Minimal["Retry with required WSI extensions only"]
    Messenger["After successful creation, register a messenger if supported"]
    Continue["Continue initialization after successful instance creation"]
    Request -->|No| Required
    Request -->|Yes| Layer
    Layer -->|No| Required
    Layer -->|Yes| Configure --> Create --> Retry
    Retry -->|Yes| Required
    Retry -->|No| Optional
    Required --> Optional
    Optional -->|Yes| Minimal --> Continue
    Optional -->|No| Messenger --> Continue
```

Other instance creation errors still follow the existing fatal path. The instance logs the layer it requested, which synchronization settings it passed, and whether the debug messenger is active. Confirm the layer's effective configuration in its own output. `PERFORMANCE` messages flag API usage patterns; they are not GPU timing measurements. Use this mode for correctness diagnosis and disable validation for measurements of the normal renderer.

#### Manual Debug validation in Android Studio

1. On a supported Vulkan-capable `arm64-v8a` device, run the `debug` variant with the property unset and no externally forced validation layer. Tap **Zenith backend** and capture the first renderer error, if any, in Logcat. The app should not log a Debug validation request in this configuration.
2. Add `zenithvkVulkanValidation=true` to `gradle.properties` in the Gradle user home and sync the project. Run the `debug` variant again on a target without the layer available. Filter Logcat for `ZenithVK`. Expect `layer=unavailable` and continuation past *optional diagnostic setup* if the required Vulkan instance can be created. This does not imply that later renderer initialization succeeds.
3. Make an ABI-matched `VK_LAYER_KHRONOS_validation` available to the Debug app using the [Android validation layer instructions](https://developer.android.com/ndk/guides/graphics/validation-layer). With the opt-in still on, run again. Check the `Vulkan debug validation requested` line for the layer, sync settings, and messenger state; check the layer output (also filter for `VALIDATION`) for its active settings. Record the first VUID or `SYNC-HAZARD` if one occurs, or record how far initialization and rendering progressed. When drawing is reached, capture [the frame result diagnostics](frame-lifecycle-and-synchronization.md#debug-frame-diagnostics) during normal drawing and surface changes.
4. Restore the validation property to `false` and remove any external layer forcing before comparing normal frame timing. GPU timing and sample overrides are separate properties; enable them only for a measured comparison.
5. Set `zenithvkGpuTiming=true`, run the same variant, and filter Logcat for `GPU timing` and `GPU render span`. Expect the enabled line with `timestampValidBits`, `timestampPeriod`, query count, and window, then a first sample and a 120-sample mean/max. If the line reports unavailable, record the reason and confirm the CMake log contained `gpuTiming=ON`. The readback uses no `VK_QUERY_RESULT_WAIT_BIT`, so it must not add a queue wait.

### Ownership and dependencies

The graph shows selected edges; the table adds the release conditions. `owns` refers to responsibility for cleanup. `borrows` and `references` do not transfer that responsibility.

```mermaid
flowchart LR
    JNI["JNI globals"]
    Engine["Engine"]
    App["Application"]
    Renderer["Renderer"]
    Window["ANativeWindow reference"]
    Surface["Android Vulkan surface"]
    Device["Device"]
    Commands["CommandBuffer"]
    Pool["CommandPool"]
    Swapchain["Swapchain"]
    Targets["MSAA, depth, render pass and framebuffers"]
    Descriptors["DescriptorSet"]
    Pipeline["Pipeline"]
    Scene["Scene"]
    FrameSync["Slot fences and acquire semaphores, image render-finished semaphores, present fences and drain fence"]
    Object["Renderable"]
    Encoder["CommandEncoder"]
    Draw["Camera, Transform, TextureLoader and MeshManager"]
    JNI -->|"owns"| Engine
    JNI -->|"acquires and releases"| Window
    Engine -->|"owns"| App
    App -.->|"borrows"| Window
    App -->|"owns"| Renderer
    Renderer -->|"owns"| Surface
    Surface -.->|"created from borrowed window"| Window
    Renderer -->|"owns"| Device
    Renderer -->|"owns"| Commands
    Commands -->|"owns"| Pool
    Renderer -->|"owns"| Swapchain
    Swapchain -->|"owns"| Targets
    Swapchain -.->|"borrows"| Surface
    Swapchain -.->|"borrows for batched copies and transitions"| Commands
    Swapchain -.->|"borrows"| Device
    Renderer -->|"owns"| Descriptors
    Renderer -->|"owns"| Pipeline
    Pipeline -.->|"depends on layouts at creation"| Descriptors
    Renderer -->|"owns"| Scene
    Scene -.->|"borrows"| Pipeline
    Scene -.->|"borrows"| Commands
    Scene -.->|"borrows and uses actual image count"| Swapchain
    Scene -->|"owns"| FrameSync
    Scene -->|"owns"| Object
    Object -->|"owns"| Draw
    Object -->|"owns"| Encoder
    Draw -.->|"allocates and releases sets through"| Descriptors
    Encoder -.->|"allocates secondary buffers from"| Pool
    Encoder -.->|"binds sets provided by"| Descriptors
```

| Resource | Owner or release responsibility | Lifetime requirement |
| --- | --- | --- |
| `ANativeWindow` reference and `VkSurfaceKHR` | JNI owns and releases the window reference; `Android::Surface` destroys its Vulkan surface. | JNI releases the window after its engine and renderer, including on replacement or when startup never succeeds. |
| Physical and logical device | Renderer owns both wrappers. `PhysicalDevice` records an enumerated handle; `Device` destroys the logical device. Queues are retrieved from it, not separately destroyed. | Device resources and submitted work must be dealt with before the logical device is destroyed. |
| Swapchain images and views | `VkImage` handles are obtained from the swapchain. `Swapchain` owns the created views and destroys the swapchain, rather than explicitly destroying each swapchain image. | Framebuffers and submissions refer to the views and images. Presentation retirement is confirmed separately before the generation is destroyed. |
| Render targets | `Swapchain` owns `Msaa`, `DepthBuffer`, `Renderpass`, and `Framebuffer`. Framebuffers refer to those views and to the view of the selected swapchain image. | Attachment and framebuffer identity affects recordings and pipeline compatibility. Shared attachments have additional reuse constraints across images, covered by the render-pass dependency. |
| Commands | `CommandBuffer` owns the pool and primary commands; `CommandEncoder` takes and frees secondary allocations from that pool. | The pool must outlive the allocations. Referencing primaries must not be submitted with invalid secondaries, and no buffer can be reset or freed while its use is pending. |
| Descriptors, pipeline, and draw resources | `DescriptorSet` owns the pool and set layouts; `Pipeline` owns its layout, pipeline, and shader wrappers. `Scene` owns objects; each `Renderable` owns its camera, transform, texture, mesh, and encoder components. | Sets reference buffers, image views, and samplers without owning them. Camera/transform components allocate their own `N` camera and `N` transform set handles and free them through `DescriptorSet`; a texture frees its own combined-image-sampler set. See [Descriptors](descriptors-and-shaders.md). |
| Frame synchronization objects | `Scene` creates and destroys the acquire semaphore, graphics fence, and present fence for each image, the drain fence, and one render-finished semaphore for each image of the current swapchain. The one-shot fence is owned by `CommandBuffer`. | Slot reuse relies on graphics completion. Reuse of a render-finished semaphore relies on the acquire dependency for the same image and, when available, the present fence. Final presentation retirement is confirmed before destruction or the generation is abandoned. |

### Teardown

The normal surface callback resets `Engine`; its destructor calls `Application::onCleanup`, which resets `m_renderer`. [`Renderer::~Renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L405-L409) stores the stop flag and joins the render thread. The thread itself calls `releaseResources` before setting the running flag to false. Frame fence and acquire calls request finite timeouts, but the flag does not cancel an in-progress Vulkan call. JNI releases its window only after the renderer has been destroyed.

Source: [renderer.cpp, `releaseResources`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L366-L403).

```cpp
bool completionConfirmed = true;
if (m_vulkanDeviceInstance && !m_vulkanDeviceInstance->waitForSubmittedWork()) {
    completionConfirmed = false;
}
if (completionConfirmed && m_scene && !m_scene->waitForPresentation()) {
    completionConfirmed = false;
}
if (!completionConfirmed) {
    // A host failure gives no proof that pending work or the presentation engine has
    // released this generation. Leaking the device-owned objects is safer than invoking
    // destruction on resources the GPU may still reference. This is a last-resort path.
    (void) m_scene.release();
    // ... release all device-owned wrappers, surface and instance ...
    return;
}

m_scene.reset();
m_vulkanPipelineInstance.reset();
m_descriptorSetsInstance.reset();
m_vulkanSwapchainInstance.reset();
m_vulkanCommandBufferInstance.reset();
m_vulkanDeviceInstance.reset();
m_vulkanPhysicalDeviceInstance.reset();
m_vulkanSurfaceInstance.reset();
m_vulkanInstance.reset();
```

`Device::waitForSubmittedWork` retries `vkDeviceWaitIdle` every 50 ms for up to two seconds. A device-loss result counts as completion; any other persistent failure returns false. `Scene::waitForPresentation` retires every pending present fence with a two-second budget per fence; device loss counts as retirement. If either confirmation fails, the renderer intentionally leaks the generation rather than issuing destruction calls the GPU or WSI might still require. The process is about to lose the renderer, and the leak is bounded to that unprovable generation.

[`Scene::~Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L267-L294) clears its live renderables before destroying the per-image and per-slot synchronization objects. Their secondary command buffers are released while the command pool exists. [`Swapchain::~Swapchain`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L107-L114) resets framebuffers, render pass, depth, and MSAA in **that order**, then destroys its swapchain image views and the swapchain. Finally, destroying the device wrapper and surface wrapper releases the logical device and Android surface resources before the instance is reset.

```mermaid
sequenceDiagram
    participant A as Application cleanup
    participant R as Renderer destructor
    participant T as Render thread
    participant D as Logical device and WSI
    participant C as Scene and graphics resources
    participant S as Swapchain, Surface and Instance
    A->>R: m_renderer.reset
    R->>T: m_running false, then join
    T->>D: bounded vkDeviceWaitIdle retries
    T->>D: wait pending present fences
    alt Both confirmations succeed
        T->>C: reset Scene including synchronization, then pipeline and descriptors
        T->>S: reset command buffers, swapchain, device, surface and instance
    else A confirmation fails
        T->>C: release without destruction (leak the generation)
    end
    T-->>R: thread exits and clears the running flag
```

### Recreation

`Renderer::recreateSwapchain` is called from the frame loop on out-of-date, on a capability change detected by the 30-frame check when the window extent changed, and for up to three suboptimal results. It requires present fences, confirms submitted work and presentation retirement, then calls `createSwapchainResources()` with `oldSwapchain`. That function builds a complete new scene and graphics generation before replacing the members, so the new descriptors and pipeline never borrow destroyed old resources. If creation fails, the renderer stops the loop; teardown still uses the confirmations before attempting destruction.

## Vulkan Contract

- **Creation preconditions:** an instance and valid function resolution precede surface and device queries; the logical device and its selected queues precede dependent device resources. An enumerated queue family's capabilities and enabled device features must satisfy the selected path.
- **On successful initialization:** the frame loop should have valid wrappers, framebuffers for each image, compatible pipelines and descriptor resources, a valid graphics queue and presentation route, and a window reference that survives their use. The current code checks the selection results it depends on, but a device driver can still reject a specific resource combination.
- **Teardown preconditions:** stop further CPU submission, complete relevant GPU work, and account separately for presentation resources. C++ destruction of a wrapper orders CPU calls; it does not wait for GPU or WSI users unless the corresponding synchronization was established. When the proof is unavailable, leaking is the chosen failure mode.
- **Partial construction:** a throwing constructor does not execute the destructor of the object being constructed. Already constructed C++ members are unwound, but a raw handle acquired before the failure needs an owner or explicit cleanup. [`Util::CHECK_VK_RESULT`](../../app/src/main/cpp/src/zenith/graphics/util.h#L84-L90) invokes the supplied cleanup block, logs the operation and `VkResult` under `ZenithVK`, and throws on a non-success result. Swapchain, image/view/framebuffer, pipeline, and scene synchronization paths now perform local rollback; calls that bypass the helper need their own result handling.

The Vulkan references for this boundary are [device creation](https://docs.vulkan.org/refpages/latest/refpages/source/vkCreateDevice.html), [resource destruction](https://docs.vulkan.org/refpages/latest/refpages/source/vkDestroyDevice.html), the [Vulkan Guide on presentation resource lifetime](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html), and [swapchain maintenance1](https://docs.vulkan.org/refpages/latest/refpages/source/VkSwapchainPresentFenceInfoKHR.html).

## Inferred Intent

Concrete wrappers and exclusive ownership make the successful path easy to trace: the renderer builds context first, then render targets, then the scene that consumes them. Early pool creation lets targets and uploads reuse the graphics queue. A single JNI window owner makes whole-renderer replacement explicit; the trade-off is synchronous reconstruction inside the render thread when the surface changes. The generation commit order keeps the scene's borrows valid while old owners are released.

## Known Issues and Validation

- [Device negotiation and loader support](../TECHNICAL_AUDIT.md#7-device-negotiation-and-loader-support-are-incomplete): candidate selection, named extension loading, feature checks, and queue logging are implemented, but the loader still assumes a 64-bit path. Validate on each target ABI.
- [Android lifecycle, memory, and assets](../TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets): blocking initialization/teardown, remaining one-shot error handling, and texture reload require follow-up. Startup now reports failures through the JNI boundary and the render thread.
- [Presentation retirement](../TECHNICAL_AUDIT.md#3-presentation-semaphore-reuse-relies-on-the-wrong-completion-guarantee): present fences cover recreation and teardown when the device exposes maintenance1. The extension-absent path intentionally stops on out-of-date and has no explicit presentation-retirement proof. Validate both paths on the target device.
- Recreation and teardown have no device result for the current working tree. [Technical debt](../TECHNICAL_AUDIT.md#7-technical-debt-and-architectural-direction) still covers the fallback leak policy and any future need for a non-leaking shutdown without present fences.

Reading the source establishes the sequence and which return values are handled. Validating it on Android requires observing repeated surface creation/destruction, forced out-of-date and surface-loss paths, and validation messages for resources used or released on failure and shutdown paths.

## Future Considerations

The ownership graph can stay largely intact while remaining one-shot and upload paths gain explicit rollback. Moving initialization or teardown off the render thread depends on preserving the JNI window lifetime and the phase-based queue and pool ownership. A device without swapchain maintenance1 would need either a different semaphore-retirement strategy or acceptance of the current stop-and-rebuild behavior; that choice requires a compatibility decision.
