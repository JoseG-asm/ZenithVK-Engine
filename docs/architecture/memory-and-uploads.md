# Vulkan Memory, Staging, and Uploads

[Index](../README.md) · Previous: [Descriptor Allocation and Shader Bindings](descriptors-and-shaders.md) · Next: [Scene, Renderables, and Experimental Entities](scene-and-components.md)

ZenithVK has three data paths worth tracing separately: CPU vertices copied to a device-local buffer, decoded texture pixels copied to a device-local image, and matrices written into persistent mappings. The first two share one staging arena and one deferred batch; the third is a permanently mapped allocation per image. Each path has a different combination of allocation, visibility, synchronization, and lifetime.

## As Implemented

### Allocation and binding

In Vulkan, creating a `VkBuffer` or `VkImage` describes how a resource is used. A separate `VkDeviceMemory` allocation supplies its backing storage, and binding associates the two. The allocation must use a type compatible with the resource requirements. A memory **type** supplies property flags and belongs to a memory **heap**, which is a memory budget/capacity. The source chooses a type from the physical device properties. Device resources receive one dedicated allocation each; the only suballocated storage is the host staging arena inside [`Uploader`](memory-and-uploads.md#batched-upload-flush), which packs every pending upload into one mapped `VkBuffer`.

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

[`Swapchain::createImage`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L238-L295) repeats the same type-selection scheme for images. It creates a 2D image with the supplied extent, format, samples and usage, sets depth/levels/array layers to one, uses exclusive sharing and `UNDEFINED` initial layout, queries memory requirements, allocates, and binds at offset zero. When the usage includes `TRANSIENT_ATTACHMENT`, the caller asks for `LAZILY_ALLOCATED` in addition to `DEVICE_LOCAL`; the type search retries without that bit when the driver exposes no such memory type, so the image is still usable and only the tile-memory optimization is lost. The name of the helper does not imply that `Swapchain` owns every image it creates; it returns image and memory handles by reference to the texture or render target owner.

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

[`MeshManager::MeshManager`](../../app/src/main/cpp/src/zenith/core/components/mesh_manager.cpp#L10-L19) creates a `VertexBuffer` that borrows the manager's CPU vertex vector. [`VertexBuffer::allocateBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L41-L54) computes `vertexCount × sizeof(Vertex)` and creates **only** the device-local `TRANSFER_DST | VERTEX_BUFFER` destination; it allocates no staging memory of its own. [`VertexBuffer::upload`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L55-L60) then hands the bytes to the swapchain's shared [`Uploader`](memory-and-uploads.md#batched-upload-flush), which copies them into a suballocated range of its staging arena. Only the device-local buffer is bound by the draw encoder.

For the demo, the CPU vector contains four vertices. Each carries position, color, and UV; the stride is the actual `sizeof(Vertex)`, as defined by [the vertex interface](descriptors-and-shaders.md#the-shader-interface). The copy region starts at offset zero in the destination and at the suballocated arena offset in the source; it covers the same byte count.

Source: [shader.cpp, vertex staging and copy](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L55-L60).

```cpp
void VertexBuffer::upload(Uploader& uploader) {
    uploader.stageBuffer(
            m_vertexDeviceBuffer->GetBuffer(),
            m_verticesReference.data(),
            sizeof(Vertex) * m_verticesReference.size()
    );
}
```

The copy itself is recorded later, by the flush, which brackets it with a `TRANSFER_WRITE` → `VERTEX_ATTRIBUTE_READ` buffer barrier at `TRANSFER` → `VERTEX_INPUT` stages. That barrier makes transfer writes visible to vertex fetch on the graphics queue and addresses the device dependency in [audit finding 5](../TECHNICAL_AUDIT.md#5-vertex-upload-has-no-explicit-dependency-for-vertex-fetch). Because staging is deferred, no submission or host wait happens per mesh; a scene that stages hundreds of meshes still costs one submission when the batch is flushed.

```mermaid
sequenceDiagram
    participant Mesh as MeshManager and VertexBuffer on CPU
    participant Arena as Shared staging arena
    participant Scene as Scene::prepareDraws
    participant GPU as Graphics queue and device-local vertex buffer
    Mesh->>Arena: memcpy vertex bytes at the next aligned offset
    Mesh->>Arena: queue a buffer copy entry
    Note over Arena: No submission yet; the batch owns the bytes.
    Scene->>Arena: flush before recording draws
    Arena->>GPU: one one-shot command with every copy and barrier
    GPU-->>Scene: fence completion observed by a single host wait
    Note over Arena: Offset resets; the same mapped chunk is reused.
```

### Texture upload

[`TextureLoader::load`](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L39-L82) decodes the asset with `stbi_load(..., STBI_rgb_alpha)`, rejects a failed decode or non-positive dimensions, and creates a device-local optimal-tiling `VK_FORMAT_R8G8B8A8_SRGB` image with one sample and one mip level. Instead of allocating staging memory, it passes the decoded pixels to [`Uploader::stageTexture`](../../app/src/main/cpp/src/zenith/graphics/uploads/uploader.cpp#L90-L121), which copies them into the shared arena and queues the image copy; the decoded CPU pixels are then freed. The image stays in `UNDEFINED` until the flush transitions it.

Source: [texture.cpp, image creation and staging](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L61-L82).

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

m_vulkanSwapChain->GetUploader().stageTexture(
        m_textureImage,
        pixels.get(),
        imageSize,
        texWidth,
        texHeight
);
m_textureImageView = m_vulkanSwapChain->createImageView(m_textureImage, VK_FORMAT_R8G8B8A8_SRGB,
                                                        VK_IMAGE_ASPECT_COLOR_BIT);
rebind(m_vulkanSwapChain, m_textureSetFactory);
```

### Batched upload flush

[`Uploader::flush`](../../app/src/main/cpp/src/zenith/graphics/uploads/uploader.cpp#L170-L260) records every pending copy into **one** one-shot command buffer and submits that batch once. Each texture entry contributes three operations in order:

| Operation | How it is recorded | Why it exists |
| --- | --- | --- |
| `UNDEFINED` → `TRANSFER_DST_OPTIMAL` | `VkImageMemoryBarrier`, `TOP_OF_PIPE` → `TRANSFER`, no source access → `TRANSFER_WRITE`. | The image has no contents to preserve; the copy needs the destination layout. |
| Buffer-to-image copy | `vkCmdCopyBufferToImage` at the staged arena offset, with row length and image height zero for tightly packed data, the color subresource, and extent covering the decoded image. | Transfers the staged pixels into the image in its device layout. |
| `TRANSFER_DST_OPTIMAL` → `SHADER_READ_ONLY_OPTIMAL` | `VkImageMemoryBarrier`, `TRANSFER` → `FRAGMENT_SHADER`, `TRANSFER_WRITE` → `SHADER_READ`. | Makes the transfer writes available to fragment sampling and sets the layout described by the texture descriptor. |

Buffer entries contribute a `vkCmdCopyBuffer` and a `TRANSFER_WRITE` → `VERTEX_ATTRIBUTE_READ | INDEX_READ` barrier. With timeline semaphores the batch is submitted with a `VkTimelineSemaphoreSubmitInfo` value and owns its staging buffer, so the arena offset resets immediately and the next batch gets a fresh arena; [`Uploader::retire`](../../app/src/main/cpp/src/zenith/graphics/uploads/uploader.cpp#L262-L285) frees completed batches by comparing `vkGetSemaphoreCounterValue` with the submitted values, without blocking. Frame submissions chain the newest value through `CommandBuffer::submit(..., timelineWait, timelineValue)`, so the first draw that reads the bytes waits on the GPU instead of the host. Only devices without timeline semaphores take the synchronous path, where `endSingleTimeCommands` waits for the same fence.

Three properties matter for scaling. Memory is bounded: the arena grows geometrically up to a 64 MiB chunk and flushes early when a batch would overflow it, so host staging cost is one chunk regardless of asset count. Submissions are bounded: `N` uploads cost one submission, not `N`, and no host wait when the device supports timeline semaphores. Lifetimes are explicit: a staged image is not sampleable until a flush, every destruction path flushes first, and a deferred release waits for upload completion only when a batch that could reference the resource is still outstanding. [`Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L934-L1139) flushes at the top of `prepareDraws` and before removing or replacing an object.

```mermaid
sequenceDiagram
    participant CPU as TextureLoader and MeshManager on CPU
    participant Arena as Uploader staging arena
    participant Cmd as CommandBuffer one-shot helper
    participant GPU as Graphics queue
    CPU->>Arena: decode, memcpy pixels, queue image copy
    CPU->>Arena: memcpy vertices, queue buffer copy
    CPU->>Arena: create views and write descriptors
    Note over Arena: Layouts stay UNDEFINED / no data until flush.
    Arena->>Cmd: flush, beginSingleTimeCommands
    Cmd->>GPU: record barriers and copies for every pending entry
    Arena->>GPU: one submit signalling the timeline value
    Arena->>Arena: keep the staging buffer with the batch, reset the offset
    GPU-->>Arena: later retire() observes the value complete and frees the batch
    Note over Arena: A device without timeline semaphores waits on the one-shot fence instead.
```

### Persistent uniform mappings

Camera and transform uniforms use a different path. [`UniformBuffer::allocateCameraBuffer` and `updateCameraBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L41-L111) create one mapped `HOST_VISIBLE | HOST_COHERENT` camera range per image; [`Scene::prepareDraws`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L934-L1139) writes the camera once per image and the model matrix of every draw into the [`TransformArena`](../../app/src/main/cpp/src/zenith/graphics/buffers/transform_arena.cpp#L54-L66), whose per-image buffers are persistently mapped and aligned to `minUniformBufferOffsetAlignment`. The dynamic transform descriptor offset selects the object's slot, so uniforms cost `2 × N` descriptor sets instead of `2 × R × N`. Both writers cache their last inputs: the camera only recomputes `view`/`proj` when the eye position, the display aspect, or `clipTransform` changed, and a transform slot is skipped when its matrix is byte-identical, so a static object costs no write at all. The descriptor identity and mapping persist across frames. See [Frame Lifecycle](frame-lifecycle-and-synchronization.md#one-frame-through-the-source).

```mermaid
flowchart LR
    CPU["Scene writes the camera and each model matrix"]
    Owner["Scene owns the camera UniformBuffer and the TransformArena"]
    Buffers["UniformBuffer and TransformArena own Buffer instances by image i"]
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

An illustrative configuration of three swapchain images gives three camera buffers and three transform arena buffers for the whole scene, each with its own allocation and mapping; the buffer count is independent of the object count. The transform arena reserves one slot per draw and grows a new generation when the scene outgrows it, retiring the previous buffers after the frames that referenced them; the capacity itself does not shrink. The descriptor pool budget and free path are described in [Descriptors](descriptors-and-shaders.md#pool-capacity-and-allocation).

### Release points

[`Buffer::~Buffer`](../../app/src/main/cpp/src/zenith/graphics/buffers/buffer.cpp#L27-L39) unmaps a live mapping, destroys the buffer, and frees the memory. Allocation failure uses the same cleanup on successfully created handles.

| Storage | Source-level release point |
| --- | --- |
| Staging batch | [`Uploader::flush`](../../app/src/main/cpp/src/zenith/graphics/uploads/uploader.cpp#L170-L260) hands the staging buffer to the submitted batch and resets the offset; [`Uploader::retire`](../../app/src/main/cpp/src/zenith/graphics/uploads/uploader.cpp#L262-L285) frees each batch once its timeline value is complete. [`Uploader::~Uploader`](../../app/src/main/cpp/src/zenith/graphics/uploads/uploader.cpp#L75-L88) confirms completion before releasing batches that are still outstanding. |
| Texture view, image, and backing memory | [`TextureLoader::~TextureLoader`](../../app/src/main/cpp/src/zenith/graphics/textures/texture.cpp#L32-L38) destroys the view, destroys the image, and then frees its memory. A failed view creation or set allocation uses the same cleanup. A removed entity's texture is destroyed by the deferred release instead of immediately. |
| Mesh slices | [`MeshManager::~MeshManager`](../../app/src/main/cpp/src/zenith/core/components/mesh_manager.cpp#L59-L64) returns the vertex and index slices to the shared [`BufferArena`](../../app/src/main/cpp/src/zenith/graphics/buffers/buffer_arena.cpp#L75-L95); the arena itself is owned by `Scene` and never rebinds a chunk, so an allocation stays valid until it is freed. |
| Mapped UBOs | [`UniformBuffer::~UniformBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L39) releases its camera buffers; [`TransformArena::~TransformArena`](../../app/src/main/cpp/src/zenith/graphics/buffers/transform_arena.cpp#L27) releases the active and retired generations. Teardown does not consult swapchain metadata. |

These points describe where destruction is called. The associated execution must have completed, and recordings that reference the released resources must not be submitted again. Removal paths therefore drop the recording first and defer the destructors through the [retirement queue](frame-lifecycle-and-synchronization.md#deferred-retirement-of-replaced-resources). See [teardown](engine-lifecycle-and-ownership.md#teardown) and [command cache dependencies](command-buffers.md#what-gets-cached-and-when-it-is-invalidated).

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

Staging lets static draw data use memory suitable for GPU access while the uploads start from memory writable by the CPU. The coherent persistent mappings avoid a map/unmap and transfer submission for small recurring matrix updates. Textures still receive one dedicated image allocation each, because Vulkan requires dedicated memory only when the driver reports it but the current path keeps image ownership simple; mesh vertices and indices come from device-local arenas, and camera and transform uniforms come from one buffer per image plus one transform arena, so per-object uniform duplication is gone. Texture and mesh uploads are grouped into one submission per flush, so setup costs one submission per batch rather than one per asset, and no host wait when the device supports timeline semaphores.

## Known Issues and Validation

- The [vertex visibility](../TECHNICAL_AUDIT.md#5-vertex-upload-has-no-explicit-dependency-for-vertex-fetch) and [mapped uniform ordering](../TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them) corrections require Vulkan and native debugger validation. In a fault-injection run, a failed `vkBindBufferMemory` or `vkMapMemory` should unwind startup without reaching a CPU copy for that buffer.
- The [memory and assets audit](../TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets) still applies to one-shot result handling and to asset paths that assume the package name. `Swapchain::createImage` and `createAttachment` now release the image, memory, and view they created before rethrowing. When `TextureLoader::load` fails after staging, it flushes the batch before destroying the image, because the pending copy still references that handle; if the flush cannot be confirmed the image is kept instead of freed. `TextureLoader::load` is private and runs during construction; live texture replacement and descriptor recycling still need a device-level lifetime test.
- [Mobile GPU performance hypotheses](../TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) cover startup waits and per-object allocation cost. The per-asset staging allocation and submission are gone: uploads share one arena and one submit per flush, so profile CPU decode and I/O separately from that single transfer. Use Vulkan validation to check resource usage and synchronization; successful copies on one device are not proof of all memory dependencies.

## Future Considerations

Replacing the dedicated allocations with a pool or a shared allocator may be valuable at larger content counts, as may batching per-object uniform blocks into one arena with dynamic offsets. Each change should be measured separately from the remaining one-shot error and cleanup paths, and each needs validation on a device.

## Buffer copy hazards on arena reuse

Arena slices are recycled after their owners retire, so a later upload can write bytes that an earlier draw used as vertex or index data. The retirement queue proves that the frame slots referencing the old owner have retired, but the upload batch is a separate submission and still needs an explicit execution dependency for the overwritten range. The flush records two dependencies per buffer copy:

- **WAR before the copy:** `VERTEX_ATTRIBUTE_READ | INDEX_READ` to `TRANSFER_WRITE` for exactly `[destinationOffset, destinationOffset + size)`. The source stage is `ALL_COMMANDS`, which covers attribute and index fetch in the legacy pipeline-stage model and in `synchronization2` alike; `synchronization2` converts the barrier through the existing path.
- **RAW after the copy:** `TRANSFER_WRITE` to `VERTEX_ATTRIBUTE_READ | INDEX_READ` at `VERTEX_INPUT`, unchanged, so the next draw observes the new bytes.

This adds no host wait and no `vkDeviceWaitIdle`: the dependency is recorded inside the upload command buffer, and the synchronous fallback still waits only on its own fence while the asynchronous path keeps the timeline semaphore. A first-use copy (memory never read before) is valid under the same barrier because the source scope simply matches nothing.