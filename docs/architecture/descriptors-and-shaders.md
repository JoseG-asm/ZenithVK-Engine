# Descriptor Allocation and Shader Bindings

[Index](../README.md) · Previous: [Command Buffers](command-buffers.md) · Next: [Vulkan Memory, Staging, and Uploads](memory-and-uploads.md)

A descriptor tells a shader which resource a binding refers to. It is not the resource's storage. ZenithVK binds a camera buffer, a combined image/sampler, and a model buffer in a stable set order. Camera and model sets are allocated per draw-capable component and per swapchain image, so each object owns the descriptor handles its recorded draw uses. This chapter follows the interface from set layout creation to the values written before each submission.

## As Implemented

### The shader interface

The table follows the checked-in GLSL, the descriptor layout creation in [`DescriptorSet`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L35-L48), and the binding order in [`CommandEncoder::appendDraw`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L85-L119).

| Set / binding | Descriptor type and stage | CPU producer | Instance selected at draw | GLSL consumer |
| --- | --- | --- | --- | --- |
| `0 / 0` | `UNIFORM_BUFFER`, vertex | `Camera::UniformBufferObject`: `view`, then `proj` | `Camera::GetDescriptorSet(i)` for this component | `ubo.view`, `ubo.proj` |
| `1 / 0` | `COMBINED_IMAGE_SAMPLER`, fragment | `TextureLoader` image view and its borrowed `Sampler2D` | `TextureLoader::GetTextureDescriptorSet()` for this object | `texSampler` |
| `2 / 0` | `UNIFORM_BUFFER`, vertex | `ObjectTransform`: one `model` matrix | `Transform::GetDescriptorSet(i)` for this component | `obj.model` |

`i` is the **swapchain image index**, not the submission slot. Each `Camera` and each `Transform` allocates its own UBO storage and its own `N` set handles through `DescriptorSet`; the handles are no longer shared between objects. The texture set is allocated per `TextureLoader`. A `Renderable` and an entity can therefore coexist with independent camera, model, and texture bindings.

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

