# Command Buffer Recording, Caching, and Reuse

[Index](../README.md) · Previous: [Frame Lifecycle and CPU/GPU Synchronization](frame-lifecycle-and-synchronization.md) · Next: [Descriptor Allocation and Shader Bindings](descriptors-and-shaders.md)

A command buffer is a recorded list of Vulkan work. In ZenithVK, a primary describes the render pass for one swapchain image. A secondary describes an object's draw in that pass. The CPU can reuse the recorded draw when the objects and handles it refers to remain valid, even while the matrix bytes read by the shader change. The [frame chapter](frame-lifecycle-and-synchronization.md) owns the submit and completion timeline.

## As Implemented

### Pool, primaries, and secondaries

[`CommandPool::createCommandPool`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandpool.cpp#L18-L26) uses the graphics queue family and `VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT`. `TRANSIENT` is a usage hint, not a lifespan or synchronization guarantee. `RESET_COMMAND_BUFFER` permits individual command buffer reset. [`CommandBuffer`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L14-L58) owns this pool, aliases its raw handle in `m_buffersAllocator`, and keeps a fence for one-shot commands.

- [`CommandBuffer::createCommandBuffers`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L60-L81) allocates `N` primaries after the swapchain's actual image count is known. It stores both the handles and parallel `PrimaryCommandBuffer` metadata entries with the same handle, `recorded = false`, and `dirty = false`.
- Each [`CommandEncoder`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L49-L73) allocates `N` secondaries from the same pool. It stores the handles in a vector and initializes per-image `SecondaryCommandBuffer` records. These data structures reference the same allocations; they do not allocate a second Vulkan buffer per entry. The encoder frees its secondary allocations on destruction; the command wrapper frees its primaries and destroys the pool.
- In the demo with one `Renderable`, an illustrative `N = 3` yields three primaries and three secondaries. In a scene with `R` active renderables the count is `N` primaries and `R × N` secondaries, in addition to any temporary upload command. `m_secondaryBuffersPerFrame` is rebuilt each CPU iteration from the chosen image's secondary handles; it is a list of references, not new allocations of Vulkan command buffers.

```mermaid
classDiagram
    class CommandBuffer {
        createCommandBuffers()
        begin()
        end()
        submit()
        enqueueAcquireWait()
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
        GetSecundaryCommandBuffer()
    }
    class SecondaryCommandBuffer {
        commandBuffer
        recorded
        dirty
    }
    class Renderable {
        recordCommands()
        GetSecondaryCommandBuffer()
    }
    CommandBuffer *-- CommandPool : owns
    CommandBuffer *-- PrimaryCommandBuffer : one record per image
    Renderable *-- CommandEncoder : owns
    CommandEncoder *-- SecondaryCommandBuffer : one record per image
    CommandEncoder ..> CommandBuffer : borrows allocator
```

### Secondary recording

After acquiring image `i` and waiting for any tracked prior graphics submission for `i`, [`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L328-L345) publishes its UBOs and calls `recordCommands(i)` for each object. `Renderable` delegates to its `CommandEncoder` and returns the secondary handle for the scratch list. The source records these encoders **sequentially on the render thread**. Secondary command buffers are compatible with other recording strategies, but their existence is not evidence of parallel recording in ZenithVK.

In [`CommandEncoder::recordCommands`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L75-L127):

1. If the record is `dirty`, reset its Vulkan command buffer and clear `recorded`. If still `recorded`, return early. The code tests these flags as a cache, not as a query of Vulkan command buffer state.
2. Specify inheritance with the render pass, subpass `0`, and `framebuffer[i]` and begin with `VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT`. This means the secondary is recorded to execute **within** the primary's corresponding render pass. It does not begin or end that pass itself.
3. Bind the graphics pipeline, then the three descriptor sets in order: camera for `i`, texture for the object, and transform for `i`. Bind the mesh's device vertex buffer at offset zero and call `vkCmdDraw` for `GetVertexData().size()` vertices and one instance. The sets, pipeline layout, and vertices must agree with the [shader interface](descriptors-and-shaders.md#the-shader-interface).
4. End recording and mark `recorded = true`. Recording does not submit the secondary on its own. The primary will execute it through `vkCmdExecuteCommands`.

Source: [command_encoder.cpp, inheritance and begin](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L85-L99).

```cpp
VkCommandBufferInheritanceInfo inheritInfo{};
inheritInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO;
inheritInfo.renderPass = m_vulkanSwapchain->GetRenderPass();
inheritInfo.subpass = 0;
inheritInfo.framebuffer = m_vulkanSwapchain->GetFrameBuffer(imageIndex);
inheritInfo.occlusionQueryEnable = VK_FALSE;
inheritInfo.queryFlags = 0;
inheritInfo.pipelineStatistics = 0;

VkCommandBufferBeginInfo beginInfo{};
beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
beginInfo.flags = VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
beginInfo.pInheritanceInfo = &inheritInfo;

m_beginCommandBuffer(m_objectDrawCommands[imageIndex]->commandBuffer, &beginInfo);
```

### Primary recording

After collecting the secondaries, the scene calls [`CommandBuffer::begin` and `end`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L83-L132) with `i`. `begin` checks `dirty` and `recorded` using the same basic pattern. On a recording miss, it begins the primary with `VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT` and configures `VkRenderPassBeginInfo` for the render pass, framebuffer for `i`, and the swapchain-sized render area. It supplies white color and depth `1.0` as the two clears. [`end`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L123-L132) closes the render pass and the command buffer, then sets `recorded = true`. If `begin` returned early for a cache hit, `end` also returns early.

Source: [commandbuffer.cpp, executing the scene's secondaries](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L115-L118).

```cpp
m_cmdBeginRenderPass(m_commandBuffersManager[imageIndex].commandBuffer, &renderPassBeginInfo, VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS);

// EXECUTE SECONDARY COMMANDS OF SCENE
m_cmdExecuteCommands(m_commandBuffersManager[imageIndex].commandBuffer, secondaryCommands.size(), secondaryCommands.data());
```

`VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS` declares that the subpass contents come from secondaries, which explains why the primary handles the render pass and the objects hold draw commands. The current call to `vkCmdExecuteCommands` is unconditional. The active demo supplies a renderable, but an empty scene or a scene containing only the unused entity path would produce a zero-length list. See [audit finding 9](../TECHNICAL_AUDIT.md#9-typed-composition-exists-but-does-not-feed-the-frame).

```mermaid
sequenceDiagram
    participant S as Scene drawScene
    participant E as Each Renderable encoder
    participant C as CommandBuffer
    S->>S: observe completion of any prior graphics use of i and write its UBOs
    loop Each active renderable for image i
        S->>E: recordCommands(i)
        alt secondary not already recorded after dirty check
            E->>E: begin with inheritance, bind pipeline, sets, vertex buffer, draw, end
        else cached secondary
            Note over E: Keep the executable recording.
        end
        E-->>S: return secondary handle for i
    end
    S->>C: begin(i, secondary list), then end(i)
    alt primary not already recorded after dirty check
        C->>C: begin primary and render pass
        C->>C: vkCmdExecuteCommands with the current list
        C->>C: end render pass and primary
    else cached primary
        Note over C: The recorded list is not replaced.
    end
    S->>S: reset the fence for slot f successfully
    S->>C: submit primary[i] with slot f fence, wait on imageAvailable[f], signal renderFinished[i]
    C-->>S: VkResult controls whether present is attempted
```

### What gets cached

The flags are local bookkeeping. In both recording functions the `dirty` branch resets the buffer and clears `recorded`; that branch does not consume `dirty` itself. The currently visible mutation hook [`Renderable::update`](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L87-L101) has a commented-out dirty assignment. The active frame loop therefore has a warm cache for the built demo, but no complete invalidation protocol for changing its structure.

```mermaid
flowchart TD
    Existing["Select cached command record by image i"]
    Dirty{"Is dirty set?"}
    Reset["Reset Vulkan buffer and clear recorded"]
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
| Change matrix bytes in the same mapped UBO range | The secondary binds a descriptor set; it does not record a literal matrix. | Existing command data can be reused if the backing data writes are correctly synchronized. |
| Rewrite a descriptor set or change the bound set | Bound set handles and descriptor lifetime are part of execution. Updating contents has Vulkan usage restrictions for sets referred to by recorded or pending commands. | Check the validity of recordings and pending use. The sets in this renderer do not opt into a general update-after-bind scheme. |
| Replace a vertex buffer or change draw count | The buffer handle, offset, and draw arguments are recorded. | The secondary needs an appropriate new recording; lifetime protection is still required for the old draw. |
| Add, remove, or replace a `Renderable` | The primary contains the secondary list it captured when recorded. | Rebuilding the scratch list alone does not modify an already recorded primary. References to freed or rerecorded secondaries must be handled explicitly. |
| Change framebuffer or render pass | The primary refers to a framebuffer; the secondary records inheritance from that image's framebuffer and pass. | Both cache entries and compatibility with the pipeline need review. |

Conceptually, Vulkan's reusable command buffer path is `Initial → Recording → Executable → Pending → Executable`. Resetting or invalidating dependencies is separate from `recorded` the boolean. A `ONE_TIME_SUBMIT` recording has different post-execution reuse rules; it is not part of the long-lived draw cache.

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

[`beginSingleTimeCommands` and `endSingleTimeCommands`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L134-L167) allocate a temporary primary from the same pool with `ONE_TIME_SUBMIT`, end it, reset the upload fence, submit on the graphics queue, wait for the fence, and free the command. There is no swapchain image index in this path. The wait makes completed work available for host lifetime decisions such as freeing the temporary command, assuming submission and wait succeed. It does not replace all memory dependencies of later GPU consumers. [Memory and Uploads](memory-and-uploads.md#vertex-upload) illustrates that distinction with vertex and texture transfers.

## Vulkan Contract

- **Before recording:** the pool and handles must exist, and the buffer must be in a state that permits beginning or resetting it. Host access to a pool and its buffers has external synchronization requirements. The current startup and render loop use the pool from different phases, not worker threads recording against it concurrently.
- **Before executing a secondary:** the primary must be in the appropriate subpass, the secondary must be valid for it, and the framebuffer specified in inheritance must match when non-null. `vkCmdExecuteCommands` requires a nonzero command buffer count. See [vkCmdExecuteCommands](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdExecuteCommands.html).
- **While pending:** do not reset or free a pending recording or resources the GPU still accesses. In this code, only the primary is begun with `SIMULTANEOUS_USE`. The secondaries are not eligible for resubmission while pending; the primary's flag does not change their usage. The [per-image submission check](frame-lifecycle-and-synchronization.md#one-frame-through-the-source) covers both the recordings and their matrix reads. See [vkQueueSubmit](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueueSubmit.html) for the rules on both levels.
- **After changing a referenced resource:** invalidate or replace the affected recordings as required and defer destroying former resources until their uses complete. See [Vulkan command buffer lifecycle](https://docs.vulkan.org/spec/latest/chapters/cmdbuffers.html#commandbuffers-lifecycle) and [descriptor update rules](https://docs.vulkan.org/refpages/latest/refpages/source/vkUpdateDescriptorSets.html).

## Inferred Intent

The separation lets object-specific draws be assembled under an image-specific render pass without rerecording the whole stream on a frame where only uniform data changes. The trade-off is `R × N` secondaries and dependencies that must be tracked when an object or framebuffer changes. The synchronous one-shot path is simple for a small startup workload; it trades throughput for an immediate completion point on the host.

## Known Issues and Validation

`Scene` now checks the frame fence reset and [`CommandBuffer::submit`](../../app/src/main/cpp/src/zenith/graphics/commandbuffers/commandbuffer.cpp#L169-L188) result before presenting. See [frame result handling](frame-lifecycle-and-synchronization.md#frame-result-handling) for the wait-only cleanup path. [Cache invalidation under scene mutation](../TECHNICAL_AUDIT.md#12-command-buffer-reuse-has-no-invalidation-protocol-for-scene-changes) and [zero secondaries from the unfinished entity path](../TECHNICAL_AUDIT.md#9-typed-composition-exists-but-does-not-feed-the-frame) remain open. Continued execution after a failed begin/end or secondary allocation can make software flags diverge from actual Vulkan state.

Validation should distinguish the first recording for an image, ordinary reuse, an empty draw list, and mutation of a recorded object's dependencies. A CPU trace with a representative scene would show how much time the cache saves; it is not measured here.

## Future Considerations

Resource changes can invalidate precisely the primaries and secondaries that reference them while retaining cached recordings on ordinary UBO updates. That approach uses the current wrappers and makes the distinction between a data update and a command change explicit. Parallel recording or a separate upload pool should be evaluated against workload and synchronization needs rather than inferred from the existence of secondaries.
