# Descriptor Allocation and Shader Bindings

[Index](../README.md) · Previous: [Command Buffers](command-buffers.md) · Next: [Vulkan Memory, Staging, and Uploads](memory-and-uploads.md)

A descriptor tells a shader which resource a binding refers to. It is not the resource's storage. ZenithVK binds a camera buffer, a combined image/sampler, and a model buffer in a stable set order. Understanding the distinction between descriptor identity and buffer contents is necessary to understand both the command cache and the host writes that update the demo.

## As Implemented

### The shader interface

The table follows the checked-in GLSL, the descriptor layout creation in [`DescriptorSet`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L20-L80), and the binding order in [`CommandEncoder::recordCommands`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L101-L122).

| Set / binding | Descriptor type and stage | CPU producer | Instance selected at draw | GLSL consumer |
| --- | --- | --- | --- | --- |
| `0 / 0` | `UNIFORM_BUFFER`, vertex | `Camera::UniformBufferObject`: `view`, then `proj` | `DescriptorSet::GetCameraDescriptorSet(i)` | `ubo.view`, `ubo.proj` |
| `1 / 0` | `COMBINED_IMAGE_SAMPLER`, fragment | `TextureLoader` image view and its borrowed `Sampler2D` | `TextureLoader::GetTextureDescriptorSet()` for this object | `texSampler` |
| `2 / 0` | `UNIFORM_BUFFER`, vertex | `ObjectTransform`: one `model` matrix | `DescriptorSet::GetTransformDescriptorSet(i)` | `obj.model` |

`i` is the **swapchain image index**, not the submission slot. Camera and transform sets are arrays of `N` handles in a shared `DescriptorSet` wrapper. The active object allocates and owns its own UBO buffers through `Camera` and `Transform`; **the handles in those arrays are shared by the encoders**, not allocated per object. The texture set is allocated per `TextureLoader`.

