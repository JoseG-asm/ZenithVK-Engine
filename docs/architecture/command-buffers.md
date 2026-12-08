# Command Buffer Recording, Caching, and Reuse

[Index](../README.md) · Previous: [Frame Lifecycle and CPU/GPU Synchronization](frame-lifecycle-and-synchronization.md) · Next: [Descriptor Allocation and Shader Bindings](descriptors-and-shaders.md)

A command buffer is a recorded list of Vulkan work. In ZenithVK, a primary describes the render pass for one swapchain image. A secondary describes an object's draw in that pass. The CPU reuses a recorded draw while the objects and handles it refers to remain valid, even while the matrix bytes read by the shader change. Scene mutations now invalidate the affected recordings before the next submission. The [frame chapter](frame-lifecycle-and-synchronization.md) owns the submit and completion timeline.

## As Implemented

### Pool, primaries, and secondaries

[`CommandPool::createCommandPool`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandpool.cpp#L18-L26) uses the graphics queue family and `VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT`. `TRANSIENT` is a usage hint, not a lifespan or synchronization guarantee. `RESET_COMMAND_BUFFER` permits individual command buffer reset. [`CommandBuffer`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L23-L64) owns this pool, aliases its raw handle in `m_buffersAllocator`, and keeps a fence for one-shot commands.

- [`CommandBuffer::createCommandBuffers`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L66-L137) allocates `N` primaries after the swapchain's actual image count is known. It stores both the handles and parallel `PrimaryCommandBuffer` metadata entries with the same handle, `recorded = false`, and `dirty = false`. With GPU timing enabled it also creates a timestamp query pool with two queries per image and logs whether timing is enabled or why it is unavailable.
- Each [`CommandEncoder`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L17-L40) allocates `N` secondaries from the same pool. It stores the handles in a vector and initializes per-image `SecondaryCommandBuffer` records. These data structures reference the same allocations; they do not allocate a second Vulkan buffer per entry. The encoder frees its secondary allocations on destruction; the command wrapper frees its primaries and destroys the pool.
- In the demo with one `Renderable`, an illustrative `N = 3` yields three primaries and three secondaries. In a scene with `R` active renderables or entity encoders the count is `N` primaries and `R × N` secondaries, in addition to any temporary upload command. `m_secondaryBuffersPerFrame` is rebuilt each CPU iteration from the chosen image's secondary handles; it is a list of references, not new allocations of Vulkan command buffers.

```mermaid
classDiagram
    class CommandBuffer {
        createCommandBuffers()
        begin()
        end()
        submit()
        enqueueAcquireWait()
        invalidatePrimaries()
        beginSingleTimeCommands()
        endSingleTimeCommands()
    }
    class CommandPool {
        createCommandPool()
        GetCommandPool()
    }
    class PrimaryCommandBuffer {
        commandBuffer
        recorded
        dirty
    }
    class CommandEncoder {
        recordCommands()
        prepareDraw()
        invalidate()
    }
    class SecondaryCommandBuffer {
        commandBuffer
        recorded
        dirty
    }
    class Renderable {
        prepareDraw()
        recordCommands()
    }
    CommandBuffer *-- CommandPool : owns
    CommandBuffer *-- PrimaryCommandBuffer : one record per image
    Renderable *-- CommandEncoder : owns
    CommandEncoder *-- SecondaryCommandBuffer : one record per image
    CommandEncoder ..> CommandBuffer : borrows allocator
```

### Secondary recording

After acquiring image `i`, waiting for any tracked prior graphics submission for `i`, and preparing the present fence, [`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L371-L385) invokes `onUpdate` and [`Scene::prepareDraws`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L604-L624). For every renderable, and for every entity that has an encoder plus a camera, texture, transform, and mesh, `Renderable::prepareDraw` or `CommandEncoder::prepareDraw` publishes that object's UBOs for `i` and then records its secondary. The secondary handles are collected in the scratch list. The source records these encoders **sequentially on the render thread**; the existence of secondaries is not evidence of parallel recording in ZenithVK.

In [`CommandEncoder::recordCommands`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L59-L91):

1. If the entry is `dirty`, reset its Vulkan command buffer, clear `dirty` and `recorded`. If still `recorded`, return early. The code tests these flags as a cache, not as a query of Vulkan command buffer state.
2. Specify inheritance with the render pass, subpass `0`, and `framebuffer[i]` and begin with `VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT`. This means the secondary is recorded to execute **within** the primary's corresponding render pass. It does not begin or end that pass itself.
3. Bind the graphics pipeline, then the three descriptor sets in order: this object's camera set for `i`, its texture set, and its transform set for `i`. Bind the mesh's device vertex buffer at offset zero and call `vkCmdDraw` for `GetVertexData().size()` vertices and one instance. The sets, pipeline layout, and vertices must agree with the [shader interface](descriptors-and-shaders.md#the-shader-interface).
4. End recording and mark `recorded = true`. Recording does not submit the secondary on its own. The primary executes it through `vkCmdExecuteCommands`.

Source: [command_encoder.cpp, inheritance and begin](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L69-L90).

```cpp
VkCommandBufferInheritanceInfo inheritInfo{};
inheritInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO;
inheritInfo.renderPass = m_vulkanSwapchain->GetRenderPass();
inheritInfo.subpass = 0;
inheritInfo.framebuffer = m_vulkanSwapchain->GetFrameBuffer(imageIndex);
VkCommandBufferBeginInfo beginInfo{};
beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
beginInfo.flags = VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
beginInfo.pInheritanceInfo = &inheritInfo;

m_objectPipeline->bind(commands);
const std::array sets{draw.camera.GetDescriptorSet(imageIndex), draw.texture.GetTextureDescriptorSet(),
                      draw.transform.GetDescriptorSet(imageIndex)};
m_cmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, m_objectPipeline->GetPipelineLayout(),
                        0, sets.size(), sets.data(), 0, nullptr);
```

### Primary recording

After collecting the secondaries, the scene calls [`CommandBuffer::begin` and `end`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L143-L210) with `i`. `begin` checks `dirty` and `recorded` using the same basic pattern. On a recording miss, it begins the primary with `VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT` and configures `VkRenderPassBeginInfo` for the render pass, framebuffer for `i`, and the swapchain-sized render area. It supplies white color and depth `1.0` as the two clears. `vkCmdExecuteCommands` runs only when the secondary list is non-empty, so a scene without draws records a valid empty pass instead of an invalid zero-count call. [`end`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L195-L210) closes the render pass and the command buffer, then sets `recorded = true`. If `begin` returned early for a cache hit, `end` also returns early.

Source: [commandbuffer.cpp, executing the scene's secondaries](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L187-L190).

```cpp
m_cmdBeginRenderPass(m_commandBuffersManager[imageIndex].commandBuffer, &renderPassBeginInfo, VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS);

// EXECUTE SECONDARY COMMANDS OF SCENE
if (!secondaryCommands.empty()) {
    m_cmdExecuteCommands(primary, static_cast<u32>(secondaryCommands.size()), secondaryCommands.data());
}
```

`VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS` declares that the subpass contents come from secondaries, which explains why the primary handles the render pass and the objects hold draw commands. The primary is submitted after a successful fence reset; [the per-image submission check](frame-lifecycle-and-synchronization.md#one-frame-through-the-source) guarantees that the previous recording for `i` is no longer pending before it can be reset.

```mermaid
sequenceDiagram
    participant S as Scene drawScene
    participant E as Each object encoder
    participant C as CommandBuffer
    S->>S: observe completion of any prior graphics use of i and prepare the present fence
    loop Each active renderable or complete entity
        S->>E: prepareDraw(i): write the object's UBOs for i
        E->>E: reset if dirty; record if needed; bind pipeline, sets, vertex buffer; draw
        E-->>S: return secondary handle for i
    end
    S->>C: begin(i, secondary list), then end(i)
    alt primary not already recorded after dirty check
        C->>C: begin primary and render pass
        C->>C: vkCmdExecuteCommands with the current list when non-empty
        C->>C: end render pass and primary
    else cached primary
        Note over C: The recorded list is not replaced.
    end
    S->>S: reset the fence for slot f successfully
    S->>C: submit primary[i] with slot f fence, wait on imageAvailable[f], signal renderFinished[i]
    C-->>S: VkResult controls whether present is attempted
```

### What gets cached and when it is invalidated

The flags are local bookkeeping. In both recording functions the `dirty` branch resets the buffer, clears `dirty`, and clears `recorded`; a cache hit returns without touching Vulkan. The current code invalidates in these cases:

- [`Renderable::update`](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L62-L64) calls `CommandEncoder::invalidate`, which marks each recorded secondary `dirty` and marks recorded primaries `dirty`.
- [`CommandEncoder::invalidate`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L47-L50) only sets `dirty` on entries that are already `recorded`; unrecorded entries will be recorded normally.
- [`Scene::addObject`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L537-L543) waits for submitted work when replacing an existing tag, then invalidates the primaries before the map assignment. [`Scene::removeObject`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L545-L552) waits for submitted work, invalidates the primaries, and erases the entry.
- [`Scene::addComponent`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L186-L191) waits for submitted work when replacing an existing component, invalidates every entity encoder, and then constructs the replacement. [`Scene::removeEntity`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L580-L602) waits, invalidates, removes components in dependency order, and updates the default camera.
- [`Renderable::SetTransform`](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L66-L74) verifies GPU completion through the bounded device wait before replacing the transform and invalidating. If completion cannot be confirmed, it throws instead of freeing resources the GPU may still read.

Under `ZENITHVK_GPU_TIMING`, the primary's recording contains the query reset and the start/end timestamp writes. Those commands execute again with the cached primary on every submission, so timing does not force a re-record. The start is written at `COLOR_ATTACHMENT_OUTPUT_BIT`, after the acquire wait, and the end at `BOTTOM_OF_PIPE_BIT` after the render pass. The host reads a completed image's range only after its fence wait, without `VK_QUERY_RESULT_WAIT_BIT`.

```mermaid
flowchart TD
    Existing["Select cached command record by image i"]
    Dirty{"Is dirty set?"}
    Reset["Reset Vulkan buffer, clear dirty and recorded"]
    Recorded{"Is recorded set?"}
    Keep["Return without re-recording"]
    Record["Record commands and set recorded on end"]
    Existing --> Dirty
    Dirty -->|"yes"| Reset --> Recorded
    Dirty -->|"no"| Recorded
    Recorded -->|"yes"| Keep
    Recorded -->|"no"| Record
```

| Change | What the recorded command refers to | Consequence |
| --- | --- | --- |
| Change matrix bytes in the same mapped UBO range | The secondary binds a descriptor set; it does not record a literal matrix. | Existing command data can be reused if the backing data writes are correctly synchronized. `prepareDraw` updates the UBO for `i` before every submission, skipping the copy when the camera inputs or the model matrix are unchanged. |
| Rewrite a descriptor set or change the bound set | Bound set handles and descriptor lifetime are part of execution. Updating contents has Vulkan usage restrictions for sets referred to by recorded or pending commands. | A component `rebind` or texture `rebind` is a scene-generation change. The scene waits for submitted work before replacing components; the renderer recreates the whole generation for swapchain changes. |
| Replace a vertex buffer or change draw count | The buffer handle, offset, and draw arguments are recorded. | The secondary needs an appropriate new recording; `Scene::addObject`/`removeObject`/`addComponent`/`removeEntity` invalidate before freeing. |
| Add, remove, or replace a `Renderable` | The primary contains the secondary list it captured when recorded. | The scene waits for submitted work and invalidates primaries, so the next frame re-executes the new list. |
| Change framebuffer or render pass | The primary refers to a framebuffer; the secondary records inheritance from that image's framebuffer and pass. | A swapchain generation replaces both primaries and secondaries together. |

Conceptually, Vulkan's reusable command buffer path is `Initial → Recording → Executable → Pending → Executable`. Resetting or invalidating dependencies is separate from the `recorded` boolean. A `ONE_TIME_SUBMIT` recording has different post-execution reuse rules; it is not part of the long-lived draw cache.

```mermaid
stateDiagram-v2
    [*] --> Initial
    Initial --> Recording: begin
    Recording --> Executable: end
    Executable --> Pending: submit
    Pending --> Executable: complete reusable recording
    Pending --> Invalid: complete one-time recording
    Executable --> Invalid: referenced object no longer valid
    Executable --> Initial: reset when not pending
    Invalid --> Initial: reset when allowed
```

### One-shot path

[`beginSingleTimeCommands` and `endSingleTimeCommands`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L260-L312) allocate a temporary primary from the same pool with `ONE_TIME_SUBMIT`, end it, reset the upload fence, submit on the graphics queue, wait for the fence, and free the command. There is no swapchain image index in this path. The wait makes completed work available for host lifetime decisions such as freeing the temporary command, assuming submission and wait succeed. If the fence wait fails for a reason other than device loss, the code attempts the bounded device wait before deciding whether the command buffer may be freed; when completion cannot be confirmed, the pool-owned handle is kept alive and the error is rethrown. This path does not replace all memory dependencies of later GPU consumers. [Memory and Uploads](memory-and-uploads.md#vertex-upload) illustrates that distinction with vertex and texture transfers.

## Vulkan Contract

- **Before recording:** the pool and handles must exist, and the buffer must be in a state that permits beginning or resetting it. Host access to a pool and its buffers has external synchronization requirements. The current startup and render loop use the pool from different phases, not worker threads recording against it concurrently.
- **Before executing a secondary:** the primary must be in the appropriate subpass, the secondary must be valid for it, and the framebuffer specified in inheritance must match when non-null. `vkCmdExecuteCommands` requires a nonzero command buffer count; the code now checks the list is non-empty. See [vkCmdExecuteCommands](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdExecuteCommands.html).
- **While pending:** do not reset or free a pending recording or resources the GPU still accesses. In this code, only the primary is begun with `SIMULTANEOUS_USE`. The secondaries are not eligible for resubmission while pending; the primary's flag does not change their usage. The [per-image submission check](frame-lifecycle-and-synchronization.md#one-frame-through-the-source) covers both the recordings and their matrix reads. See [vkQueueSubmit](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueueSubmit.html) for the rules on both levels.
- **After changing a referenced resource:** invalidate or replace the affected recordings as required and defer destroying former resources until their uses complete. The scene waits on the tracked slot fences before invalidation. See [Vulkan command buffer lifecycle](https://docs.vulkan.org/spec/latest/chapters/cmdbuffers.html#commandbuffers-lifecycle) and [descriptor update rules](https://docs.vulkan.org/refpages/latest/refpages/source/vkUpdateDescriptorSets.html).

## Inferred Intent

The separation lets object-specific draws be assembled under an image-specific render pass without rerecording the whole stream on a frame where only uniform data changes. Invalidation is explicit and centralized in the scene operations that change ownership, so a cache hit is only possible while the referenced handles remain valid. The trade-off is `R × N` secondaries and a synchronous wait before structural mutations. The one-shot path is simple for a small startup workload; it trades throughput for an immediate completion point on the host.

## Known Issues and Validation

`Scene` checks the frame fence reset and [`CommandBuffer::submit`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L314-L333) result before presenting. See [frame result handling](frame-lifecycle-and-synchronization.md#frame-result-handling-and-swapchain-recreation) for the wait-only cleanup path. [Cache invalidation under scene mutation](../TECHNICAL_AUDIT.md#12-command-buffer-reuse-has-no-invalidation-protocol-for-scene-changes) now has a source-level protocol; device validation with add/remove/replace operations is pending. [Zero secondaries from the entity path](../TECHNICAL_AUDIT.md#9-typed-composition-exists-but-does-not-feed-the-frame) is addressed in source: `prepareDraws` visits complete entities and the primary skips an empty execute list. Validate both paths with Draw validation and at least one entity in the scene.

Validation should distinguish the first recording for an image, ordinary reuse, an empty draw list, and mutation of a recorded object's dependencies. A CPU trace with a representative scene would show how much time the cache saves; it is not measured here. GPU timing keeps the cache intact: it adds query commands and one host readback per completed submission, so it remains a measurement mode with a small cost rather than a separate render path.

## Future Considerations

Resource changes already invalidate affected primaries and secondaries through the scene operations. A finer-grained dependency map could retain more cached recordings during a scene edit, but it would need to model which component each secondary binds. Parallel recording or a separate upload pool should be evaluated against workload and synchronization needs rather than inferred from the existence of secondaries.
