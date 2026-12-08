# Vulkan Memory, Staging, and Uploads

[Index](../README.md) · Previous: [Descriptor Allocation and Shader Bindings](descriptors-and-shaders.md) · Next: [Scene, Renderables, and Experimental Entities](scene-and-components.md)

ZenithVK has three data paths worth tracing separately: CPU vertices copied to a device-local buffer, decoded texture pixels copied to a device-local image, and matrices written into persistent mappings. Each path has a different combination of allocation, visibility, synchronization, and lifetime.

## As Implemented

### Allocation and binding

In Vulkan, creating a `VkBuffer` or `VkImage` describes how a resource is used. A separate `VkDeviceMemory` allocation supplies its backing storage, and binding associates the two. The allocation must use a type compatible with the resource requirements. A memory **type** supplies property flags and belongs to a memory **heap**, which is a memory budget/capacity. The source chooses a type from the physical device properties; it does not suballocate from a larger allocator.

Walk through [`Buffer::allocateBuffer`](../../app/src/main/cpp/src/zenith/graphics/buffers/buffer.cpp#L41-L107):

1. Build `VkBufferCreateInfo` from the requested byte size and usage and create the buffer with exclusive sharing.
2. Query `VkMemoryRequirements`. Its `size` is the allocation size used here; `memoryTypeBits` filters the eligible types. Binding at offset zero satisfies the normal alignment requirement for this separate allocation.
3. Enumerate the physical device's memory types. Pick the first type whose index bit is set **and** whose flags contain all required properties. If no type matches, throw. A host-visible type does not need to be device-local to satisfy a host-visible request, and a device-local type is not necessarily inaccessible to the host; the actual combinations depend on the device.
4. Allocate memory, bind it at offset zero, and map the buffer-sized range when `hostVisible` is requested. Mapping adds `HOST_VISIBLE` to the type requirements. A failed allocation, bind, or map releases any earlier ownership and propagates the error before a caller can copy into the pointer.

Source: [buffer.cpp, binding, mapping, and rollback](../../app/src/main/cpp/src/zenith/graphics/buffers/buffer.cpp#L93-L106).

```cpp
    Util::CHECK_VK_RESULT(m_bindBufferMemory(device, m_vulkanBuffer, m_vulkanMemory, 0),
                          "vkBindBufferMemory", []() {});
    if (hostVisible) {
        void* mapped = nullptr;
        const VkResult mapResult = m_mapMemory(device, m_vulkanMemory, 0, size, 0, &mapped);
        if (mapResult != VK_SUCCESS) {
            Util::CHECK_VK_RESULT(mapResult, "vkMapMemory (buffer)", []() {});
        }
        m_vulkanMemoryMappedPtr = mapped;
    }
} catch (...) {
    releaseAllocation();
    throw;
}
```

[`Swapchain::createImage`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L234-L290) repeats the same type-selection scheme for images. It creates a 2D image with the supplied extent, format, samples and usage, sets depth/levels/array layers to one, uses exclusive sharing and `UNDEFINED` initial layout, queries memory requirements, allocates, and binds at offset zero. When the usage includes `TRANSIENT_ATTACHMENT`, the caller asks for `LAZILY_ALLOCATED` in addition to `DEVICE_LOCAL`; the type search retries without that bit when the driver exposes no such memory type, so the image is still usable and only the tile-memory optimization is lost. The name of the helper does not imply that `Swapchain` owns every image it creates; it returns image and memory handles by reference to the texture or render target owner.

```mermaid
flowchart TD
    Request["Caller supplies usage and memory properties"]
    Create["Create VkBuffer or VkImage"]
    Req["Get memory size and memoryTypeBits"]
    Filter["Find first eligible type containing all required flags"]
    Alloc["Allocate VkDeviceMemory"]
    Bind["Bind at offset zero"]
    Map{"Host mapping requested for this buffer?"}
    Ptr["Map and retain CPU pointer"]
    Use["Use device resource through its handle"]
    Rollback["Destroy the buffer and release earlier allocation on failure"]
    Request --> Create --> Req --> Filter --> Alloc --> Bind --> Map
    Map -->|"yes"| Ptr
    Map -->|"no"| Use
    Ptr --> Use
    Filter -.->|"no compatible type for the buffer"| Rollback
    Alloc -.->|"buffer allocation failure"| Rollback
    Bind -.->|"buffer bind failure"| Rollback
    Ptr -.->|"buffer map failure"| Rollback
```

### Vertex upload

[`MeshManager::loadBruteVerticesData`](../../app/src/main/cpp/src/zenith/core/components/mesh_manager.cpp#L8-L20) creates a `VertexBuffer` that borrows the manager's CPU vertex vector. [`VertexBuffer::allocateBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L47-L71) computes `vertexCount × sizeof(Vertex)`, creates the host-visible/coherent staging buffer with `TRANSFER_SRC | VERTEX_BUFFER` usage, and copies the vector into its mapped pointer. It then creates a device-local destination with `TRANSFER_DST | VERTEX_BUFFER` usage. Only the device-local buffer is bound by the draw encoder.

For the demo, the CPU vector contains four vertices. Each carries position, color, and UV; the stride is the actual `sizeof(Vertex)`, as defined by [the vertex interface](descriptors-and-shaders.md#the-shader-interface). The copy region starts at offset zero in both buffers and covers the same byte count.

Source: [shader.cpp, vertex transfer and consumer dependency](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L73-L99).

```cpp
m_cmdCopyBuffer(copyOperation, m_vertexStagingBuffer->GetBuffer(), m_vertexDeviceBuffer->GetBuffer(), 1, &copyRegion);

VkBufferMemoryBarrier vertexBarrier{};
vertexBarrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
vertexBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
vertexBarrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
vertexBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
vertexBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
vertexBarrier.buffer = m_vertexDeviceBuffer->GetBuffer();
vertexBarrier.offset = 0;
vertexBarrier.size = copyRegion.size;
m_cmdPipelineBarrier(copyOperation, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                     0, 0, nullptr, 1, &vertexBarrier, 0, nullptr);
```

The barrier makes transfer writes visible to later vertex fetch on the graphics queue. `endSingleTimeCommands` ends the temporary primary, resets the one-shot fence, submits, waits, and frees the temporary commands. Vertex staging is still retained until `VertexBuffer` destruction. The barrier addresses the device dependency in [audit finding 5](../TECHNICAL_AUDIT.md#5-vertex-upload-has-no-explicit-dependency-for-vertex-fetch); it adds no submission or host wait.

```mermaid
sequenceDiagram
    participant Mesh as MeshManager and VertexBuffer on CPU
    participant Staging as Mapped staging buffer
    participant Pool as CommandBuffer one-shot helper
    participant GPU as Graphics queue and device-local vertex buffer
    Mesh->>Staging: memcpy vertex bytes
    Mesh->>Pool: beginSingleTimeCommands
    Mesh->>Pool: record vkCmdCopyBuffer from staging to device buffer
    Mesh->>Pool: record transfer write to vertex attribute read barrier
    Mesh->>Pool: endSingleTimeCommands
    Pool->>GPU: submit copy with one-shot fence
    Pool->>Pool: wait for fence
    GPU-->>Pool: fence signals after copy work
    Pool->>Pool: free temporary command buffer
    Note over Mesh,Staging: Staging stays owned by VertexBuffer.
```

### Texture upload

[`TextureLoader::load`](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L41-L87) decodes `statue.jpg` with `stbi_load(..., STBI_rgb_alpha)`, rejects a failed decode or non-positive dimensions, and stages `width × height × 4` bytes in mapped coherent memory. It frees the decoded CPU pixels after copying them. The destination is a device-local optimal-tiling `VK_FORMAT_R8G8B8A8_SRGB` image with one sample and one mip level.

Source: [texture.cpp, image creation and upload](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L66-L82).

```cpp
m_vulkanSwapChain->createImage(
        texWidth,
        texHeight,
        VK_FORMAT_R8G8B8A8_SRGB,
        VK_SAMPLE_COUNT_1_BIT,
        VK_IMAGE_TILING_OPTIMAL,
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        m_textureImage,
        m_textureImageMemory
);

m_vulkanSwapChain->uploadTexture(m_textureStagingBuffer->GetBuffer(), m_textureImage, texWidth, texHeight);
m_textureStagingBuffer.reset();
m_textureImageView = m_vulkanSwapChain->createImageView(m_textureImage, VK_FORMAT_R8G8B8A8_SRGB,
                                                        VK_IMAGE_ASPECT_COLOR_BIT);
rebind(m_vulkanSwapChain, m_textureSetFactory);
```

[`Swapchain::uploadTexture`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L318-L344) records both barriers and the copy into a **single** one-shot command and waits once:

| Operation | How it is recorded | Why it exists |
| --- | --- | --- |
| `UNDEFINED` → `TRANSFER_DST_OPTIMAL` | `VkImageMemoryBarrier`, `TOP_OF_PIPE` → `TRANSFER`, no source access → `TRANSFER_WRITE`. | The image has no contents to preserve; the copy needs the destination layout. |
| Buffer-to-image copy | `vkCmdCopyBufferToImage` with offset zero, row length and image height zero for tightly packed data, the color subresource, and extent covering the decoded image. | Transfers the staged pixels into the image in its device layout. |
| `TRANSFER_DST_OPTIMAL` → `SHADER_READ_ONLY_OPTIMAL` | `VkImageMemoryBarrier`, `TRANSFER` → `FRAGMENT_SHADER`, `TRANSFER_WRITE` → `SHADER_READ`. | Makes the transfer writes available to fragment sampling and sets the layout described by the texture descriptor. |

The barriers and copy region are inside `uploadTexture`. A successful sequence includes one host wait. The staging buffer is reset afterward. The loader then creates a view and writes the texture set, as shown in [Descriptors](descriptors-and-shaders.md#writing-descriptors-and-replacing-components). If view creation or set allocation fails, the constructor path releases the texture handles already acquired. Counting the vertex upload, the demo calls the synchronous one-shot path twice before the render thread starts; depth and MSAA images rely on the render pass's initial-layout transition instead of a separate upload.

```mermaid
sequenceDiagram
    participant CPU as TextureLoader on CPU
    participant Cmd as Swapchain::uploadTexture one-shot command
    participant GPU as Graphics queue and texture image
    CPU->>CPU: decode RGBA pixels and copy into mapped staging
    CPU->>CPU: free decoded pixels
    CPU->>Cmd: beginSingleTimeCommands
    Cmd->>GPU: record barrier to TRANSFER_DST_OPTIMAL, copy, barrier to SHADER_READ_ONLY_OPTIMAL
    CPU->>Cmd: endSingleTimeCommands
    Cmd->>GPU: submit the three operations with one fence
    GPU-->>Cmd: fence completion observed by host wait
    CPU->>CPU: release the staging buffer
    alt View creation and set allocation succeed
        CPU->>CPU: create view and write texture descriptor
    else View creation or set allocation fails
        CPU->>CPU: release the texture handles already created and throw
    end
```

### Persistent uniform mappings

Camera and transform uniform buffers use a different path. [`UniformBuffer` allocation methods](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L109-L180) create one mapped `HOST_VISIBLE | HOST_COHERENT` buffer per image `i` for each uniform block. [`CommandEncoder::prepareDraw`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L52-L57) writes the camera and model ranges after the scene has waited for the image's last tracked graphics reader and before the consuming submit. Both writers cache their last inputs per image: the camera only recomputes `view`/`proj` when the eye position, the display aspect, or `clipTransform` changed, and the model copy is skipped when the matrix is byte-identical, so a static object costs no write at all and the camera costs no trigonometry per draw. The descriptor identity and mapping persist across frames. See [Frame Lifecycle](frame-lifecycle-and-synchronization.md#one-frame-through-the-source).

```mermaid
flowchart LR
    CPU["Scene update and matrix calculation"]
    Owner["Camera or Transform owns UniformBuffer"]
    Buffers["UniformBuffer owns Buffer instances by image i"]
    Memory["Buffer owns VkBuffer and VkDeviceMemory"]
    Mapping["Retained CPU mapping of coherent memory"]
    Set["Descriptor set references range of VkBuffer"]
    Shader["Vertex shader reads the bound range"]
    Owner --> Buffers --> Memory
    Memory -->|"vkMapMemory at allocation"| Mapping
    CPU -->|"memcpy matrices after prior use and before submit"| Mapping
    Set -.->|"references, does not own"| Memory
    Set --> Shader
```

An illustrative configuration of three swapchain images gives three camera buffers and three transform buffers for one active renderable, each with its own allocation and mapping. Another object constructs another pair of arrays and another batch of descriptor sets, so its matrices do not overwrite the first object's bindings. Memory use grows with `R × N` uniform buffers; the descriptor pool budget and free path are described in [Descriptors](descriptors-and-shaders.md#pool-capacity-and-allocation).

### Release points

[`Buffer::~Buffer`](../../app/src/main/cpp/src/zenith/graphics/buffers/buffer.cpp#L27-L39) unmaps a live mapping, destroys the buffer, and frees the memory. Allocation failure uses the same cleanup on successfully created handles.

| Storage | Source-level release point |
| --- | --- |
| Texture staging | Reset by `TextureLoader::load` after the single `uploadTexture` submission completes. |
| Texture view, image, and backing memory | [`TextureLoader::~TextureLoader`](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L34-L43) destroys the view, destroys the image, and then frees its memory. A failed view creation or set allocation uses the same cleanup. |
| Vertex staging and device buffer | [`VertexBuffer::~VertexBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L41-L44) resets the device buffer and then the staging buffer. |
| Mapped UBOs | [`UniformBuffer::~UniformBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L107) releases through the owned buffer vectors. Teardown does not consult swapchain metadata. |

These points describe where destruction is called. The associated execution must have completed, and recordings that reference the released resources must not be submitted again. See [teardown](engine-lifecycle-and-ownership.md#teardown) and [command cache dependencies](command-buffers.md#what-gets-cached-and-when-it-is-invalidated).

## Vulkan Contract

| Mechanism | Preconditions and guarantees |
| --- | --- |
| Memory allocation and bind | The type must satisfy `memoryTypeBits` and the requested properties, the allocation must cover the requirements, and the bind must succeed with a suitable offset. Do not use a resource with an invalid or absent binding. |
| Mapping | The allocation must be host-visible, the mapped range valid, and `vkMapMemory` successful before using its pointer. The pointer cannot outlive the memory. |
| Host coherence | Host visibility allows mapping; coherence removes the need for explicit flush/invalidate operations for the applicable coherent accesses. It is not synchronization between a host writer and GPU reader. Writes needed by a submit must be complete before it, and bytes cannot be overwritten while prior uses are pending. |
| Transfer and layout | The source and destination must have compatible usage flags and layout for the copy. A later consumer needs ordering and visibility for the transfer writes, such as the texture barrier's `TRANSFER_WRITE` → `SHADER_READ` dependency. A host fence wait proves completion for appropriate host lifetime decisions, not every subsequent device-side access dependency. |
| Cleanup | Images, buffers, memory, views, and referenced descriptor resources must remain valid for submitted work. Cleanup also needs to handle errors after creating a handle but before completing all subsequent steps. |

API references: [VkMemoryRequirements](https://docs.vulkan.org/refpages/latest/refpages/source/VkMemoryRequirements.html), [vkMapMemory](https://docs.vulkan.org/refpages/latest/refpages/source/vkMapMemory.html), and [Vulkan Guide synchronization examples](https://docs.vulkan.org/guide/latest/synchronization_examples.html).

## Inferred Intent

Staging lets static draw data use memory suitable for GPU access while the uploads start from memory writable by the CPU. The coherent persistent mappings avoid a map/unmap and transfer submission for small recurring matrix updates. The direct allocation model is simple to inspect and fits the demo; duplicating buffers per image and object increases allocation count and retained memory as content grows. The texture upload groups its two barriers and copy into one synchronous submit, so setup has one wait per staging transfer.

## Known Issues and Validation

- The [vertex visibility](../TECHNICAL_AUDIT.md#5-vertex-upload-has-no-explicit-dependency-for-vertex-fetch) and [mapped uniform ordering](../TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them) corrections require Vulkan and native debugger validation. In a fault-injection run, a failed `vkBindBufferMemory` or `vkMapMemory` should unwind startup without reaching a CPU copy for that buffer.
- The [memory and assets audit](../TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets) still applies to one-shot result handling and to asset paths that assume the package name. `Swapchain::createImage` and `createAttachment` now release the image, memory, and view they created before rethrowing. `TextureLoader::load` is private and runs during construction; live texture replacement and descriptor recycling still need a device-level lifetime test.
- [Mobile GPU performance hypotheses](../TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) cover startup waits, staging retention, and per-object allocation cost. Profile CPU decode and I/O separately from GPU transfer and host fence waits. Use Vulkan validation to check resource usage and synchronization; successful copies on one device are not proof of all memory dependencies.

## Future Considerations

Combining compatible barriers and copies into fewer submissions or suballocating repeated small buffers may be valuable at larger content counts. Their benefit should be measured separately from correcting the remaining one-shot error and cleanup paths.