Source: [triangle.vert, uniform declarations](../../app/src/main/assets/shaders/triangle.vert#L4-L11).

```glsl
layout(set = 0, binding = 0) uniform UniformBufferObject {
    mat4 view;
    mat4 proj;
} ubo;

layout(std140, set = 2, binding = 0) uniform ObjectTransform {
    mat4 model;
} obj;
```

The CPU structs use `alignas(16)`: [`Camera::UniformBufferObject`](../../app/src/main/cpp/src/zenith/core/components/camera.h#L19-L27) and [`ObjectTransform`](../../app/src/main/cpp/src/zenith/core/components/transform.h#L13-L17). A shader `mat4` occupies 64 bytes with a 16-byte stride between columns; the model block explicitly uses `std140`. The expected camera offsets are 0 for `view` and 64 for `proj`; the model block has one matrix at offset 0. Allocation and descriptor ranges use C++ `sizeof` for the corresponding structs. This is the expected interface from the declarations; the compiled SPIR-V and host layout still have to agree. [Transforms and Camera](transforms-and-camera.md) derives how the matrix values are produced.

Vertex input is a second interface, separate from descriptors. [`Vertex`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.h#L41-L83) supplies a single per-vertex binding with `sizeof(Vertex)` stride, and defines attribute offsets via `offsetof`, not assumed packed offsets. The shader takes location 0 `vec3 inPosition` and location 1 `vec3 inColor` as `R32G32B32_SFLOAT`; location 2 `vec2 inTexCoord` uses `R32G32_SFLOAT`. The GLSL vertex shader forwards color and UV. The fragment shader declares both inputs but uses only the UV and the bound sampler to compute color.

### From layout to set to draw

These similarly named objects solve different problems:

1. **`VkDescriptorSetLayout`:** declares the type, binding number, descriptor count, and shader stages of a set's bindings. `DescriptorSet` creates three layouts, each with binding 0 and one descriptor.
2. **`VkPipelineLayout`:** specifies which set layout corresponds to each set number for the pipeline. [`Pipeline::createGraphicsPipeline`](../../app/src/main/cpp/src/zenith/graphics/pipelines/pipeline.cpp#L61-L75) places the three layouts in camera, texture, and transform order. There are no push constant ranges in the active layout.
3. **`VkDescriptorPool` and `VkDescriptorSet`:** the pool provides allocation capacity for set instances. Each set is allocated using a layout, then filled with a buffer range or sampler and image view. The pool does not allocate the buffers, image views, or samplers themselves.
4. **Bind during command recording:** the encoder binds all three sets beginning at set 0 against the pipeline layout, with no dynamic offsets. A subsequent draw refers to those bindings; it does not inline the camera or model bytes into the recorded command.

```mermaid
sequenceDiagram
    participant R as Renderer initialization
    participant D as DescriptorSet
    participant P as Pipeline
    participant O as Renderable resources and TextureLoader
    participant E as CommandEncoder
    R->>D: create camera, texture and transform layouts and the pool
    R->>P: create pipeline layout with sets 0, 1 and 2
    R->>D: allocate 2N camera and model sets in one checked batch
    R->>O: start constructing Renderable
    O->>D: allocate texture set
    O->>O: TextureLoader writes the image view and sampler
    O->>D: write transform then camera descriptors for per-image UBOs
    Note over R,E: Object setup completes before recording a frame.
    E->>P: bind graphics pipeline
    E->>D: get camera set handle for i
    E->>O: get the loader's texture set handle
    E->>D: get transform set handle for i
    E->>E: record descriptor bind starting at set 0
    E->>E: record vertex buffer bind and draw
```

### Pool capacity

[`DescriptorSet::createDescriptorPool`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L82-L106) sizes both independent Vulkan limits from the actual swapchain count `N`. The renderer reserves `2N` uniform descriptors for its camera and model arrays, plus 50 combined image/sampler descriptors. Each set in these layouts contains one descriptor, so `maxSets = 2N + 50`. For `N = 3`, the demo uses six uniform sets and one texture set from a pool sized for 56 sets.

Source: [descriptorset.cpp, type and set capacities](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L88-L98).

```cpp
// One camera and one transform set per image, plus the texture set budget.
const u32 uniformSetCount = 2 * m_imageCount;
const std::array<VkDescriptorPoolSize, 2> poolSizes{{
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, uniformSetCount},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, TEXTURE_SET_CAPACITY}
}};
VkDescriptorPoolCreateInfo poolInfo{};
poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
poolInfo.poolSizeCount = static_cast<u32>(poolSizes.size());
poolInfo.pPoolSizes = poolSizes.data();
poolInfo.maxSets = uniformSetCount + TEXTURE_SET_CAPACITY;
```

[`allocateDescriptorSets`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L125-L152) allocates both uniform arrays in one batch and publishes their handles after success. A repeat call keeps the existing arrays. Each [`allocateDescriptorSet`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L108-L123) call checks the allocation for one texture set before returning it. Layout and pool creation failures also stop initialization and destroy previously created descriptor resources.

Pool flags are left zero, and the renderer has no per-set free path. [`DescriptorSet::~DescriptorSet`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L49-L59) destroys the pool and then the layouts. `TextureLoader` owns graphics resources but does not independently recycle its set on destruction. Adding and removing runtime textures would therefore affect pool usage even if the texture's image memory is released.

### Writing descriptors

1. [`Transform::Transform`](../../app/src/main/cpp/src/zenith/core/components/transform.cpp#L8-L14) and [`Camera::Camera`](../../app/src/main/cpp/src/zenith/core/components/camera.cpp#L9-L15) allocate UBO storage for every swapchain image. Each calls its corresponding `bind...Sets` function. The allocation of a set instance and the allocation of a `VkBuffer` are independent.
2. For each `i`, [`bindCameraSets` and `bindTransformSets`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L155-L207) write a `VkDescriptorBufferInfo` for the appropriate `Buffer` with offset 0 and a range of `sizeof` the backing struct.
3. [`TextureLoader::load`](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L103-L147) allocates its texture set after creating the image view. If either operation fails, it releases the texture handles already created. The write records the layout expected when sampled; the [upload path](memory-and-uploads.md#texture-upload) performs the actual layout transition.
4. `Scene` waits for pending graphics use of image `i` and calls the update methods for its mapped UBOs before submission. No descriptor rewrite or command re-recording is required merely to change the matrix bytes. See [frame ordering](frame-lifecycle-and-synchronization.md#one-frame-through-the-source).

Source: [descriptorset.cpp, camera buffer range and set write](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L159-L170).

```cpp
for (u32 i = 0; i < m_imageCount; ++i) {
    cameraBufferInfos[i].buffer = cameraUbo->GetUboCameraBuffer(i)->GetBuffer();
    cameraBufferInfos[i].offset = 0;
    cameraBufferInfos[i].range = sizeof(Camera::UniformBufferObject);

    descriptorWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    descriptorWrite.dstSet = m_cameraDescriptorSets[i];
    descriptorWrite.dstBinding = 0;
    descriptorWrite.dstArrayElement = 0;
    descriptorWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    descriptorWrite.descriptorCount = 1;
    descriptorWrite.pBufferInfo = &cameraBufferInfos[i];
```

The call to update the set follows within the loop. A set write creates references to the given resources; it does not initialize their contents or extend their lifetime. If a second active `Renderable` is constructed, it writes its camera and transform buffers into the **same** arrays, so a recorded draw using those handles does not automatically acquire object-private matrices. [Audit finding 11](../TECHNICAL_AUDIT.md#11-ubos-are-per-object-but-camera-and-transform-sets-are-global-per-image) covers both the aliasing and restrictions on modifying bound sets.

```mermaid
flowchart LR
    Pipeline["Pipeline layout"]
    Encoder["CommandEncoder for a Renderable"]
    Pool["DescriptorSet wrapper and pool"]
    Cam["Camera set 0 for image i"]
    Tex["Texture set 1 for this loader"]
    Model["Transform set 2 for image i"]
    CamBuf["Camera's UBO buffer for i"]
    ModelBuf["Transform's UBO buffer for i"]
    TextureObjects["Texture image view and sampler"]
    Vert["triangle.vert"]
    Frag["triangle.frag"]
    Pipeline -->|"declares the set layout order"| Encoder
    Pool -->|"allocates"| Cam
    Pool -->|"allocates"| Tex
    Pool -->|"allocates"| Model
    Encoder -->|"binds set 0"| Cam
    Encoder -->|"binds set 1"| Tex
    Encoder -->|"binds set 2"| Model
    Cam -.->|"references buffer range"| CamBuf
    Model -.->|"references buffer range"| ModelBuf
    Tex -.->|"references"| TextureObjects
    CamBuf -->|"view and proj"| Vert
    ModelBuf -->|"model"| Vert
    TextureObjects -->|"texSampler"| Frag
```

### Texture sampling

[`Sampler2D::createTextureSampler`](../../app/src/main/cpp/src/zenith/graphics/textures/sampler2d.cpp#L19-L41) configures normalized coordinates, `REPEAT` addressing, and `NEAREST` minification and magnification filters. It enables anisotropy with the device's `maxSamplerAnisotropy`; the logical device must enable `samplerAnisotropy`. The mipmap mode is `LINEAR`, but both LOD bounds are `0` and the texture has only mip level 0, so there is no second mip level to blend with. For example, the [demo vertices](scene-and-components.md#the-active-renderable-path) span UV 0 to 1 on each axis; `REPEAT` wraps a coordinate such as `1.25` to the same sampling period as `0.25`.

Source: [triangle.frag, sampling and output](../../app/src/main/assets/shaders/triangle.frag#L8-L12).

```glsl
layout(set = 1, binding = 0) uniform sampler2D texSampler;

void main() {
    outColor = texture(texSampler, fragTexCoord);
}
```

On the valid path, set 1 connects that `sampler2D` to the uploaded `R8G8B8A8_SRGB` view and sampler. Sampling an sRGB view decodes its RGB values to linear values for the shader. The shader's output is stored via the color attachment; with the preferred sRGB swapchain format, RGB is encoded for that format. The fallback surface format need not be sRGB. This is a format property, separate from sampler filtering or whether Android displays a particular submitted frame. See the [Vulkan image operations specification](https://docs.vulkan.org/spec/latest/chapters/textures.html) and [graphics pipeline and draw](render-targets-and-pipeline.md#graphics-pipeline-and-draw).

### Shader modules and packaged assets

[`compile.bat`](../../app/src/main/assets/shaders/compile.bat) is the manual Windows shader compilation path. The build packages the existing `.spv` files; it does not regenerate them from GLSL. `ZenithApplication` copies the packaged files to `filesDir`, and [`Renderer::Renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L99-L103) passes the two absolute paths under `/data/data/com.mcdev.zenithengine/files/` to `Pipeline`.

[`Shader::Shader`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L13-L35) reads binary bytes through `AssetsManager`. `createShaderModule` sets `codeSize` from the byte count and supplies `pCode` by reinterpreting the storage as `const uint32_t*`, then calls `vkCreateShaderModule`. `Pipeline` uses each module with entry point `"main"` and retains the shader wrappers until teardown.

```mermaid
flowchart LR
    GLSL["triangle.vert and triangle.frag"]
    Script["Developer runs compile.bat"]
    SPV["Packaged triangle.vert.spv and triangle.frag.spv"]
    Extract["ZenithApplication copies bytes to filesDir"]
    Read["AssetsManager reads files via native paths"]
    Module["Shader creates VkShaderModule"]
    Pipeline["Pipeline uses vertex and fragment main"]
    GLSL --> Script --> SPV --> Extract --> Read --> Module --> Pipeline
```

This sequence preserves the current manual workflow. Source-level agreement between C++ and GLSL does not verify the bytecode currently packaged or the input file's validity.

## Vulkan Contract

- **Before allocation and write:** the pool must have set and per-type capacity; layout and pool handles must be valid. Check allocation results before using returned set handles. Keep the buffer range, image view, expected layout, and sampler valid for the duration of relevant GPU use.
- **Before bind and draw:** the set layouts at the specified indices must be compatible with the pipeline layout and the shader's bindings and stages. Supplying a shader module does not automatically create compatible descriptors.
- **During update:** updating bytes of a buffer and updating a descriptor itself are different operations. The former needs host/device ordering; the latter is subject to the descriptor binding flags and the state of any command buffer using the set. Current layouts do not request update-after-bind behavior.
- **At teardown:** destroy or reset the pool only when its sets will not be used; pool destruction invalidates its allocated sets. A pool's ownership of set instances does not make it the owner of any resource referenced by those instances.

See [vkAllocateDescriptorSets](https://docs.vulkan.org/refpages/latest/refpages/source/vkAllocateDescriptorSets.html), [vkUpdateDescriptorSets](https://docs.vulkan.org/refpages/latest/refpages/source/vkUpdateDescriptorSets.html), and [vkCmdBindDescriptorSets](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdBindDescriptorSets.html).

## Inferred Intent

Separate bindings for camera, texture, and model make the interface recognizable from the source and allow camera/model data to change without embedding new values in recorded commands. The benefit is clearest in the single-object demo. Reusing globally allocated arrays for both camera and model sets makes setup small, but couples multiple objects' bindings to the last component that writes the set.

## Known Issues and Validation

[Pool arithmetic](../TECHNICAL_AUDIT.md#1-descriptor-pool-capacity-is-below-the-minimum-scene-requirement) is corrected for the current scene. Verify that the first textured frame reaches draw with validation enabled. In separate Debug fault-injection runs, skip `vkAllocateDescriptorSets` and return a failure for the uniform batch and for the texture set. JNI should log the startup error, and the failed path should issue no writes using the failed handles and start no frame thread. In the texture case, confirm that the view, image, and memory are released.

[Descriptor aliasing](../TECHNICAL_AUDIT.md#11-ubos-are-per-object-but-camera-and-transform-sets-are-global-per-image) remains open for multiple objects. To verify packaged shader correspondence, inspect the SPIR-V included in the APK and compare its reflected entry points, locations, sets, bindings, and layouts against GLSL and C++.

## Future Considerations

The set numbering can stay intact while separating a scene camera binding from object-specific model bindings and budgeting pool sets by actual demand. Keeping the descriptor identity stable when only mapped values change complements [command buffer reuse](command-buffers.md#what-gets-cached). Reflection or bytecode validation could make interface drift easier to diagnose without replacing the developer's manual compilation workflow.
