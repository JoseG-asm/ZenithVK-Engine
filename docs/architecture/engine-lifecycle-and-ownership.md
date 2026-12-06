# Engine Lifetime and Resource Ownership

[Index](../README.md) · Previous: [Android, JNI, and the Render Thread](android-lifecycle.md) · Next: [Swapchain, Render Targets, and Graphics Pipeline](render-targets-and-pipeline.md)

The native engine assembles concrete subsystem wrappers around a single renderer. This chapter traces their construction and destruction and distinguishes C++ ownership from Vulkan handle dependencies. The [Android chapter](android-lifecycle.md#surface-callbacks) explains where the window reference originates; [Frame Lifecycle](frame-lifecycle-and-synchronization.md) explains which work can still be pending after a call returns.

## As Implemented

### Entry and dispatch

[`Engine::Engine`](../../app/src/main/cpp/src/zenith/core/engine.cpp#L7-L19) stores a `unique_ptr<Application>`. `Engine::run` calls initialization first and the main loop entry second; it does not instantiate a thread itself. `Engine` and `Application` implement `IEngine` and `IApplication`. The active path constructs and destroys their concrete types.

Source: [application.cpp, renderer ownership and entry](../../app/src/main/cpp/src/zenith/core/application.cpp#L10-L22).

```cpp
void ZenithVK::Core::Application::onInitRenderer() {
    m_renderer.reset();
    m_renderer = std::make_unique<Graphics::Renderer>(m_androidNativeWindow);
}

void ZenithVK::Core::Application::onMainLoop() {
    m_renderer->renderer();
}

void ZenithVK::Core::Application::onCleanup() {
    // destroy renderer
    m_renderer.reset();
}
```

`Application` borrows the window pointer and owns its renderer in `m_renderer`. JNI owns the native window and active engine. On a second `surfaceChanged`, it destroys the previous engine and joins its renderer before creating a replacement for the same window.

[`Driver::GetDriver`](../../app/src/main/cpp/src/zenith/graphics/driver.h#L12-L43) creates a function-local static driver. The [driver constructor](../../app/src/main/cpp/src/zenith/graphics/driver.cpp#L3-L13) opens `system/lib64/libvulkan.so` with `dlopen` and resolves initial PFNs with `dlsym`. `Instance` calls the loader entry points, and `Surface` and device enumeration resolve instance functions using `vkGetInstanceProcAddr`. Wrappers store the typed PFNs they use. This permits explicit Vulkan calls without a separate graphics API facade. The current loading and feature checks are not complete; see [audit finding 7](../TECHNICAL_AUDIT.md#7-device-negotiation-and-loader-support-are-incomplete).

### Initialization

[`Renderer::Renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L55-L136) runs synchronously before the render thread starts. Follow the dependency order:

| Step | What the constructor does | Why it is needed at that point |
| --- | --- | --- |
| 1. Instance and surface | Requires `vkDeviceWaitIdle` for teardown, creates `Instance` with the native Debug opt-in flag, reads window dimensions, and constructs `Android::Surface`. | A Vulkan instance gives scope to physical-device queries and creates the WSI surface backed by the existing window. The [optional validation configuration](#debug-validation) is selected before creating the instance. |
| 2. Physical and logical device | Passes the surface, `VK_KHR_swapchain`, and requested `fillModeNonSolid`, `samplerAnisotropy`, and `sampleRateShading` to `PhysicalDevice`; creates `Device` and retrieves graphics and presentation queues. | Presentation support is queried against the actual surface. The logical device and queues must exist before allocating command pools, images, and other device resources. Requests and capabilities are distinct; the current selection code does not fully enforce that distinction. |
| 3. Command wrapper and pool | Constructs `CommandBuffer`, which creates its `CommandPool` and the fence used for one-shot work. | The swapchain construction chain uses a one-shot command for its depth image transition; it needs the pool before it needs per-image primary recordings. |
| 4. Swapchain and render targets | Creates `Swapchain` with a null custom extent pointer, even though the constructor calculated a `customExtent`. `Swapchain` creates the swapchain images/views, then `Msaa`, `DepthBuffer`, `Renderpass`, and `Framebuffer`. | The actual image count, extent, format, render pass, and views are inputs to later allocations and graphics state. See [Render Targets](render-targets-and-pipeline.md). |
| 5. Descriptor layouts and pipeline | Creates `DescriptorSet`, including its layouts and pool, then creates `Pipeline`, loading the two packaged shader modules and forming a pipeline layout. | The pipeline needs the descriptor layouts and compatible render pass; the individual descriptor sets can be allocated afterward. |
| 6. Per-image resources | Calls `allocateDescriptorSets()` and then `createCommandBuffers()` using the established image count. | This is where the actual `N` fixes the number of camera/transform sets and primary command buffers, independently of the number of frame slots. |
| 7. Scene and object | Constructs `Scene` with two graphics fences and acquire semaphores, plus one render-finished semaphore per swapchain image. Then constructs one `Renderable` and transfers it into the scene under `"cube"`. | The actual image count sizes the presentation semaphore table. The demo's texture, camera/transform buffers, mesh, and secondaries need the graphics context, descriptors, and pool to exist. Recording for a given image is deferred to drawing. |
| 8. Render thread | `Engine::run` proceeds to `Application::onMainLoop` only after successful initialization. | The new thread traverses the completed scene and context. Startup exceptions unwind through the JNI boundary and prevent a thread from using partial resources. |

Source: [renderer.cpp, per-image allocation and scene creation](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L105-L113).

```cpp
// create all primary command buffers to frames
m_descriptorSetsInstance->allocateDescriptorSets();
m_vulkanCommandBufferInstance->createCommandBuffers(m_vulkanSwapchainInstance.get());

// create new scene
m_scene = std::make_unique<Scene>(m_vulkanPipelineInstance.get(),
                                  m_descriptorSetsInstance.get(),
                                  m_vulkanSwapchainInstance.get(), m_vulkanDeviceInstance.get(),
                                  m_vulkanCommandBufferInstance.get());
```

The `.get()` calls provide borrowed contexts for allocation or scene use. If synchronization initialization fails, `Scene` rolls back its handles before propagating the error. Completed renderer members unwind before [JNI catches the startup exception](android-lifecycle.md#surface-callbacks); the window remains available to a later callback. Other raw-handle creation paths still need their own rollback. See [what Scene owns](scene-and-components.md#what-scene-owns).

```mermaid
sequenceDiagram
    participant E as Engine
    participant A as Application
    participant R as Renderer constructor
    participant D as Vulkan instance and device wrappers
    participant C as CommandBuffer and CommandPool
    participant S as Swapchain
    participant P as Descriptors and Pipeline
    participant O as Scene and Renderable
    E->>A: onInitRenderer
    A->>R: make_unique Renderer
    R->>D: create Instance with optional Debug validation
    R->>D: create Surface, select PhysicalDevice and create Device
    R->>C: create pool and one-shot fence
    R->>S: create swapchain and views, MSAA, depth, render pass, framebuffers
    S->>C: one-shot depth layout transition during setup
    R->>P: create descriptor layouts and pool, then Pipeline
    R->>P: allocate per-image descriptor sets
    R->>C: allocate per-image primary buffers
    R->>O: create Scene with slot and image synchronization
    alt Initialization succeeds
        R->>O: create Renderable and addObject
        R-->>A: store constructed renderer in m_renderer
        E->>A: onMainLoop
        A->>R: renderer starts native thread
    else Initialization fails
        Note over E,R: Completed owners unwind. The JNI callback logs the exception and no thread starts.
    end
```

### Instance, device, and queues

[`Instance::createInstance`](../../app/src/main/cpp/src/zenith/graphics/devices/instance.cpp#L114-L132) uses the API version reported by `vkEnumerateInstanceVersion` and requests [`VK_KHR_surface` and `VK_KHR_android_surface`](../../app/src/main/cpp/src/zenith/graphics/devices/instance.cpp#L11-L15). An instance scopes enumeration and surfaces; it does not create queues.

1. [`PhysicalDevice::pickPhysicalDevice`](../../app/src/main/cpp/src/zenith/graphics/devices/physical_device.cpp#L18-L39) enumerates physical device handles; its loop assigns the result each time `isSuitableDevice` accepts a candidate. It does not score or prefer a device type.
2. [`PhysicalDevice::isSuitableDevice`](../../app/src/main/cpp/src/zenith/graphics/devices/physical_device.cpp#L41-L104) scans queue family properties for `VK_QUEUE_GRAPHICS_BIT` and checks presentation support separately for each family against the current surface. It checks required extension names and whether both family indices are populated. It queries features but does not compare them to the requested feature mask, and the scan reuses the index record across candidates.
3. [`Device::createLogicalDevice`](../../app/src/main/cpp/src/zenith/graphics/devices/device.cpp#L22-L69) deduplicates the two indices and requests one queue of priority `1.0` from each distinct family. It passes the requested features and extension names to `vkCreateDevice`, then retrieves queue `0` from each selected family. If both indices are the same, both roles use the same device queue. If they differ, the swapchain uses concurrent sharing between the two families; see [swapchain selection](render-targets-and-pipeline.md#swapchain-selection).

For example, with graphics family `0` and present family `1`, graphics commands and startup uploads use a pool for family `0`. The present wrapper uses queue `0` **of family `1`**. A family index identifies a set of supported operations; a queue index selects an enabled queue within that family. The different indices do not predict how much work will overlap on the hardware.

### Debug validation

[`app/build.gradle.kts`](../../app/build.gradle.kts) passes `ZENITHVK_ENABLE_VULKAN_VALIDATION=ON` to [CMake](../../app/src/main/cpp/CMakeLists.txt) only for the Android `debug` variant when the Gradle property `zenithvkVulkanValidation` is `true`. The property defaults to off and the `release` variant passes `OFF` explicitly. The compile definition controls the validation request in `Instance` and [logging for retry and suboptimal frame results](frame-lifecycle-and-synchronization.md#debug-frame-diagnostics). Frame-stopping errors are logged in all builds. The application does not package a validation layer as part of this setup.

1. **The layer checks API use.** With the opt-in enabled, [`Instance::checkValidationLayerSupport`](../../app/src/main/cpp/src/zenith/graphics/devices/instance.cpp#L101-L112) looks for `VK_LAYER_KHRONOS_validation`. Missing or unsuccessful discovery leaves the app's layer list empty. Instance enumeration retries `VK_INCOMPLETE` a bounded number of times.
2. **Layer settings request synchronization checks.** [`Instance::createInstance`](../../app/src/main/cpp/src/zenith/graphics/devices/instance.cpp#L147-L199) enumerates instance extensions both globally and for the named layer. It requests `validate_sync` through `VK_EXT_layer_settings` if the Khronos layer advertises it, otherwise it uses `VK_EXT_validation_features` if advertised. If neither is available, core validation can still run. Structures in `VkInstanceCreateInfo::pNext` are supplied along with their enabled extensions and remain alive for the call. If creation returns `VK_ERROR_LAYER_NOT_PRESENT` or `VK_ERROR_EXTENSION_NOT_PRESENT` with the layer requested, the renderer logs the result and retries once with the required WSI extensions alone.
3. **The messenger routes messages.** When `VK_EXT_debug_utils` is advertised, the instance create info includes the debug callback for creation and destruction diagnostics. After successful creation, [`Instance::setupDebugMessenger`](../../app/src/main/cpp/src/zenith/graphics/devices/instance.cpp#L234-L257) resolves and checks both messenger functions before registering the persistent messenger. If unavailable or creation fails, the instance can still run and the layer's own log output may be available. The callback sends message type, ID (including VUIDs when supplied), and text to Logcat under `ZenithVK`, and returns `VK_FALSE`. The instance destroys the messenger before destroying the instance, and only if a messenger was created.

```mermaid
flowchart TD
    Request{"Debug opt-in enabled?"}
    Layer{"Khronos validation layer available?"}
    Configure["Request validation and select advertised sync settings and debug utils"]
    Create["Call vkCreateInstance with the selected diagnostics"]
    Retry{"Layer or extension reported missing?"}
    Required["Call vkCreateInstance with required WSI extensions only"]
    Messenger["After successful creation, register a messenger if supported"]
    Continue["Continue initialization after successful instance creation"]
    Request -->|No| Required
    Request -->|Yes| Layer
    Layer -->|No| Required
    Layer -->|Yes| Configure --> Create --> Retry
    Retry -->|Yes| Required
    Retry -->|No and creation succeeds| Messenger --> Continue
    Required -->|Success| Continue
```

Other instance creation errors still follow the existing fatal path. The instance logs the layer it requested, which synchronization settings it passed, and whether the debug messenger is active. Confirm the layer's effective configuration in its own output. `PERFORMANCE` messages flag API usage patterns; they are not GPU timing measurements. Use this mode for correctness diagnosis and disable validation for measurements of the normal renderer.

#### Manual Debug validation in Android Studio

1. On a supported Vulkan-capable `arm64-v8a` device, run the `debug` variant with the property unset and no externally forced validation layer. Tap **Zenith backend** and capture the first renderer error, if any, in Logcat. The app should not log a Debug validation request in this configuration.
2. Add `zenithvkVulkanValidation=true` to `gradle.properties` in the Gradle user home and sync the project. Run the `debug` variant again on a target without the layer available. Filter Logcat for `ZenithVK`. Expect `layer=unavailable` and continuation past *optional diagnostic setup* if the required Vulkan instance can be created. This does not imply that later renderer initialization succeeds.
3. Make an ABI-matched `VK_LAYER_KHRONOS_validation` available to the Debug app using the [Android validation layer instructions](https://developer.android.com/ndk/guides/graphics/validation-layer). With the opt-in still on, run again. Check the `Vulkan debug validation requested` line for the layer, sync settings, and messenger state; check the layer output (also filter for `VALIDATION`) for its active settings. Record the first VUID or `SYNC-HAZARD` if one occurs, or record how far initialization and rendering progressed. When drawing is reached, capture [the frame result diagnostics](frame-lifecycle-and-synchronization.md#debug-frame-diagnostics) during normal drawing and surface changes.
4. Restore the project property to off and remove any external layer forcing before comparing normal frame timing. The audited startup defects may stop the run before any frame-level validation can be collected; retain that distinction in the results.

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
    FrameSync["Slot fences and acquire semaphores, image render-finished semaphores"]
    Object["Renderable"]
    Encoder["CommandEncoder"]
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
    Swapchain -.->|"borrows for one-shot copies and transitions"| Commands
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
    Object -->|"owns"| Encoder
    Encoder -.->|"allocates secondary buffers from"| Pool
    Encoder -.->|"binds sets provided by"| Descriptors
```

| Resource | Owner or release responsibility | Lifetime requirement |
| --- | --- | --- |
| `ANativeWindow` reference and `VkSurfaceKHR` | JNI owns and releases the window reference; `Android::Surface` destroys its Vulkan surface. | JNI releases the window after its engine and renderer, including on replacement or when startup never succeeds. |
| Physical and logical device | Renderer owns both wrappers. `PhysicalDevice` records an enumerated handle; `Device` destroys the logical device. Queues are retrieved from it, not separately destroyed. | Device resources and submitted work must be dealt with before the logical device is destroyed. |
| Swapchain images and views | `VkImage` handles are obtained from the swapchain. `Swapchain` owns the created views and destroys the swapchain, rather than explicitly destroying each swapchain image. | Framebuffers and submissions refer to the views and images. Retiring presentation has a separate completion requirement from idling graphics work. |
| Render targets | `Swapchain` owns `Msaa`, `DepthBuffer`, `Renderpass`, and `Framebuffer`. Framebuffers refer to those views and to the view of the selected swapchain image. | Attachment and framebuffer identity affects recordings and pipeline compatibility. Shared attachments have additional reuse constraints across images. |
| Commands | `CommandBuffer` owns the pool and primary commands; `CommandEncoder` takes and frees secondary allocations from that pool. | The pool must outlive the allocations. Referencing primaries must not be submitted with invalid secondaries, and no buffer can be reset or freed while its use is pending. |
| Descriptors, pipeline, and draw resources | `DescriptorSet` owns the pool and set layouts; `Pipeline` owns its layout, pipeline, and shader wrappers. Scene owns objects; objects own draw resources. | Sets reference buffers, image views, and samplers without owning them. Their resources and recorded bindings must remain valid for execution. See [Descriptors](descriptors-and-shaders.md). |
| Frame synchronization objects | `Scene` creates and destroys the acquire semaphore and graphics fence for each of two slots, plus one render-finished semaphore for each image of the current swapchain. The one-shot fence is owned by `CommandBuffer`. | Slot reuse relies on graphics completion. Reuse of a render-finished semaphore relies on the acquire dependency for the same image. Final presentation retirement requires its own proof before destroying these semaphores. |

### Teardown

The normal surface callback resets `Engine`; its destructor calls `Application::onCleanup`, which resets `m_renderer`. Within the renderer, stop and join happen before the device wait. Frame fence and acquire calls request finite timeouts. The flag does not cancel an in-progress Vulkan call, and the device wait itself has no timeout. JNI releases its window after the renderer has been destroyed.

Source: [renderer.cpp, `Renderer::~Renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L172-L190).

```cpp
ZenithVK::Graphics::Renderer::~Renderer() {
    const TraceSection trace("ZenithVK teardown");
    m_running.store(false);
    if (m_renderThread.joinable()) m_renderThread.join();

    if (m_vulkanDeviceInstance) {
        Util::logVkResult(m_deviceWaitIdle(m_vulkanDeviceInstance->GetDevice()), "vkDeviceWaitIdle (renderer teardown)");
    }

    m_scene.reset();
    m_descriptorSetsInstance.reset();
    m_vulkanPipelineInstance.reset();
    m_vulkanCommandBufferInstance.reset();
    m_vulkanSwapchainInstance.reset();
    m_vulkanDeviceInstance.reset();
    m_vulkanPhysicalDeviceInstance.reset();
    m_vulkanSurfaceInstance.reset();
    m_vulkanInstance.reset();
}
```

[`Scene::~Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L113-L133) clears its live renderables before destroying the per-image and per-slot synchronization objects. Their secondary command buffers are released while the command pool exists. [`Swapchain::~Swapchain`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L51-L62) explicitly resets MSAA, depth, render pass, and framebuffer wrappers in **that order**, then destroys its swapchain image views and the swapchain. This is the source order, not a proposed general destruction order. Finally, destroying the device wrapper and surface wrapper releases the logical device and Android surface resources before the instance is reset.

```mermaid
sequenceDiagram
    participant A as Application cleanup
    participant R as Renderer destructor
    participant T as Render thread
    participant D as Logical device
    participant C as Scene and graphics resources
    participant S as Swapchain, Surface and Instance
    A->>R: m_renderer.reset
    R->>T: m_running false, then join
    T-->>R: frame loop has exited
    R->>D: call vkDeviceWaitIdle for the logical device
    Note over R,D: A non-success result is logged. Presentation retirement needs its own guarantee.
    R->>C: reset Scene including slot and image synchronization, then the remaining graphics wrappers
    R->>S: reset Swapchain
    R->>D: reset Device then PhysicalDevice wrapper
    R->>S: reset Surface then Instance
```

## Vulkan Contract

- **Creation preconditions:** an instance and valid function resolution precede surface and device queries; the logical device and its selected queues precede dependent device resources. An enumerated queue family's capabilities and enabled device features must satisfy the selected path.
- **On successful initialization:** the frame loop should have valid wrappers, framebuffers for each image, compatible pipelines and descriptor resources, a valid graphics queue and presentation route, and a window reference that survives their use. The current code performs the calls in the order above, but an ignored allocation or query result can violate the expected postcondition.
- **Teardown preconditions:** stop further CPU submission, complete relevant GPU work, and account separately for presentation resources. C++ destruction of a wrapper orders CPU calls; it does not wait for GPU or WSI users unless the corresponding synchronization was established.
- **Partial construction:** a throwing constructor does not execute the destructor of the object being constructed. Already constructed C++ members are unwound, but a raw handle acquired before the failure needs an owner or explicit cleanup. [`Util::CHECK_VK_RESULT`](../../app/src/main/cpp/src/zenith/graphics/util.h#L84-L90) invokes the supplied cleanup block, logs the operation and `VkResult` under `ZenithVK`, and throws on a non-success result. Many call sites pass an empty block; calls that bypass the helper need their own result handling.

The Vulkan references for this boundary are [device creation](https://docs.vulkan.org/refpages/latest/refpages/source/vkCreateDevice.html), [resource destruction](https://docs.vulkan.org/refpages/latest/refpages/source/vkDestroyDevice.html), and the [Vulkan Guide on presentation resource lifetime](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html).

## Inferred Intent

Concrete wrappers and exclusive ownership make the successful path easy to trace: the renderer builds context first, then render targets, then the scene that consumes them. Early pool creation lets depth and uploads reuse the graphics queue. A single JNI window owner makes whole-renderer replacement explicit; the trade-off is synchronous reconstruction in the surface callback.

## Known Issues and Validation

- [Device negotiation and loader support](../TECHNICAL_AUDIT.md#7-device-negotiation-and-loader-support-are-incomplete): ABI and feature compatibility, including unsupported functions and a candidate device that cannot present.
- [Android lifecycle, memory, and assets](../TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets): blocking initialization/teardown and remaining raw-resource rollback gaps require follow-up.
- [Presentation retirement](../TECHNICAL_AUDIT.md#3-presentation-semaphore-reuse-relies-on-the-wrong-completion-guarantee): [per-image semaphore reuse](frame-lifecycle-and-synchronization.md#two-slots-and-independent-image-indices) uses the next acquire dependency. Shutdown may have no subsequent acquire for an image; the renderer's device wait provides no explicit presentation completion proof. [Technical debt](../TECHNICAL_AUDIT.md#7-technical-debt-and-architectural-direction) covers additional latent ownership and destructor contracts.

Reading the source establishes the sequence and which return values are handled. Validating it on Android requires observing repeated surface creation/destruction and checking validation messages for resources used or released on failure and shutdown paths.

## Future Considerations

The ownership graph can stay largely intact while the remaining raw-handle creation paths gain explicit rollback. Moving initialization or teardown off the main thread depends on preserving the JNI window lifetime and the phase-based queue and pool ownership.