The CPU structs use `alignas(16)`: [`Camera::UniformBufferObject`](../../app/src/main/cpp/src/zenith/core/components/camera.h#L10-L18) and [`ObjectTransform`](../../app/src/main/cpp/src/zenith/core/components/transform.h#L5-L9). A shader `mat4` occupies 64 bytes with a 16-byte stride between columns; the model block explicitly uses `std140`. The expected camera offsets are 0 for `view` and 64 for `proj`; the model block has one matrix at offset 0. Descriptor ranges use `sizeof(Camera::UniformBufferObject)` and `sizeof(ObjectTransform)`. This is the expected interface from the declarations; the compiled SPIR-V and host layout still have to agree. [Transforms and Camera](transforms-and-camera.md) derives how the matrix values are produced.

Vertex input is a second interface, separate from descriptors. [`Vertex`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.h#L38-L80) supplies a single per-vertex binding with `sizeof(Vertex)` stride, and defines attribute offsets via `offsetof`, not assumed packed offsets. The shader takes location 0 `vec3 inPosition` and location 1 `vec3 inColor` as `R32G32B32_SFLOAT`; location 2 `vec2 inTexCoord` uses `R32G32_SFLOAT`. The GLSL vertex shader forwards color and UV. The fragment shader declares both inputs but uses only the UV and the bound sampler to compute color.

### From layout to set to draw

These similarly named objects solve different problems:

1. **`VkDescriptorSetLayout`:** declares the type, binding number, descriptor count, and shader stages of a set's bindings. `DescriptorSet` creates three layouts, each with binding 0 and one descriptor. The layouts are created sequentially inside a `try` block; any failure destroys the layouts and pool already created.
2. **`VkPipelineLayout`:** specifies which set layout corresponds to each set number for the pipeline. [`Pipeline::createGraphicsPipeline`](../../app/src/main/cpp/src/zenith/graphics/pipelines/pipeline.cpp#L62-L77) places the three layouts in camera, texture, and transform order. There are no push constant ranges in the active layout.
3. **`VkDescriptorPool` and `VkDescriptorSet`:** the pool provides allocation capacity for set instances. A uniform set instance is allocated in a batch of `N`, one for each swapchain image, and filled with the corresponding buffer range. A texture set is allocated individually and filled with the sampler and image view. The pool does not allocate the buffers, image views, or samplers themselves.
4. **Bind during command recording:** [`CommandEncoder::beginDraws`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L52-L83) binds the camera set once at set 0 with no dynamic offset, and [`appendDraw`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L85-L119) binds sets 1 and 2 together with exactly one dynamic offset, because only the transform set declares a dynamic descriptor. A draw refers to those bindings; it does not inline the camera or model bytes into the recorded command.

```mermaid
sequenceDiagram
    participant R as Renderer initialization
    participant D as DescriptorSet
    participant P as Pipeline
    participant O as Renderable resources and TextureLoader
    participant E as CommandEncoder
    R->>D: create camera, texture and transform layouts and the pool
    R->>P: create pipeline layout with sets 0, 1 and 2
    R->>O: start constructing Renderable
    O->>D: allocate and write the camera's N sets
    O->>D: allocate and write the transform's N sets
    O->>D: allocate texture set and write image view and sampler
    Note over R,E: Object setup completes before recording a frame.
    E->>P: bind graphics pipeline
    E->>D: camera.GetDescriptorSet(i) for this object
    E->>O: get the loader's texture set handle
    E->>D: transform.GetDescriptorSet(i) for this object
    E->>E: record descriptor bind starting at set 0
    E->>E: record vertex buffer bind and draw
```

### Pool capacity and allocation

[`DescriptorSet::createDescriptorPool`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L87-L112) sizes each pool from the actual swapchain count `N` and a per-draw budget. `DRAW_CAPACITY` is 50. One pool reserves `2 × N × 50` uniform descriptors and 50 combined image/sampler descriptors, with `maxSets` equal to their sum and `VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT` set. The constructor rejects `N = 0` and an image count that would overflow the `u32` counters before creating the pool. [`poolWithCapacity`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L114-L123) adds another pool when no existing one has the requested capacity, so the draw path is not capped at the first 50 composed objects; every allocated set is recorded in `m_setPools` with its owning pool so [`releaseUniformSets`/`releaseTextureSet`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L209-L236) free it through the right handle.

Source: [descriptorset.cpp, type and set capacities](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L87-L123).

```cpp
constexpr u32 DRAW_CAPACITY = 50;
const u32 uniformSets = 2 * m_imageCount * DRAW_CAPACITY;
const u32 textureSets = DRAW_CAPACITY;
const std::array<VkDescriptorPoolSize, 2> poolSizes{{
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, uniformSets},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, textureSets}
}};
poolInfo.maxSets = uniformSets + textureSets;
poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
```

[`bindUniformSets`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L157-L199) allocates all `N` sets of one component in a single `vkAllocateDescriptorSets` call and writes each set's buffer range before returning the vector. Vulkan rolls back the whole batch if any set in it fails, so a successful return always carries `N` usable handles. The owning pool's uniform counter is decremented by `N` and restored by `releaseUniformSets` after `vkFreeDescriptorSets` succeeds. [`allocateDescriptorSet`](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L132-L155) performs the individual texture allocation and decrements that pool's texture counter. A failed allocation that reports `VK_ERROR_OUT_OF_POOL_MEMORY` or `VK_ERROR_FRAGMENTED_POOL` retires the pool's counters and retries once against a fresh pool before the result is treated as fatal.

For an illustrative `N = 3`, the scene uses six uniform sets, one texture set per drawn texture, and six uniform descriptors; one pool is sized for 300 uniform sets, 50 texture sets, and 350 total sets. Uniform set use is `2 × N` regardless of how many objects share the camera and transform arena; texture set use grows with the number of textures, distributed over as many pools as the draw budget requires.

### Writing descriptors and replacing components

1. [`Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L105-L200) owns the draw resources: one `UniformBuffer` camera range per image and one `TransformArena` slot per draw. It allocates the camera sets with `bindCameraSets` and the dynamic transform sets with `bindTransformArenaSets`; object components (`Transform`, `Camera`) are data-only and own no device memory. The transform set layout uses `VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC`, so one set per image serves every object.
2. `rebind` builds the new UBO and the new set batch first, then releases the old sets and swaps the owners. If allocation throws, the component keeps its previous buffer and set handles. This is the path used when a scene or swapchain generation is replaced.
3. [`TextureLoader::rebind`](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L83-L91) allocates one set from the new descriptor wrapper, releases the previous set, stores the new factory and swapchain, and rewrites the combined-image-sampler descriptor through `bindSampler`. The image and view stay owned by the loader.
4. For each `i`, the write records a `VkDescriptorBufferInfo` with offset 0 and a range of the backing struct's size, or a `VkDescriptorImageInfo` with `SHADER_READ_ONLY_OPTIMAL`, the image view, and the sampler. The write creates references; it does not initialize the contents or extend the resources' lifetime.
5. `Scene` waits for pending graphics use of image `i`, then [`Scene::prepareDraws`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L934-L1139) publishes the shared camera UBO once and writes each visible object's model matrix into that image's transform arena slot — skipping the write when the eye, aspect and `clipTransform` are unchanged or when the model matrix is byte-identical — then appends the draw with a dynamic transform offset. No descriptor rewrite or command re-recording is required merely to change the matrix bytes. See [frame ordering](frame-lifecycle-and-synchronization.md#one-frame-through-the-source).

Source: [descriptorset.cpp, camera buffer range and set write](../../app/src/main/cpp/src/zenith/graphics/descriptors/descriptorset.cpp#L147-L158).

```cpp
for (u32 i = 0; i < m_imageCount; ++i) {
    VkDescriptorBufferInfo buffer{};
    buffer.buffer = (camera ? buffers->GetUboCameraBuffer(i) : buffers->GetUboTransformBuffer(i))->GetBuffer();
    buffer.range = camera ? sizeof(Camera::UniformBufferObject) : sizeof(ObjectTransform);
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = sets[i];
    write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    write.descriptorCount = 1;
    write.pBufferInfo = &buffer;
    m_updateDescriptorSets(m_vulkanDevice->GetDevice(), 1, &write, 0, nullptr);
}
```

Because the sets belong to the component, a second `Renderable` no longer overwrites the first object's camera or model bindings. The trade-off is pool consumption proportional to objects and images: `releaseUniformSets` in each component destructor and the `FreeDescriptorSets` bit are what make replacement within a generation possible. Sets are written while no command recording using them is pending; the renderer does not request `VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT` behavior.

```mermaid
flowchart LR
    Pipeline["Pipeline layout"]
    Encoder["CommandEncoder for one object"]
    Pool["DescriptorSet wrapper and pool"]
    Cam["Camera sets 0 for image i"]
    Tex["Texture set 1 for this loader"]
    Model["Transform sets 2 for image i"]
    CamBuf["This camera's UBO buffer for i"]
    ModelBuf["This transform's UBO buffer for i"]
    TextureObjects["Texture image view and sampler"]
    Vert["triangle.vert"]
    Frag["triangle.frag"]
    Pipeline -->|"declares the set layout order"| Encoder
    Pool -->|"allocates N sets"| Cam
    Pool -->|"allocates one set"| Tex
    Pool -->|"allocates N sets"| Model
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

[`Sampler2D::createTextureSampler`](../../app/src/main/cpp/src/zenith/graphics/textures/sampler2d.cpp#L20-L48) configures normalized coordinates, `REPEAT` addressing, and `NEAREST` minification and magnification filters. Anisotropy is negotiated from `RendererConfig::requested.anisotropicFiltering` and `requested.maxAnisotropy` (zero means the device maximum) against the device's `samplerAnisotropy` feature and `maxSamplerAnisotropy` limit; the result is logged as requested versus negotiated, and the logical device must enable `samplerAnisotropy`. The mipmap mode is `LINEAR`, but both LOD bounds are `0` and the texture has only mip level 0, so there is no second mip level to blend with. For example, the [demo vertices](scene-and-components.md#the-active-renderable-path) span UV 0 to 1 on each axis; `REPEAT` wraps a coordinate such as `1.25` to the same sampling period as `0.25`.

Source: [triangle.frag, sampling and output](../../app/src/main/assets/shaders/triangle.frag#L8-L12).

```glsl
layout(set = 1, binding = 0) uniform sampler2D texSampler;

void main() {
    outColor = texture(texSampler, fragTexCoord);
}
```

On the valid path, set 1 connects that `sampler2D` to the uploaded `R8G8B8A8_SRGB` view and sampler. Sampling an sRGB view decodes its RGB values to linear values for the shader. The shader's output is stored via the color attachment; with the preferred sRGB swapchain format, RGB is encoded for that format. The fallback surface format need not be sRGB. This is a format property, separate from sampler filtering or whether Android displays a particular submitted frame. See the [Vulkan image operations specification](https://docs.vulkan.org/spec/latest/chapters/textures.html) and [graphics pipeline and draw](render-targets-and-pipeline.md#graphics-pipeline-and-draw).

### Shader modules and packaged assets

[`compile.bat`](../../app/src/main/assets/shaders/compile.bat) is the manual Windows shader compilation path. The build packages the existing `.spv` files; it does not regenerate them from GLSL. `ZenithApplication` copies the packaged files to `filesDir`, and [`Renderer::createSwapchainResources`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L100-L130) passes the two absolute paths under `/data/data/com.mcdev.zenithengine/files/` to `Pipeline`.

[`AssetsManager::readSpirv`](../../app/src/main/cpp/src/zenith/graphics/assets_manager.cpp#L5-L24) reads the file in binary, rejects a size smaller than the five-word header, larger than the host address space, or not a multiple of `sizeof(u32)`, verifies the complete read, and checks the magic number, a nonzero version word, and a zero generator word. [`Shader::Shader`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L13-L24) then creates the module with `codeSize` equal to the word count times four. `Pipeline` uses each module with entry point `"main"` and retains the shader wrappers until teardown.

```mermaid
flowchart LR
    GLSL["triangle.vert and triangle.frag"]
    Script["Developer runs compile.bat"]
    SPV["Packaged triangle.vert.spv and triangle.frag.spv"]
    Extract["ZenithApplication copies bytes to filesDir"]
    Read["AssetsManager validates and reads SPIR-V words"]
    Module["Shader creates VkShaderModule"]
    Pipeline["Pipeline uses vertex and fragment main"]
    GLSL --> Script --> SPV --> Extract --> Read --> Module --> Pipeline
```

This sequence preserves the current manual workflow. Source-level agreement between C++ and GLSL does not verify the bytecode currently packaged or the input file's validity.

## Vulkan Contract

- **Before allocation and write:** the pool must have set and per-type capacity; layout and pool handles must be valid. Check allocation results before using returned set handles. Keep the buffer range, image view, expected layout, and sampler valid for the duration of relevant GPU use.
- **Before bind and draw:** the set layouts at the specified indices must be compatible with the pipeline layout and the shader's bindings and stages. Supplying a shader module does not automatically create compatible descriptors.
- **During update:** updating bytes of a buffer and updating a descriptor itself are different operations. The former needs host/device ordering; the latter is subject to the descriptor binding flags and the state of any command buffer using the set. Current layouts do not request update-after-bind behavior, so a set is written while no recording that uses it is pending.
- **At teardown:** destroy or reset the pool only when its sets will not be used; pool destruction invalidates its allocated sets. A pool's ownership of set instances does not make it the owner of any resource referenced by those instances. Freeing individual sets requires the pool to be created with `VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT`, which this pool sets.

See [vkAllocateDescriptorSets](https://docs.vulkan.org/refpages/latest/refpages/source/vkAllocateDescriptorSets.html), [vkFreeDescriptorSets](https://docs.vulkan.org/refpages/latest/refpages/source/vkFreeDescriptorSets.html), [vkUpdateDescriptorSets](https://docs.vulkan.org/refpages/latest/refpages/source/vkUpdateDescriptorSets.html), and [vkCmdBindDescriptorSets](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdBindDescriptorSets.html).

## Inferred Intent

Separate bindings for camera, texture, and model make the interface recognizable from the source and allow camera/model data to change without embedding new values in recorded commands. The scene owns the descriptor handles that match the shared camera buffer and the transform arena, so multiple renderables and entity draws bind the same sets with different dynamic offsets instead of allocating per-object storage. The cost is a pool sized by object budget and an explicit free path when the transform arena grows; both are part of the current scene lifecycle.

## Known Issues and Validation

[Pool arithmetic](../TECHNICAL_AUDIT.md#1-descriptor-pool-capacity-is-below-the-minimum-scene-requirement) is corrected for the current scene: each pool covers `2 × N × DRAW_CAPACITY + DRAW_CAPACITY` sets, uniform batches are checked against the remaining count, and a new pool is created when no existing pool can satisfy a request. Verify with validation enabled that the first textured frame reaches draw and that `vkAllocateDescriptorSets` and `vkFreeDescriptorSets` report no errors during scene replacement and after crossing the first pool's draw budget. In separate Debug fault-injection runs, skip the uniform batch allocation or the texture allocation and return a failure. JNI should log the startup error, no writes should use the failed handles, and the failed path should start no frame thread. In the texture case, confirm that the view, image, and memory are released.

[Descriptor aliasing](../TECHNICAL_AUDIT.md#11-ubos-are-per-object-but-camera-and-transform-sets-are-global-per-image) is addressed in source: the camera buffer and transform arena are shared per image, the transform set uses a dynamic offset, and sets are freed when a generation is replaced. Device validation with at least two independently transformed objects remains pending; the demo still draws one `Renderable` unless a stress scene is enabled. To verify packaged shader correspondence, inspect the SPIR-V included in the APK and compare its reflected entry points, locations, sets, bindings, and layouts against GLSL and C++.

## Future Considerations

The set numbering can stay intact while a shared scene camera is introduced as its own set, or while a component cache reuses a set batch per (layout, image count) pair. Reflection or bytecode validation could make interface drift easier to diagnose without replacing the developer's manual compilation workflow. Object counts beyond one pool's draw budget now add descriptors pools instead of failing; a streaming strategy that reuses sets across frames would still be needed to keep descriptor memory bounded for very large scenes.
