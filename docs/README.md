# ZenithVK As-Is Architecture

ZenithVK is an Android application with its own native Vulkan renderer. The active demo builds one scene in C++, uploads a four-vertex quad and a texture, and submits a rotating textured draw through a `SurfaceView`. The object's tag is `"cube"`; its geometry is a quad. The entity/component implementation is compiled and its managers are constructed; a complete entity now contributes a draw when one is added, but the demo builds and draws a `Renderable`.

**Historical baseline:** [Technical Audit](TECHNICAL_AUDIT.md) records Git commit `92a8d4d24c66936419e4e18dd64301e8b89ac1c7`. These chapters explain the first-party source inspected for this documentation and link back to that audit for findings and severity. The audit preserves the state at that commit; the chapters describe the current working tree and mark which findings are addressed in source. The source walkthroughs and diagrams describe paths in the code; they are not evidence of a successful build, a device run, or matching GLSL and packaged SPIR-V.

## Engine map

```mermaid
flowchart LR
    subgraph Android["Android application"]
        Bootstrap["ZenithApplication: load native library and extract assets"]
        Launcher["MainActivity: open ZenithBackendActivity"]
        Holder["ZenithBackendActivity: SurfaceHolder callbacks"]
    end
    subgraph Native["Native engine"]
        JNI["JNI: ANativeWindow and Engine"]
        Core["Engine and Application"]
        Renderer["Renderer: context, frame loop and recreation"]
        Scene["Scene: frame, Renderables and entities"]
        Components["Typed component managers"]
        Vulkan["Vulkan wrappers: device, resources, commands and WSI"]
    end
    GPU["Graphics queue and GPU"]
    WSI["Presentation"]
    Bootstrap --> Launcher
    Launcher --> Holder
    Holder --> JNI
    JNI --> Core
    Core --> Renderer
    Renderer --> Scene
    Renderer --> Vulkan
    Scene -->|"records and submits draws from both paths"| Vulkan
    Scene -->|"owns managers and visits complete entities"| Components
    Vulkan -->|"submit graphics work"| GPU
    Vulkan -->|"queue a presentation request"| WSI
    GPU -->|"signal the acquired image's render-finished semaphore"| WSI
```

