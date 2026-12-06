# Android, JNI, and the Render Thread

[Index](../README.md) · Next: [Engine Lifetime and Resource Ownership](engine-lifecycle-and-ownership.md)

Android owns the application and `SurfaceView` lifecycle. The native engine uses the platform surface to create a Vulkan presentation surface; it does not own the Activity or its view. This boundary explains why renderer initialization is tied to a surface callback and why shutdown must stop work that can still refer to that surface.

## As Implemented

### Application and Activity entry

[`ZenithApplication`](../../app/src/main/java/com/mcdev/zenithengine/ZenithApplication.kt#L9-L40) loads `libzenithengine.so` through `System.loadLibrary("zenithengine")`. Its `onCreate` copies the packaged vertex and fragment SPIR-V files and `statue.jpg`, `grass.jpg`, and `dummy.jpg` to `filesDir`, flattening each asset path to its basename. This is file preparation, not Vulkan initialization. Follow [descriptor and shader loading](descriptors-and-shaders.md#shader-modules-and-packaged-assets) for the connection between those files and the native pipeline.

[`MainActivity::onCreate`](../../app/src/main/java/com/mcdev/zenithengine/ui/main/MainActivity.kt#L15-L26) opens `ZenithBackendActivity` from the launcher button. The [Android manifest](../../app/src/main/AndroidManifest.xml#L5-L31) registers the backend as a non-exported landscape Activity. In [`ZenithBackendActivity::onCreate`](../../app/src/main/java/com/mcdev/zenithengine/ui/activities/ZenithBackendActivity.kt#L33-L86), the backend sets up its window and binding, creates the `SurfaceView`, installs a `SurfaceHolder.Callback2`, and inserts the view into `vulkanContainer`. The toolbar is Android UI; the native renderer draws to the surface, not the toolbar.

```mermaid
flowchart LR
    Application["ZenithApplication"]
    Launcher["MainActivity"]
    Activity["ZenithBackendActivity"]
    Toolbar["Android toolbar and FPS text"]
    View["SurfaceView in vulkanContainer"]
    Holder["SurfaceHolder.Callback2"]
    JNI["Activity JNI exports"]
    Native["ANativeWindow and native renderer"]
    Application -->|"load library and extract files"| Launcher
    Launcher -->|"startActivity"| Activity
    Activity --> Toolbar
    Activity --> View
    View --> Holder
    Holder -->|"surface events"| JNI
    JNI --> Native
    Native -->|"JNI metric getters polled by Activity"| Toolbar
```

### Surface callbacks

`surfaceCreated` and `surfaceChanged` call JNI inside `lifecycleScope.launch`. There is no explicit dispatcher switch: the Activity's lifecycle scope runs on the main dispatcher. The native initialization therefore runs on the Android main thread on this path, despite the `// in new thread` comment. `surfaceDestroyed` calls JNI directly.

Source: [ZenithBackendActivity surface creation and destruction](../../app/src/main/java/com/mcdev/zenithengine/ui/activities/ZenithBackendActivity.kt#L65-L74).

```kotlin
override fun surfaceCreated(holder: SurfaceHolder) {
    lifecycleScope.launch {
        // in new thread
        onSurfaceCreated(holder.surface)
    }
}

override fun surfaceDestroyed(holder: SurfaceHolder) {
    onSurfaceDestroyed(holder.surface)
}
```

The Activity declares the native methods itself. The `Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_...` exports in [`native-lib.cpp`](../../app/src/main/cpp/native-lib.cpp#L10-L37) implement the surface callbacks, and [the JNI exports in `renderer.cpp`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L166-L178) implement the metrics. This is the name-based JNI boundary: renaming or moving the Kotlin class changes the class name encoded in those C++ symbols.

Walk through the native callbacks on the successful single-surface path:

1. **`onSurfaceCreated`: acquire the window reference.** `ANativeWindow_fromSurface(env, sfc)` returns a native window reference from the Java surface. The JNI code stores it in `g_windowInstance`; it has not created a `VkSurfaceKHR` yet.
2. **`onSurfaceChanged`: create and run the engine.** The function builds a `std::pair` from `width` and `height` but does not use it; `format` and the incoming surface are not used to reconfigure a renderer. When `g_windowInstance` is non-null it executes `new Engine(g_windowInstance)` and calls `run`. `Engine` forwards the pointer into `Application`, and the renderer constructs `ZenithVK::Android::Surface` from it. Only after constructing the Vulkan context, scene, and demo resources does `Renderer::renderer()` start a `std::thread`. See [the exact construction order](engine-lifecycle-and-ownership.md#initialization).
3. **`onSurfaceDestroyed`: delete the engine.** `Engine::~Engine` calls `Application::onCleanup`, which resets the global renderer. The renderer stops and joins its loop before disposing of the Vulkan context. [`Android::Surface::~Surface`](../../app/src/main/cpp/src/zenith/android/surface_android.cpp#L11-L20) destroys the Vulkan surface on the successful path and calls `ANativeWindow_release`. The JNI code does not reset `g_engineInstance` or `g_windowInstance` after the delete. See [teardown](engine-lifecycle-and-ownership.md#teardown) for the actual order.

Source: [native-lib.cpp, `onSurfaceChanged` body](../../app/src/main/cpp/native-lib.cpp#L19-L24).

```cpp
auto pair = std::make_pair(width, height);

if (g_windowInstance != nullptr) {
    g_engineInstance = new ZenithVK::Core::Engine(g_windowInstance);
    g_engineInstance->run();
}
```

The source implements a one-window startup path, not a resize or resume state machine. `surfaceRedrawNeeded` is empty. The Back callback calls `finish()`; rendering shutdown is driven through the surface callback, not by a direct native call in the Back handler.

```mermaid
sequenceDiagram
    participant UI as Android main thread
    participant H as SurfaceHolder callback
    participant J as JNI bridge
    participant E as Engine and Application
    participant R as Renderer
    participant T as Native render thread
    UI->>H: surfaceCreated
    H->>J: onSurfaceCreated in lifecycleScope on main
    J->>J: ANativeWindow_fromSurface into g_windowInstance
    UI->>H: surfaceChanged
    H->>J: onSurfaceChanged in lifecycleScope on main
    alt g_windowInstance is non-null
        J->>E: new Engine and run
        E->>R: construct Renderer
        R->>R: initialize Vulkan and try to build the demo scene
        E->>R: renderer
        alt Scene construction succeeded
            R->>T: start std::thread
            Note over UI,T: The frame loop is native. Construction above ran on main.
        else Scene construction failed
            Note over R: The constructor logged the error. No thread starts.
        end
    else g_windowInstance is null
        Note over J: No Engine is created.
    end
```

```mermaid
sequenceDiagram
    participant UI as Android main thread
    participant J as JNI bridge
    participant E as Engine and Application
    participant R as Renderer
    participant T as Native render thread
    participant S as Android Surface wrapper
    UI->>J: surfaceDestroyed calls onSurfaceDestroyed
    J->>J: delete g_engineInstance
    alt Engine existed and reached normal initialization
        J->>E: destructor calls onCleanup
        E->>R: g_renderer.reset
        R->>T: set m_running false and join
        T-->>R: frame loop has exited
        R->>R: device wait and wrapper teardown
        R->>S: destroy Vulkan surface and release ANativeWindow
    else no Engine was created
        Note over J,S: No Surface wrapper releases a reference acquired earlier.
    end
    Note over J: The globals are not cleared here.
```

### Thread and metrics boundary

After constructing the renderer and scene, [`Renderer::renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L114-L144) creates the thread that runs `drawScene()` and calls `update()` after an accepted present request. If scene creation failed, this function returns without starting a thread. The native `m_running` is the loop's atomic stop flag. The native destructor clears it before joining, and the render thread also clears it on exit. See [frame result handling](frame-lifecycle-and-synchronization.md#frame-result-handling) for retry and exit behavior. The Activity's separate `AtomicBoolean running` controls its metric polling coroutine and is set to `false` in `onDestroy`; it does not stop the C++ loop.

[`onPostCreate`](../../app/src/main/java/com/mcdev/zenithengine/ui/activities/ZenithBackendActivity.kt#L89-L112) polls `getCurrentFPS()` and `getCurrentFrameTime()` and then delays for 1,000 ms. It displays FPS only. The metric source is a CPU-side loop interval, explained in [Frame Lifecycle](frame-lifecycle-and-synchronization.md#what-the-frame-metrics-measure). The JNI getters read the plain native globals being written by the render thread. The two atomic flags are not synchronization for those floats.

## Vulkan Contract

Android's Java `Surface`, `ANativeWindow`, and Vulkan `VkSurfaceKHR` are distinct objects. [`Surface::createAndroidSurface`](../../app/src/main/cpp/src/zenith/android/surface_android.cpp#L22-L40) passes the `ANativeWindow` in `VkAndroidSurfaceCreateInfoKHR` to `vkCreateAndroidSurfaceKHR`, resolved for the instance. The resulting surface is then used to query presentation support and create the swapchain. All swapchains for a surface must be destroyed before [`vkDestroySurfaceKHR`](https://docs.vulkan.org/refpages/latest/refpages/source/vkDestroySurfaceKHR.html). Destroying the Vulkan object severs the association with the native surface; the `ANativeWindow_fromSurface` reference still needs a matching `ANativeWindow_release`.

| Boundary | Preconditions | Postconditions and lifetime requirements |
| --- | --- | --- |
| Java surface → native window | A live Java surface can be passed into JNI; the native acquisition is checked before use. | A successful acquisition adds one reference. Exactly one owner must release it, including if renderer construction never completes. |
| Native window → Vulkan surface | The instance and required Android WSI entry point are valid, and the backed window remains available. | The wrapper holds a Vulkan surface used by device selection and the swapchain. Keep the window and instance valid for that use. |
| Surface destruction | Native work that can still access the surface must stop before Android takes it back. | Thread shutdown, swapchain resource release, and presentation completion require their respective guarantees. Calling the destructor alone is not an asynchronous cancellation mechanism. |
| JNI metric read | The writer and reader need a defined cross-thread handoff. | Each read must see a safely published snapshot. Atomic stop flags do not make unrelated floats safe to read concurrently. |

These are contracts the implementation must satisfy, not guarantees inferred from the existence of a callback. The [resource lifetime table](engine-lifecycle-and-ownership.md#ownership-and-dependencies) and [presentation synchronization](frame-lifecycle-and-synchronization.md#vulkan-contract) separate CPU ownership from GPU and WSI completion.

## Inferred Intent

Tying renderer lifetime to `SurfaceHolder` is consistent with the renderer depending on a real presentation target. Starting the draw loop on its own thread allows the UI to service input and metric updates once initialization returns, and keeping normal drawing on one thread simplifies Vulkan queue and command pool access. The trade-off is that device creation, decoding, uploads, and teardown waits still occupy the UI callback on the current path. The amount of latency is not known from the source.

## Known Issues and Validation

See [Android lifecycle, memory, and assets in the audit](../TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets) for repeated `surfaceChanged` overriding an engine pointer, window references that are not balanced on all paths, the main-thread waits, the metrics data race, and the API 30 call despite `minSdk = 24`. The normal startup diagram is conditional on successful creation; it does not establish that repeated changes or partial initialization preserve the same ownership.

For a manual smoke test, launch from Android Studio on a Vulkan-capable `arm64-v8a` target with API 30 or later and tap **Zenith backend**. The expected scene, if setup and submission succeed, is a rotating textured quad. Exit using Back and reopen the viewport. For lifecycle validation, trace callback ordering on entry, size changes, exit, and reopening; measure time in initialization or `join` on the main thread and check whether window acquisitions and releases balance. Metric publication needs a concurrency check separately from observing a plausible FPS number.

## Future Considerations

A single explicit window owner across acquisition, construction, and release would make the current JNI boundary easier to reason about. Moving expensive work away from the main callback or publishing a synchronized metric snapshot are local options. Any thread placement change would have to preserve the surface callback's lifetime contract and the queue and pool synchronization described in [Command Buffer Recording](command-buffers.md#vulkan-contract).
