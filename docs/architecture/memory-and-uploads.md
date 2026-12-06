# Vulkan Memory, Staging, and Uploads

[Index](../README.md) · Previous: [Descriptor Allocation and Shader Bindings](descriptors-and-shaders.md) · Next: [Scene, Renderables, and Experimental Entities](scene-and-components.md)

ZenithVK has three data paths worth tracing separately: CPU vertices copied to a device-local buffer, decoded texture pixels copied to a device-local image, and matrices written into persistent mappings. Each path has a different combination of allocation, visibility, synchronization, and lifetime.

## As Implemented

### Allocation and binding

In Vulkan, creating a `VkBuffer` or `VkImage` describes how a resource is used. A separate `VkDeviceMemory` allocation supplies its backing storage, and binding associates the two. The allocation must use a type compatible with the resource requirements. A memory **type** supplies property flags and belongs to a memory **heap**, which is a memory budget/capacity. The source chooses a type from the physical device properties; it does not suballocate from a larger allocator.

Walk through [`Buffer::allocateBuffer`](../../app/src/main/cpp/src/zenith/graphics/buffers/buffer.cpp#L25-L64):

1. Build `VkBufferCreateInfo` from the requested byte size and usage and create the buffer with exclusive sharing.
2. Query `VkMemoryRequirements`. Its `size` is the allocation size used here; `memoryTypeBits` filters the eligible types. Binding at offset zero satisfies the normal alignment requirement for this separate allocation.
3. Enumerate the physical device's memory types. Pick the first type whose index bit is set **and** whose flags contain all required properties. If no type matches, throw. A host-visible type does not need to be device-local to satisfy a host-visible request, and a device-local type is not necessarily inaccessible to the host; the actual combinations depend on the device.
4. Allocate the requested memory, bind it to the buffer at offset zero, and, if `host_visible` is requested, map the initial buffer-sized range into `m_vulkanMemoryMappedPtr`. The `bool` controls the call to `vkMapMemory`; the property flags supplied by the caller control eligibility for mapping. The code checks creation and allocation, but it does not check binding or mapping results.

Source: [buffer.cpp, allocation and optional mapping](../../app/src/main/cpp/src/zenith/graphics/buffers/buffer.cpp#L47-L62).

```cpp
VkMemoryRequirements memRequirements;
m_getBufferMemoryRequirements(m_vulkanDevice->GetDevice(), m_vulkanBuffer, &memRequirements);

VkMemoryAllocateInfo allocInfo{};
allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
allocInfo.allocationSize = memRequirements.size;
allocInfo.memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, property);

Util::CHECK_VK_RESULT(m_allocateMemory(m_vulkanDevice->GetDevice(), &allocInfo, nullptr, &m_vulkanMemory), "allocate memory", [] () {});

m_bindBufferMemory(m_vulkanDevice->GetDevice(), m_vulkanBuffer, m_vulkanMemory, 0);


if (host_visible) {
    m_mapMemory(m_vulkanDevice->GetDevice(), m_vulkanMemory, 0, bufferInfo.size, 0, &m_vulkanMemoryMappedPtr);
}
```

[`Swapchain::createImage`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L247-L299) repeats the same type-selection scheme for images. It creates a 2D image with the supplied extent, format, samples and usage, sets depth/levels/array layers to one, uses exclusive sharing and `UNDEFINED` initial layout, queries memory requirements, allocates, and binds at offset zero. The name of the helper does not imply that `Swapchain` owns every image it creates; it returns image and memory handles by reference to the texture or render target owner.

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
    Request --> Create --> Req --> Filter --> Alloc --> Bind --> Map
    Map -->|"yes"| Ptr
    Map -->|"no"| Use
    Ptr --> Use
```

### Vertex upload

[`MeshManager::loadBruteVerticesData`](../../app/src/main/cpp/src/zenith/core/components/mesh_manager.cpp#L8-L20) creates a `VertexBuffer` that borrows the manager's CPU vertex vector. [`VertexBuffer::allocateBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L38-L72) computes `vertexCount × sizeof(Vertex)`, creates the host-visible/coherent staging buffer with `TRANSFER_SRC | VERTEX_BUFFER` usage, and copies the vector into its mapped pointer. It then creates a device-local destination with `TRANSFER_DST | VERTEX_BUFFER` usage. Only the device-local buffer is bound by the draw encoder.

For the demo, the CPU vector contains four vertices. Each carries position, color, and UV; the stride is the actual `sizeof(Vertex)`, as defined by [the vertex interface](descriptors-and-shaders.md#the-shader-interface). The copy region starts at offset zero in both buffers and covers the same byte count.

Source: [shader.cpp, `VertexBuffer::copyStagingToDeviceBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L74-L86).

```cpp
void ZenithVK::Graphics::VertexBuffer::copyStagingToDeviceBuffer(
        ZenithVK::Graphics::CommandBuffer *oneShotCmdBufferToCopy) {
    auto copyOperation = oneShotCmdBufferToCopy->beginSingleTimeCommands();

    size_t copySize = sizeof(Vertex) * m_verticesReference.size();
    VkBufferCopy copyRegion{};
    copyRegion.srcOffset = 0;
    copyRegion.dstOffset = 0;
    copyRegion.size = copySize;

    m_cmdCopyBuffer(copyOperation, m_vertexStagingBuffer->GetBuffer(), m_vertexDeviceBuffer->GetBuffer(), 1, &copyRegion);
    oneShotCmdBufferToCopy->endSingleTimeCommands(copyOperation);
}
```

`endSingleTimeCommands` ends the temporary primary, resets the one-shot fence, submits on the graphics queue, waits, then frees the temporary command buffer. It does **not** release the staging buffer: `VertexBuffer` retains it until its destructor. The function does not record an explicit transfer-write → vertex-attribute-read dependency for the subsequent draw. The distinction between CPU completion of the copy and memory visibility to a later GPU consumer is documented in [audit finding 5](../TECHNICAL_AUDIT.md#5-vertex-upload-has-no-explicit-dependency-for-vertex-fetch).

```mermaid
sequenceDiagram
    participant Mesh as MeshManager and VertexBuffer on CPU
    participant Staging as Mapped staging buffer
    participant Pool as CommandBuffer one-shot helper
    participant GPU as Graphics queue and device-local vertex buffer
    Mesh->>Staging: memcpy vertex bytes
    Mesh->>Pool: beginSingleTimeCommands
    Mesh->>Pool: record vkCmdCopyBuffer from staging to device buffer
    Mesh->>Pool: endSingleTimeCommands
    Pool->>GPU: submit copy with one-shot fence
    Pool->>Pool: wait for fence
    GPU-->>Pool: fence signals after copy work
    Pool->>Pool: free temporary command buffer
    Note over Mesh,Staging: Staging stays owned by VertexBuffer.
    Note over Mesh,GPU: No explicit transfer-to-vertex-fetch dependency is recorded here.
```

### Texture upload

[`TextureLoader::load`](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L32-L124) reads an image such as `statue.jpg` with `stbi_load(..., STBI_rgb_alpha)`. It stages `width × height × 4` bytes in mapped coherent memory. The destination is an optimal-tiling, device-local `VK_FORMAT_R8G8B8A8_SRGB` image with one sample, one level, and `TRANSFER_DST | SAMPLED` usage. The input JPEG and the Vulkan image are different encodings and storage: the GPU samples the uploaded texels, not the file bytes.

Source: [texture.cpp, transition, copy, transition, and staging release](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L64-L83).

```cpp
m_vulkanSwapChain->transitionImageLayout(
        m_textureImage, VK_FORMAT_R8G8B8A8_SRGB,
        VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
);

m_vulkanSwapChain->copyBufferToImage(
        m_textureStagingBuffer->GetBuffer(),
        m_textureImage,
        static_cast<uint32_t>(texWidth),
        static_cast<uint32_t>(texHeight)
);

m_vulkanSwapChain->transitionImageLayout(
        m_textureImage, VK_FORMAT_R8G8B8A8_SRGB,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
);

m_textureStagingBuffer.reset();
```

Each helper begins and ends its **own** one-shot command:

| Operation | How it is recorded | Why it exists |
| --- | --- | --- |
| `UNDEFINED` → `TRANSFER_DST_OPTIMAL` | `VkImageMemoryBarrier`, `TOP_OF_PIPE` → `TRANSFER`, no source access → `TRANSFER_WRITE`. | The image has no contents to preserve; the copy needs the destination layout. |
| Buffer-to-image copy | `vkCmdCopyBufferToImage` with offset zero, row length and image height zero for tightly packed data, the color subresource, and extent covering the decoded image. | Transfers the staged pixels into the image in its device layout. |
| `TRANSFER_DST_OPTIMAL` → `SHADER_READ_ONLY_OPTIMAL` | `VkImageMemoryBarrier`, `TRANSFER` → `FRAGMENT_SHADER`, `TRANSFER_WRITE` → `SHADER_READ`. | Makes the transfer writes available to fragment sampling and sets the layout described by the texture descriptor. |

The barriers and copy region are in [`Swapchain::transitionImageLayout` and `copyBufferToImage`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L301-L406). A successful sequence includes three host waits. The staging buffer is reset afterward. The loader then creates a view and writes the texture set, as shown in [Descriptors](descriptors-and-shaders.md#writing-descriptors). Counting the depth transition and vertex upload, the demo calls the synchronous one-shot path five times before the render thread starts.

```mermaid
sequenceDiagram
    participant CPU as TextureLoader on CPU
    participant Cmd as Swapchain helpers and one-shot commands
    participant GPU as Graphics queue and texture image
    CPU->>CPU: decode RGBA pixels and copy into mapped staging
    CPU->>Cmd: transitionImageLayout to transfer destination
    Cmd->>GPU: submit image barrier
    GPU-->>Cmd: fence completion observed by host wait
    CPU->>Cmd: copyBufferToImage
    Cmd->>GPU: submit copy from staging
    GPU-->>Cmd: fence completion observed by host wait
    CPU->>Cmd: transitionImageLayout to shader read-only
    Cmd->>GPU: submit transfer-write to shader-read barrier
    GPU-->>Cmd: fence completion observed by host wait
    CPU->>CPU: reset staging, create view and write descriptor set
```

### Persistent uniform mappings

Camera and transform uniform buffers use a different path. [`UniformBuffer::allocateCameraBuffer` and `allocateTransformBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L106-L155) each create one `UNIFORM_BUFFER` per swapchain image `i` with `HOST_VISIBLE | HOST_COHERENT`, map each allocation, and retain the pointer. `Scene::update` calls the update methods with `i`; those methods `memcpy` the matrix data into the selected mapping. No one-shot copy or map/unmap occurs on each update. The descriptor continues to point to the same buffer range. [Frame Lifecycle](frame-lifecycle-and-synchronization.md#one-frame-through-the-source) explains why writing that range at the current position in the host loop is unsafe.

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
    CPU -->|"memcpy matrices for image i"| Mapping
    Set -.->|"references, does not own"| Memory
    Set --> Shader
```

An illustrative configuration of three swapchain images gives three camera buffers and three transform buffers for one active renderable, each with its own allocation and mapping. Another object constructs another pair of arrays, separate from the pool's shared descriptor set handles. That distinction explains both memory growth and the set-overwrite issue when increasing the scene size.

### Release points

[`Buffer::~Buffer`](../../app/src/main/cpp/src/zenith/graphics/buffers/buffer.cpp#L20-L23) calls `vkFreeMemory` before `vkDestroyBuffer`. [`vkFreeMemory`](https://docs.vulkan.org/refpages/latest/refpages/source/vkFreeMemory.html) implicitly unmaps a mapped allocation and permits freeing memory still bound to a resource once submitted accesses have completed and the resource will not be used again. The mapping is no longer valid after the free.

| Storage | Source-level release point |
| --- | --- |
| Texture staging | Reset by `TextureLoader::load` after the three synchronous one-shot operations. |
| Texture view, image, and backing memory | [`TextureLoader::~TextureLoader`](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L26-L30) destroys the view, destroys the image, and then frees its memory. |
| Vertex staging and device buffer | [`VertexBuffer::~VertexBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L38-L45) resets the device buffer and then the staging buffer. |
| Mapped UBOs | Released through [`UniformBuffer::~UniformBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L89-L104), which still needs access to swapchain image metadata. The `Scene` is destroyed before the `Swapchain` on the normal path. |

These points describe where destruction is called. The associated execution must have completed, and recordings that reference the released resources must not be submitted again. See [teardown](engine-lifecycle-and-ownership.md#teardown) and [command cache dependencies](command-buffers.md#what-gets-cached).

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

Staging lets static draw data use memory suitable for GPU access while the uploads start from memory writable by the CPU. The coherent persistent mappings avoid a map/unmap and transfer submission for small recurring matrix updates. The direct allocation model is simple to inspect and fits the demo; duplicating buffers per image and object increases allocation count and retained memory as content grows. Three synchronous submits make texture setup easy to sequence but put more waits into initialization.

## Known Issues and Validation

- [Audit finding 5](../TECHNICAL_AUDIT.md#5-vertex-upload-has-no-explicit-dependency-for-vertex-fetch) distinguishes the vertex copy's host wait from a device-side vertex input dependency.
- [Audit finding 2](../TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them) covers post-submit uniform writes and missing initialization before the first draw.
- [Android lifecycle, memory, and assets](../TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets) covers unchecked bind/map failures, missing cleanup after partial allocation, decoded pixels that are not freed, and the null staging pointer if `TextureLoader::load` is called again after the first successful load.
- [Mobile GPU performance hypotheses](../TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) cover startup waits, staging retention, and per-object allocation cost. Profile CPU decode and I/O separately from GPU transfer and host fence waits. Use Vulkan validation to check resource usage and synchronization; successful copies on one device are not proof of all memory dependencies.

## Future Considerations

The existing staging helpers can remain while making copy-to-consumer dependencies explicit and releasing temporary resources at the right completion point. Combining compatible barriers and copies into fewer submissions or suballocating repeated small buffers may be valuable at larger content counts. Their benefit should be measured separately from correcting failure cleanup and mapped-write ordering.
