# Android, JNI, and the Render Thread

[Index](../README.md) · Next: [Engine Lifetime and Resource Ownership](engine-lifecycle-and-ownership.md)

Android owns the application and `SurfaceView` lifecycle. The native engine uses the platform surface to create a Vulkan presentation surface; it does not own the Activity or its view. This boundary explains why renderer initialization is tied to a surface callback and why shutdown must stop work that can still refer to that surface.

## As Implemented

### Application and Activity entry

[`ZenithApplication`](../../app/src/main/java/com/mcdev/zenithengine/ZenithApplication.kt#L9-L40) loads `libzenithengine.so` through `System.loadLibrary("zenithengine")`. Its `onCreate` copies the packaged vertex and fragment SPIR-V files and `statue.jpg`, `grass.jpg`, and `dummy.jpg` to `filesDir`, flattening each asset path to its basename. This is file preparation, not Vulkan initialization. Follow [descriptor and shader loading](descriptors-and-shaders.md#shader-modules-and-packaged-assets) for the connection between those files and the native pipeline.

[`MainActivity::onCreate`](../../app/src/main/java/com/mcdev/zenithengine/ui/main/MainActivity.kt#L15-L26) opens `ZenithBackendActivity` from the launcher button. The [Android manifest](../../app/src/main/AndroidManifest.xml#L5-L31) registers the backend as a non-exported landscape Activity. In [`ZenithBackendActivity::onCreate`](../../app/src/main/java/com/mcdev/zenithengine/ui/activities/ZenithBackendActivity.kt#L31-L78), the backend uses the AndroidX insets types for the existing system bar behavior across the declared Android API range, then installs its `SurfaceHolder.Callback2`. The toolbar is Android UI; the native renderer draws to the surface.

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

All three `SurfaceHolder` callbacks call JNI synchronously on the Android main thread. This keeps acquisition, replacement, and release in callback order and gives the JNI-owned state a single writer. Initialization and teardown still run on that thread.

Source: [ZenithBackendActivity surface creation and destruction](../../app/src/main/java/com/mcdev/zenithengine/ui/activities/ZenithBackendActivity.kt#L59-L65).

```kotlin
override fun surfaceCreated(holder: SurfaceHolder) {
    onSurfaceCreated(holder.surface)
}

override fun surfaceDestroyed(holder: SurfaceHolder) {
    onSurfaceDestroyed(holder.surface)
}
```

The Activity declares the native methods itself. The `Java_com_mcdev_zenithengine_ui_activities_ZenithBackendActivity_...` exports in [`native-lib.cpp`](../../app/src/main/cpp/native-lib.cpp#L31-L89) implement the surface callbacks, and [the JNI exports in `renderer.cpp`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L411-L424) implement the metrics. This is the name-based JNI boundary: renaming or moving the Kotlin class changes the class name encoded in those C++ symbols.

Walk through the native callbacks on the successful single-surface path:

1. **`onSurfaceCreated`: acquire the window reference.** The JNI bridge owns the reference returned by `ANativeWindow_fromSurface` through `g_window` and retains a JNI global reference to identify the active Java `Surface`. A new surface replaces the previous one only after acquisition succeeds; replacement first releases the old engine and window.
2. **`onSurfaceChanged`: restart for the current surface.** Ignore other surfaces, stop any previous engine before replacement, and start an engine only for positive dimensions. `Engine`/`Application` borrow the window. On failure, the local engine unwinds and the callback logs the exception without publishing an engine; the window stays owned by JNI until destruction or replacement. See [initialization](engine-lifecycle-and-ownership.md#initialization).
3. **`onSurfaceDestroyed`: release the current surface.** A matching callback first destroys the engine and its renderer, which joins the frame thread and destroys the `VkSurfaceKHR`. Then JNI releases its native window and Java references, even if startup never reached Vulkan. A callback for an older Java surface leaves the current owner alone.

Source: [native-lib.cpp, renderer replacement and JNI exception boundary](../../app/src/main/cpp/native-lib.cpp#L40-L57).

```cpp
if (!isCurrentSurface(env, sfc)) {
    return;
}

g_engine.reset();
if (width <= 0 || height <= 0) {
    return;
}

try {
    auto engine = std::make_unique<Engine>(g_window.get());
    engine->run();
    g_engine = std::move(engine);
} catch (const std::exception& error) {
    __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Renderer startup failed: %s", error.what());
} catch (...) {
    __android_log_print(ANDROID_LOG_ERROR, Util::VULKAN_LOG_TAG, "Renderer startup failed: unknown exception");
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
    H->>J: onSurfaceCreated on main
    J->>J: acquire and retain window and Java surface reference
    UI->>H: surfaceChanged
    H->>J: onSurfaceChanged on main
    alt Surface matches the active window
        J->>J: reset the previous engine before replacement
        opt Dimensions are positive
            J->>E: construct Engine and run
            E->>R: construct Renderer
            R->>R: initialize Vulkan and demo scene
            alt Initialization succeeds
                E->>R: renderer
                R->>T: start std::thread
                E-->>J: retain engine
            else Startup fails
                Note over J,R: Owners unwind. JNI logs the exception and retains the window.
            end
        end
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
    alt Surface matches the active window
        opt Engine exists
            J->>E: reset engine
            E->>R: reset Application's renderer
            R->>T: set m_running false and join
            T-->>R: frame loop has exited
            R->>R: device wait and wrapper teardown
            R->>S: destroy Vulkan surface
        end
        J->>J: release ANativeWindow and delete Java global reference
    end
```

### Thread and metrics boundary

After constructing the renderer and scene, [`Renderer::renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L212-L228) creates the thread that runs the frame. Its `m_running` is an atomic stop flag cleared before the destructor joins the thread. The Activity's separate `AtomicBoolean running` controls metric polling and is cleared in `onDestroy`; it does not stop the C++ loop. See [frame result handling](frame-lifecycle-and-synchronization.md#frame-result-handling-and-swapchain-recreation) for retry and exit behavior.

The Activity's `EngineBridge` polls one consolidated `getTelemetry()` entry every 500 ms from the lifecycle-aware repository. The native side copies the published telemetry slot under its short lock, releases it, and then builds the typed Kotlin DTO; it reads no Vulkan handle and performs no GPU wait. The snapshot reports the effective scene, lifecycle, frame interval and counters, so the UI no longer calls the separate `getActiveScene()`, `getCurrentFPS()` or `getCurrentFrameTime()` exports. See [native telemetry](../TELEMETRY.md) and [frame metrics](frame-lifecycle-and-synchronization.md#what-the-frame-metrics-measure).

## Vulkan Contract

Android's Java `Surface`, `ANativeWindow`, and Vulkan `VkSurfaceKHR` are distinct objects. [`Surface::createAndroidSurface`](../../app/src/main/cpp/src/zenith/android/surface_android.cpp#L15-L36) passes the borrowed window in `VkAndroidSurfaceCreateInfoKHR` to `vkCreateAndroidSurfaceKHR`, resolved for the instance. The resulting surface is then used to query presentation support and create the swapchain. All swapchains for a surface must be destroyed before [`vkDestroySurfaceKHR`](https://docs.vulkan.org/refpages/latest/refpages/source/vkDestroySurfaceKHR.html); JNI separately balances the reference it acquired from the Java surface.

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

The [audit's Android findings](../TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets) include the original window ownership and metrics races. The callbacks now contain startup exceptions and release the prior engine before replacement. Main-thread initialization and teardown still need measurement; a device that cannot initialize Vulkan can still enter the backend and log a startup error.

For a manual smoke test, open **Zenith backend** on a supported Vulkan-capable `arm64-v8a` target. Verify the first textured frame, then resize or recreate the surface, exit using Back, and reopen. Check that a replacement starts only after the old render thread joins. Inspect the FPS and frame time getters during normal rendering and confirm the sample returns to zero after the thread exits. In a startup failure run, destroying the surface should still release the window even though JNI retained no engine. Test API 24–29 separately if a device is available to verify the insets call. Use the [CPU trace procedure](frame-lifecycle-and-synchronization.md#cpu-trace-and-gpu-baseline) to distinguish initialization, frame processing, and teardown time.

## Future Considerations

Moving expensive work away from the main callback would have to preserve the surface lifetime contract and the queue and pool synchronization described in [Command Buffer Recording](command-buffers.md#vulkan-contract).