The arrows describe responsibilities and calls, not ownership or wall-clock timing. The [ownership graph](architecture/engine-lifecycle-and-ownership.md#ownership-and-dependencies) and [frame timeline](architecture/frame-lifecycle-and-synchronization.md#two-slots-and-independent-image-indices) make those distinctions.

## Chapters

| Chapter | Question it answers |
| --- | --- |
| [Android, JNI, and the Render Thread](architecture/android-lifecycle.md) | How does an Android surface reach native code, and which thread initializes, renders, and shuts down? |
| [Engine Lifetime and Resource Ownership](architecture/engine-lifecycle-and-ownership.md) | What is created first, who owns or borrows it, and in what order is it released? |
| [Swapchain, Render Targets, and Graphics Pipeline](architecture/render-targets-and-pipeline.md) | Which image is drawn into, how are depth and MSAA attached, and what does the graphics pipeline do to a vertex? |
| [Frame Lifecycle and CPU/GPU Synchronization](architecture/frame-lifecycle-and-synchronization.md) | What happens between acquire and present, and which completion guarantee belongs to each resource? |
| [Command Buffer Recording, Caching, and Reuse](architecture/command-buffers.md) | What is in a primary or secondary command buffer, and when can a recording be kept? |
| [Descriptor Allocation and Shader Bindings](architecture/descriptors-and-shaders.md) | How does a camera, model matrix, or texture become visible to the GLSL program? |
| [Vulkan Memory, Staging, and Uploads](architecture/memory-and-uploads.md) | How does CPU data get into buffers or images, and when is the allocation or staging buffer safe to use or release? |
| [Scene, Renderables, and Entities](architecture/scene-and-components.md) | How is the demo composed and drawn, and how does the typed entity path participate? |
| [Transformations, Camera, and Projection](architecture/transforms-and-camera.md) | How do local coordinates become framebuffer coordinates, and how are the matrices produced? |
| [Native Telemetry Contract](TELEMETRY.md) | Which runtime, rendering, scene and Vulkan values are published, where each comes from, and when a value is valid? |

### Reading routes

1. **Returning to the project:** start with [Android](architecture/android-lifecycle.md), then [engine lifetime](architecture/engine-lifecycle-and-ownership.md), then follow [one frame](architecture/frame-lifecycle-and-synchronization.md#one-frame-through-the-source). This traces the Activity to the first graphics submission and presentation request, assuming initialization succeeds.
2. **Follow a vertex and a texture:** start with [the demo object](architecture/scene-and-components.md#the-active-renderable-path), follow [uploads](architecture/memory-and-uploads.md), and read [the shader interface](architecture/descriptors-and-shaders.md#the-shader-interface) and [sampler configuration](architecture/descriptors-and-shaders.md#texture-sampling). Continue through [coordinate spaces](architecture/transforms-and-camera.md#coordinate-spaces), [rasterization and resolve](architecture/render-targets-and-pipeline.md#graphics-pipeline-and-draw), and [submission and presentation](architecture/frame-lifecycle-and-synchronization.md#one-frame-through-the-source).
3. **Investigate a symptom or plan a change:**

   | Question or symptom | Start here |
   | --- | --- |
   | Opening or closing the viewport blocks, or reopening it breaks | [Surface callbacks](architecture/android-lifecycle.md#surface-callbacks) and [teardown](architecture/engine-lifecycle-and-ownership.md#teardown) |
   | Enable Vulkan validation or trace a failing `VkResult` | [Debug validation](architecture/engine-lifecycle-and-ownership.md#build-time-diagnostics) and [frame result handling](architecture/frame-lifecycle-and-synchronization.md#frame-result-handling-and-swapchain-recreation) |
   | Trace reuse of a presentation wait semaphore | [Slot and image indexing](architecture/frame-lifecycle-and-synchronization.md#two-slots-and-independent-image-indices) and [manual validation](architecture/frame-lifecycle-and-synchronization.md#manual-presentation-semaphore-validation) |
   | The first frame has undefined transforms or a frame stalls | [Synchronization and frame order](architecture/frame-lifecycle-and-synchronization.md#one-frame-through-the-source) and [descriptor pool capacity](architecture/descriptors-and-shaders.md#pool-capacity-and-allocation) |
   | A replacement, second renderable, or entity uses the wrong resources | [Command cache dependencies](architecture/command-buffers.md#what-gets-cached-and-when-it-is-invalidated) and [descriptor writes](architecture/descriptors-and-shaders.md#writing-descriptors-and-replacing-components) |
   | An entity is skipped or draws with the wrong components | [The entity path](architecture/scene-and-components.md#the-entity-path) |
   | The viewport, orientation, depth, texture, or projection looks wrong | [Swapchain selection](architecture/render-targets-and-pipeline.md#swapchain-selection-and-orientation), [texture upload](architecture/memory-and-uploads.md#texture-upload), and [camera projection](architecture/transforms-and-camera.md#camera-projection-extent-and-pre-rotation) |
   | Frame rate is lower than expected, or two revisions must be compared | [Benchmark builds and measurement](BENCHMARKING.md) and [debug validation and profiling options](architecture/engine-lifecycle-and-ownership.md#build-time-diagnostics) |
   | A C++ change is being prepared | Read the [C++ coding standards](CODING_STANDARDS.md), the relevant chapter, and its linked [audit findings](TECHNICAL_AUDIT.md). |

## Symbol lookup

| Symbol | Source | Walkthrough |
| --- | --- | --- |
| `onSurfaceCreated`, `onSurfaceChanged`, `onSurfaceDestroyed` | [ZenithBackendActivity.kt](../app/src/main/java/com/mcdev/zenithengine/ui/activities/ZenithBackendActivity.kt#L49-L65), [native-lib.cpp](../app/src/main/cpp/native-lib.cpp#L31-L94) | [Surface callbacks](architecture/android-lifecycle.md#surface-callbacks) |
| `RendererConfig`, `Scene::GetFramesInFlight`, `Renderer::createSwapchainResources` | [renderer_config.h](../app/src/main/cpp/src/zenith/graphics/renderer_config.h#L25-L123), [scene.h](../app/src/main/cpp/src/zenith/core/components/scene.h#L77-L84), [renderer.cpp, negotiated settings](../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L136-L150) | [Renderer configuration](architecture/engine-lifecycle-and-ownership.md#renderer-configuration) |
| `Engine::run`, `Application::onInitRenderer`, `Renderer::Renderer`, `Renderer::~Renderer` | [engine.cpp](../app/src/main/cpp/src/zenith/core/engine.cpp#L7-L19), [application.cpp](../app/src/main/cpp/src/zenith/core/application.cpp#L10-L22), [renderer.cpp](../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L60-L64), [renderer.cpp, destructor](../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L405-L409) | [Initialization](architecture/engine-lifecycle-and-ownership.md#initialization) and [teardown](architecture/engine-lifecycle-and-ownership.md#teardown) |
| `Swapchain::createSwapchain`, `Pipeline::createGraphicsPipeline` | [swapchain.cpp](../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L182-L223), [pipeline.cpp](../app/src/main/cpp/src/zenith/graphics/pipelines/pipeline.cpp#L39-L207) | [Swapchain selection](architecture/render-targets-and-pipeline.md#swapchain-selection-and-orientation) and [pipeline state](architecture/render-targets-and-pipeline.md#graphics-pipeline-and-draw) |
| `Renderer::runFrames`, `Scene::drawScene`, `Scene::prepareDraws` | [renderer.cpp, frame loop](../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L245-L364), [scene.cpp, frame flow](../app/src/main/cpp/src/zenith/core/components/scene.cpp#L484-L612), [scene.cpp, draw list](../app/src/main/cpp/src/zenith/core/components/scene.cpp#L934-L1139) | [CPU/GPU frame order](architecture/frame-lifecycle-and-synchronization.md#one-frame-through-the-source) |
| `CommandBuffer::begin/end`, `CommandEncoder::beginDraws/appendDraw/endDraws` | [commandbuffer.cpp](../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L143-L210), [command_encoder.cpp](../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L52-L129) | [Primary](architecture/command-buffers.md#primary-recording) and [secondary](architecture/command-buffers.md#secondary-recording) recordings |
| `DescriptorSet::bindCameraSets`, `bindTransformArenaSets`, `releaseUniformSets`, `releaseTextureSet` | [descriptorset.cpp](../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L157-L236) | [Pool capacity](architecture/descriptors-and-shaders.md#pool-capacity-and-allocation) and [descriptor writes](architecture/descriptors-and-shaders.md#writing-descriptors-and-replacing-components) |
| `BufferArena::allocate`, `BufferArena::free`, `MeshManager::MeshManager`, `TextureLoader::load` | [buffer_arena.cpp](../app/src/main/cpp/src/zenith/graphics/buffers/buffer_arena.cpp#L42-L95), [mesh_manager.cpp](../app/src/main/cpp/src/zenith/core/components/mesh_manager.cpp#L15-L64), [texture.cpp](../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L39-L82) | [Allocation](architecture/memory-and-uploads.md#allocation-and-binding), [vertex upload](architecture/memory-and-uploads.md#vertex-upload), and [texture upload](architecture/memory-and-uploads.md#texture-upload) |
| `Uploader::stageTexture`, `Uploader::flush`, `Uploader::retire` | [uploader.cpp, staging](../app/src/main/cpp/src/zenith/graphics/uploads/uploader.cpp#L90-L121), [uploader.cpp, flush](../app/src/main/cpp/src/zenith/graphics/uploads/uploader.cpp#L170-L260), [uploader.cpp, retirement](../app/src/main/cpp/src/zenith/graphics/uploads/uploader.cpp#L262-L285) | [Batched upload flush](architecture/memory-and-uploads.md#batched-upload-flush) |
| `Scene::addObject`, `Scene::addComponent`, `Scene::removeEntity`, `RetirementQueue` | [scene.cpp, tag map](../app/src/main/cpp/src/zenith/core/components/scene.cpp#L710-L723), [scene.cpp, components](../app/src/main/cpp/src/zenith/core/components/scene.cpp#L336-L412), [scene.cpp, removal](../app/src/main/cpp/src/zenith/core/components/scene.cpp#L780-L815), [retirement_queue.h](../app/src/main/cpp/src/zenith/graphics/synchronization/retirement_queue.h#L19-L85) | [Active renderables](architecture/scene-and-components.md#the-active-renderable-path) and [entity path](architecture/scene-and-components.md#the-entity-path) |
| `Transform::getModelMatrix`, `UniformBuffer::updateCameraBuffer` | [transform.h](../app/src/main/cpp/src/zenith/core/components/transform.h#L14-L34), [shader.cpp](../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L63-L111) | [Model transform](architecture/transforms-and-camera.md#model-transform) and [camera projection](architecture/transforms-and-camera.md#camera-projection-extent-and-pre-rotation) |
| `CameraInput`, `CameraController`, `Renderer::onSticks`, `Scene::buildStressLayout` | [camera_input.h](../app/src/main/cpp/src/zenith/graphics/input/camera_input.h#L16-L53), [camera_controller.cpp](../app/src/main/cpp/src/zenith/graphics/camera/camera_controller.cpp#L14-L98), [renderer.cpp, stick forwarding](../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L229-L244), [scene.cpp, stress framing](../app/src/main/cpp/src/zenith/core/components/scene.cpp#L896-L931) | [Joysticks and camera](architecture/engine-lifecycle-and-ownership.md#touch-input) and [camera projection](architecture/transforms-and-camera.md#camera-projection-extent-and-pre-rotation) |
| `Benchmark::SetEnvironment`, `Benchmark::Mark`, `Benchmark::EndFrame` | [benchmark.h](../app/src/main/cpp/src/zenith/graphics/benchmark.h#L27-L50), [benchmark.cpp, frame accounting](../app/src/main/cpp/src/zenith/graphics/benchmark.cpp#L205-L229) | [Benchmark builds and measurement](BENCHMARKING.md) |
| `TelemetrySnapshot`, `Publisher`, `Scene::GetLastFrameMetrics`, `Renderer::GetTelemetrySnapshot` | [telemetry_types.h](../app/src/main/cpp/src/zenith/telemetry/telemetry_types.h), [telemetry.h](../app/src/main/cpp/src/zenith/telemetry/telemetry.h), [scene.h](../app/src/main/cpp/src/zenith/core/components/scene.h), [renderer.cpp, telemetry builder](../app/src/main/cpp/src/zenith/graphics/renderer.cpp) | [Native telemetry contract](TELEMETRY.md) |
| `getTelemetry`, `BuildTelemetryDto`, `EngineTelemetry`, `EngineBridge` | [native-lib.cpp](../app/src/main/cpp/native-lib.cpp), [jni_transport.cpp](../app/src/main/cpp/src/zenith/telemetry/jni_transport.cpp), [EngineTelemetry.kt](../app/src/main/java/com/mcdev/zenithengine/data/engine/EngineTelemetry.kt), [EngineBridge.kt](../app/src/main/java/com/mcdev/zenithengine/data/engine/EngineBridge.kt) | [T2 transport](TELEMETRY.md#t2-transport-contract) |

## Glossary

- **JNI**: Java Native Interface, the boundary between Activity methods and C++ exports. **PFN**: Vulkan's typed function pointer, such as `PFN_vkQueueSubmit`.
- **Frame slot `f`**: index into the two in-flight synchronization slots. **Image index `i`**: swapchain image returned by acquire. **`N`**: actual swapchain image count. **`R`**: number of active renderables or entity encoders in cost examples.
- **WSI**: Vulkan Window System Integration, the surface, swapchain, acquire, and presentation interface. The diagrams separate graphics and presentation roles even when both roles use the same queue.
- **Fence / binary semaphore**: here a fence is waited on by the host for submission or presentation retirement; a semaphore links the queue or WSI operations that produce and consume an event.
- **UBO**: uniform buffer object; here it carries camera or model matrices. A descriptor points to a range of the buffer; it is not the matrix data.
- **Staging**: CPU-writable memory used as the source of a GPU copy. **MSAA**: multisample anti-aliasing, storing multiple samples per pixel for attachment coverage. **Resolve**: producing the single-sampled color result from the multisampled attachment.
- **NDC**: normalized device coordinates, obtained by dividing clip-space XYZ by clip W before the viewport transform. **Pre-rotation**: rendering into an identity-oriented image and applying `clipTransform` so the compositor can present the current surface orientation; the projection aspect follows the display extent.

## How to read the evidence

**As Implemented** describes calls, control flow, data, and lifetimes visible in the source. **Vulkan Contract** explains the API guarantees the code needs, including requirements the current code does not always enforce. **Inferred Intent** identifies a rationale supported by structure but not confirmed by measurement or developer history. **Known Issues and Validation** links to the audit and separates static defects from device-dependent behavior. **Future Considerations** records local options separately from the As-Is diagrams; it does not define an implementation roadmap.

Sequence arrows to the GPU or presentation lane denote requests or synchronization dependencies as labeled. A host API return is not a completion event. A dashed dependency or `borrows` edge in an ownership graph does not transfer destruction responsibility. Timing examples are illustrative and convey ordering constraints, not measured durations.
