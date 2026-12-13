# Swapchain, Render Targets, and Graphics Pipeline

[Index](../README.md) · Previous: [Engine Lifetime and Resource Ownership](engine-lifecycle-and-ownership.md) · Next: [Frame Lifecycle and CPU/GPU Synchronization](frame-lifecycle-and-synchronization.md)

The swapchain supplies the images Android can present. How the renderer writes them depends on the selected sample count: at 1× it records the pass directly into the acquired swapchain image; above 1× it draws into a transient multisampled color attachment and resolves into the acquired image inside the render pass. This chapter describes how those objects are created, how Android orientation is handled, and how the fixed graphics pipeline uses them.

## As Implemented

### Swapchain selection and orientation

[`Renderer::createSwapchainResources`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L100-L158) obtains the native window extent with `windowExtent()`, creates a `CommandBuffer`, and constructs `Swapchain` with the current swapchain handle as `oldSwapchain` when a generation already exists. [`Swapchain::createSwapchain`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L182-L223) makes these decisions:

1. Query surface capabilities, formats, and present modes. Capabilities describe what the WSI can accept, including image count limits, extent limits, transforms, and composite alpha modes. Empty format or present-mode lists and a missing `VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT` are rejected.
2. Prefer `VK_FORMAT_B8G8R8A8_SRGB` with `VK_COLOR_SPACE_SRGB_NONLINEAR_KHR`; otherwise choose `formats[0]`. An `UNDEFINED` format is replaced with `VK_FORMAT_B8G8R8A8_SRGB`. Prefer `VK_PRESENT_MODE_MAILBOX_KHR`; fall back to `VK_PRESENT_MODE_FIFO_KHR`. FIFO queues requests in order; mailbox allows an older pending request to be replaced by a newer one. Graphics submissions and displayed frames can therefore have different rates.
3. [`configureOrientation`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L20-L56) selects `caps.currentTransform` when the surface supports it, otherwise the lowest supported transform bit. It records three extents: `displayExtent` is `currentExtent` when fixed or the native window extent when variable; `extent` is `displayExtent` with width and height swapped for 90°/270° transforms and then clamped to `minImageExtent`/`maxImageExtent`; that `extent` is the swapchain image extent. This follows Android's pre-rotation guidance: the surface extent describes the display orientation, while the image extent follows the identity orientation declared by `preTransform`.
4. Build `clipTransform` as a rotation around Z by the transform's angle, then negate its X column for the horizontally mirrored transform bits. The camera multiplies this matrix into a projection whose aspect comes from `displayExtent`, after the Y flip. The identity-oriented image then displays the surface's orientation without a composition pass; the viewport, scissor, render area, and attachments continue to use image `extent`.
5. Derive the requested image count from the present mode: `minimum + 1` for FIFO-style modes, and `max(minimum, 6)` for `MAILBOX`, clamped to `maxImageCount` when the maximum is nonzero. Mailbox may replace a pending image instead of scanning it out, so a two-deep queue lets the presentation engine stall the producer even though frames are being dropped; the deeper request keeps `acquireNextImage` supplied without touching rendering. Each image costs a full-size color target plus its view and framebuffer, about 9.3 MB at 2400×970 in `B8G8R8A8_SRGB`, and a deeper queue adds presentation latency, so the count is a trade-off and not a free throughput knob. `RendererConfig::requested.swapchainImages` can replace the derived count, clamped to the same limits, in any build; shipping builds keep `0`, which selects the derived count. The present mode itself comes from `RendererConfig::requested.presentMode` and falls back to FIFO when the surface does not advertise it. After `vkCreateSwapchainKHR`, enumerate the actual images and use that count as `SwapchainDetails::imageCount`. The request and actual count are different quantities, and the frame-slot count from `RendererConfig::requested.maxFramesInFlight` is independent of both.
6. Use concurrent sharing if the graphics and present queue families differ, otherwise exclusive sharing. Select the first supported composite alpha mode. Pass the chosen `preTransform` and the caller's `oldSwapchain`.
7. Pass `extent` as `imageExtent`. Log the window, display, and image extents, transform, requested and actual image counts, format, and present mode so a device capture identifies the configuration that produced a given result.

[`Swapchain::needsRecreation`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L172-L180) re-runs selection and compares format, color space, present mode, transform, both extents, requested image count, and composite alpha. [`Renderer::runFrames`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L245-L364) performs that check on `VK_ERROR_OUT_OF_DATE_KHR`, once after the first successful present, and every 30 frames only after the native window extent stops matching the recorded display extent. The driver queries are skipped while the extent is unchanged because each costs milliseconds. The one-shot check after the first present exists because the surface may report a provisional image-count range until a buffer has been queued; it re-derives the request exactly once, when the app is already presenting, instead of paying for the query every thirty frames.

Source: [swapchain.cpp, orientation and image extent](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L20-L56).

```cpp
details.displayExtent = caps.currentExtent.width == std::numeric_limits<u32>::max()
                        ? windowExtent : caps.currentExtent;
details.extent = details.displayExtent;
if (degrees == 90 || degrees == 270) std::swap(details.extent.width, details.extent.height);
details.extent.width = std::clamp(details.extent.width, caps.minImageExtent.width, caps.maxImageExtent.width);
details.extent.height = std::clamp(details.extent.height, caps.minImageExtent.height, caps.maxImageExtent.height);
```

```mermaid
flowchart TD
    Surface["Android Vulkan surface and physical device"]
    Capabilities["Query capabilities, formats, present modes and currentTransform"]
    Orientation["Select supported transform and compute displayExtent and image extent"]
    Select["Choose format, image count, sharing, alpha and present mode"]
    Create["vkCreateSwapchainKHR with oldSwapchain and preTransform"]
    Enumerate["vkGetSwapchainImagesKHR returns actual image count N"]
    Views["Create one color view for each image"]
    Targets["Create sample-count-dependent color, depth, render pass and framebuffers"]
    Surface --> Capabilities --> Orientation --> Select --> Create --> Enumerate --> Views --> Targets
```

The retrieval uses a count query followed by a fill call through `Util::enumerate`, and an empty image list is rejected. [`createImageView`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L226-L236) creates a 2D color view for each image. The view describes how the image is used by graphics; it is not a copy of the image. The swapchain supplies the `VkImage` handles, while the wrapper owns the views it creates. If target creation throws, the constructor calls `releaseResources` before rethrowing. That release path and [`Framebuffer::destroyFramebuffers`](../../app/src/main/cpp/src/zenith/graphics/renderpass/framebuffer.cpp#L29-L36) clear the handles they destroyed and null the swapchain handle, so a second call cannot double-destroy views or the chain.

### Depth, multisampling, and the attachment graph

[`Msaa::createColorImageMsaa`](../../app/src/main/cpp/src/zenith/graphics/antialiasing/msaa.cpp#L25-L60) chooses color and depth samples **together**. For the swapchain format and `TRANSIENT_ATTACHMENT | COLOR_ATTACHMENT` usage it queries `vkGetPhysicalDeviceImageFormatProperties`; an unsupported format returns no samples, and an extent larger than the format's `maxExtent` also returns no samples. It intersects that result with `framebufferColorSampleCounts` and `framebufferDepthSampleCounts`, and caps the result with `RendererConfig::requested.maxSamples` through the `sampleMask` helper. It logs `MSAA requestedLimit=... negotiatedSamples=...` before creating the attachment.

For each depth format in `D32_SFLOAT`, `D32_SFLOAT_S8_UINT`, `D24_UNORM_S8_UINT`, and `D16_UNORM`, the same query checks depth-attachment usage at the current extent. The code keeps the largest common sample count and the format that supports it. If no depth format supports the extent, initialization throws; otherwise the selected depth format and sample count are exposed to `DepthBuffer`. At 1× the class returns without creating a transient color image, because the swapchain image itself is the color attachment.

```cpp
const auto colorCounts = supportedSamples(details.format.format, COLOR_USAGE) | VK_SAMPLE_COUNT_1_BIT;
const auto allowed = limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts &
                     colorCounts & RendererConfig::sampleMask(m_config);
for (const VkFormat format : DEPTH_FORMATS) {
    const auto counts = allowed & supportedSamples(format, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
    const auto best = static_cast<VkSampleCountFlagBits>(std::bit_floor(counts));
    if (counts && (m_depthFormat == VK_FORMAT_UNDEFINED || best > m_maxSamples)) {
        m_maxSamples = best;
        m_depthFormat = format;
    }
}
```

[`DepthBuffer`](../../app/src/main/cpp/src/zenith/graphics/buffers/depthbuffer.cpp#L7-L24) creates a depth view with the selected format and the same sample count. The attachment requests `TRANSIENT_ATTACHMENT` so the driver may keep it in lazily allocated tile memory, with a fallback to the plain depth usage when the format or driver rejects the combination; the render pass discards depth (`DONT_CARE`), so nothing reads it after the subpass. The render pass declares `UNDEFINED` as the initial layout, so the one-shot transition that earlier revisions performed is gone: the subpass handles the layout transition for the depth attachment. These are separate attachments; MSAA determines how many samples they hold per pixel, while depth determines which covered samples may contribute. Depth is not permanently forbidden from becoming sampleable: removing the transient usage and the lazily allocated preference is enough to support future depth-dependent effects.

[`Renderpass::createRenderPass`](../../app/src/main/cpp/src/zenith/graphics/renderpass/renderpass.cpp#L21-L99) declares a single graphics subpass. Above 1× it uses three attachments:

| Attachment index | View in framebuffer `i` | Samples | Load / store | Initial → subpass → final layout |
| --- | --- | --- | --- | --- |
| `0` | Shared transient MSAA color view | Selected count | `CLEAR` / `DONT_CARE` | `UNDEFINED` → `COLOR_ATTACHMENT_OPTIMAL` → `COLOR_ATTACHMENT_OPTIMAL` |
| `1` | Shared depth view | Same as color | `CLEAR` / `DONT_CARE` for depth | `UNDEFINED` → `DEPTH_STENCIL_ATTACHMENT_OPTIMAL` → `DEPTH_STENCIL_ATTACHMENT_OPTIMAL` |
| `2` | Swapchain color view `i`, the resolve target | `VK_SAMPLE_COUNT_1_BIT` | `DONT_CARE` / `STORE` | `UNDEFINED` → `COLOR_ATTACHMENT_OPTIMAL` → `PRESENT_SRC_KHR` |

Above 1× the multisampled attachment stores nothing: the subpass resolves it into attachment `2`, which is the only consumed output, and the resolve mode and store operation are independent, so discarding the unresolved samples does not change the resolved values; it only avoids writing the tile back to memory. The transient image also requests a lazily allocated memory type, so a driver that exposes one can keep it in tile memory entirely. At 1× the color attachment is the swapchain image and must store.

At 1× it uses two attachments: attachment `0` is the swapchain image itself and also carries the final `PRESENT_SRC_KHR` layout, attachment `1` is depth, and `pResolveAttachments` is null.

[`Framebuffer::createFramebuffers`](../../app/src/main/cpp/src/zenith/graphics/renderpass/framebuffer.cpp#L37-L64) selects exactly those views in that order and sets `attachmentCount` to 3 or 2 to match the pass. Above 1×, each framebuffer changes the resolve view with `i` and refers to the **same two** color/depth attachments for the multisampled work. At 1×, each framebuffer refers to its own swapchain view plus the shared depth view. The render pass describes how the attachments are used; the framebuffer identifies the specific views and dimensions used for that instance. The primary command buffer chooses `framebuffer[i]` and supplies white color and depth `1.0` with stencil `0` as the clear entries. The pass always provides two clear values; the 1× pass ignores the unused resolve description. See [primary recording](command-buffers.md#primary-recording).

Source: [renderpass.cpp, subpass and external dependency](../../app/src/main/cpp/src/zenith/graphics/renderpass/renderpass.cpp#L71-L86).

```cpp
VkSubpassDescription subpass{};
subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
subpass.colorAttachmentCount = 1;
subpass.pResolveAttachments = multisampled ? &colorAttachmentResolveRef : nullptr;
subpass.pColorAttachments = &colorAttachmentRef;
subpass.pDepthStencilAttachment = &depthAttachmentRef;

VkSubpassDependency dependency = {};
dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
dependency.dstSubpass = 0;
dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                          VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
dependency.dstStageMask = dependency.srcStageMask;
dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                           VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
```

`srcSubpass = VK_SUBPASS_EXTERNAL` gives the dependency a source outside this render pass. Stage masks identify portions of work involved in execution ordering; access masks identify the memory accesses in scope. The dependency covers color writes as well as early and late depth testing, so a shared attachment written by an earlier image's pass is ordered before the next image reads or clears it. The [audit's attachment-sharing hypothesis](../TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) still calls for device-level validation of overlapping frames and tile behavior.

```mermaid
flowchart LR
    Framebuffer0["Framebuffer for image 0"]
    FramebufferI["Framebuffer for image i"]
    Color["0: shared multisampled color view (above 1x)"]
    Direct["0: swapchain view for image i (at 1x)"]
    Depth["1: shared depth view"]
    Resolve0["2: resolve view of swapchain image 0 (above 1x)"]
    ResolveI["2: resolve view of swapchain image i (above 1x)"]
    Present["Presentation uses swapchain image i"]
    Framebuffer0 --> Color
    Framebuffer0 --> Depth
    Framebuffer0 --> Resolve0
    FramebufferI --> Direct
    FramebufferI --> Color
    FramebufferI --> Depth
    FramebufferI --> ResolveI
    Color -->|"subpass resolve when rendering above 1x"| ResolveI
    Direct --> Present
    ResolveI --> Present
```

The visibility of attachment `0` in a given framebuffer is the branch selector; the remaining views are unchanged between the two configurations.

### Graphics pipeline and draw

[`Pipeline::createGraphicsPipeline`](../../app/src/main/cpp/src/zenith/graphics/pipelines/pipeline.cpp#L39-L207) creates the pipeline layout from the camera, texture, and transform descriptor layouts, supplies a vertex and fragment module with `main` entry points, and assembles fixed state. The pipeline has:

- Binding 0 holds the mesh (`sizeof(Vertex)` stride, position/color/UV). Binding 1 is the instance transform: the image transform arena read as four `vec4` attributes at offsets 0, 16, 32 and 48 with `VK_VERTEX_INPUT_RATE_INSTANCE`, so a grouped draw advances one matrix per instance while a single-object draw binds the same buffer with `instanceCount = 1` and `firstInstance` = its slot. The input assembly is **`VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST`**: every mesh submits explicit triangles, indexed (four vertices plus six indices for the demo quad, 36 for the stress cube) or expanded to six vertices when non-indexed. A strip topology would reinterpret an index sequence as one continuous strip and connect faces of a closed mesh. See [the GLSL interface](descriptors-and-shaders.md#the-shader-interface).
- Viewport and scissor equal to the stored image `extent`; no dynamic state. The viewport has positive width and height and depth range `[0, 1]`. The projection aspect uses `displayExtent`, not this image extent. See [projection and viewport mapping](transforms-and-camera.md#camera-projection-extent-and-pre-rotation) for the projection's Y sign flip and the pre-transform.
- Fill rasterization, no culling, counter-clockwise front face, no blending, depth test and write enabled, and `VK_COMPARE_OP_LESS`. Depth is cleared to `1.0`; a closer depth can pass and replace it. There is no separate translucent or post-processing pass.
- `rasterizationSamples` from `Msaa`. Sample shading is enabled only when `RendererConfig::requested.sampleShading` is set, the logical device enabled `sampleRateShading`, and the sample count is greater than 1×; the pipeline exposes the result as `IsSampleShadingEnabled()` and logs it next to the request. `minSampleShading = 1.0f`, no custom sample mask, and no alpha-to-coverage. MSAA describes multiple coverage/depth/color samples and the resolve; sample shading controls how often fragments are shaded within that coverage. The fragment shader simply samples a texture, so full sample shading is a quality choice measured later, not a requirement of the image.
- A render pass and subpass 0 in the pipeline create info. `vkCreateGraphicsPipelines` is called with a null pipeline cache. The pipeline is rebuilt with the swapchain generation, so its fixed extent and render pass match the current image extent.
- The constructor logs the device name, sample count, sample-shading state, and anisotropy state. Those four values identify the configuration for a comparison capture.

Follow one draw, assuming the resources and synchronization are valid:

1. **Fetch, transform, and assemble.** The encoder binds the mesh's vertex slice with its byte offset and, for indexed meshes, the index slice with its own offset and 16- or 32-bit type. `vkCmdDrawIndexed` takes the index count, and `vkCmdDraw` takes the vertex count of a mesh that was already expanded into whole triangles; both use `instanceCount = 1`. The vertex shader transforms each position to clip space and passes through the UV. For the demo quad the six indices form triangles `(0, 1, 2)` and `(2, 1, 3)`, sharing an edge. Vulkan clips and applies the viewport; [the worked vertex example](transforms-and-camera.md#worked-vertex-example) calculates the coordinates for vertex 0.
2. **Cover and shade.** Rasterization determines which samples of the framebuffer the triangles cover. The fragment shader uses the interpolated UV to [sample the texture](descriptors-and-shaders.md#texture-sampling). The depth test and write decide what contributes to the color attachment. Samples not overwritten by the draw retain the pass's white clear value.
3. **Resolve (above 1×) and present.** Above 1×, the subpass resolves the multisampled color to attachment 2, then the render pass leaves the result in `PRESENT_SRC_KHR`. At 1×, the draw wrote attachment 0 directly and the pass ends it in `PRESENT_SRC_KHR`; there is no resolve. The present request selects that same `i` and waits on `renderFinished[i]`; see [the frame timeline](frame-lifecycle-and-synchronization.md#one-frame-through-the-source).

```mermaid
flowchart LR
    Vertex["Interleaved Vertex data"]
    VS["Vertex shader: projection times view times model"]
    Assemble["Triangle-list primitives, clipping and viewport"]
    Raster["Sample coverage and rasterization"]
    FS["Fragment shader: sample texture"]
    Depth["Depth attachment: LESS test and depth write"]
    Color["Color output at the selected sample count"]
    Branch{"Samples greater than 1x?"}
    Resolve["Resolve to swapchain image i inside the subpass"]
    Direct["Write swapchain image i directly"]
    Layout["Final layout PRESENT_SRC_KHR"]
    Vertex --> VS --> Assemble --> Raster --> FS --> Color --> Branch
    Branch -->|"yes"| Resolve --> Layout
    Branch -->|"no"| Direct --> Layout
    Raster -.->|"fragment depth and sample coverage"| Depth
    Depth -.->|"gates color contribution; tests may be early or late"| Color
```

The diagram describes data flow, not a mandated ordering of early and late fragment tests. [`CommandEncoder::appendDraw`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L85-L119) binds the object's camera/transform sets and its texture set, and the vertex buffer before emitting the draw inside the scene's secondary. [Frame Lifecycle](frame-lifecycle-and-synchronization.md) follows the actual submit and present requests.

## Vulkan Contract

| Area | Preconditions and lifetime requirements |
| --- | --- |
| Swapchain creation and recreation | The chosen format/color space pair, image extent, image count, usage, alpha, and transform must fit the queried surface capabilities. The projection aspect must use the display extent, while the image extent describes the identity-oriented attachments. `preTransform` must be supported unless it is the current transform. `oldSwapchain` may be retired only after creation succeeds, and its resources must not be used by new submissions. A valid image index from acquire is needed before selecting its framebuffer. |
| Sample counts and resolve | The selected image formats, usages, extent, and sample count must support image creation. Color and depth sample counts must match each other and the render pass. Above 1×, the resolve source is multisampled and the target is single-sampled; at 1× there is no resolve attachment. |
| Framebuffer and render pass | Attachment order, format, sample count, and extent must match the pass, framebuffer, and pipeline. Layout transitions and memory dependencies must cover color output and both early and late fragment tests. Keeping the view alive is distinct from establishing when its image is ready to read or write. |
| Pipeline and recordings | The bound pipeline must be compatible with the render pass/subpass and descriptor interface. Fixed pipeline extent and recorded framebuffer handles are part of the setup and command dependencies. Replacing those resources requires dealing with their recorded and pending users. |
| Output | Successful rendering writes the swapchain image for `i` and ends it in the layout expected by presentation. The presentation wait semaphore coordinates when the image may be consumed, independently of the layout description. |

API reference: [VkSwapchainCreateInfoKHR](https://docs.vulkan.org/refpages/latest/refpages/source/VkSwapchainCreateInfoKHR.html), [VkSubpassDescription and resolve rules](https://docs.vulkan.org/refpages/latest/refpages/source/VkSubpassDescription.html#VUID-VkSubpassDescription-pResolveAttachments-00848), and [VkFramebufferCreateInfo](https://docs.vulkan.org/refpages/latest/refpages/source/VkFramebufferCreateInfo.html). Android pre-rotation guidance: [Vulkan pre-rotation](https://developer.android.com/games/optimize/vulkan-prerotation).

## Inferred Intent

The fixed pipeline and render pass keep the demo's recorded command stream stable. Performing resolve within the subpass above 1× makes the color/depth/resolve relationship explicit and can suit tile-based GPUs. Sharing depth and MSAA attachments saves memory compared with duplicating them per image; it introduces reuse dependencies when frames overlap, which the render-pass dependency addresses at the declared stages. At 1× the direct path avoids allocating and resolving an unused multisampled image. Selecting the highest supported sample count and full sample shading emphasizes coverage and shading quality, but the source contains no measured trade-off.

## Known Issues and Validation

- [Audit finding 6](../TECHNICAL_AUDIT.md#6-the-1-msaa-fallback-still-resolves-a-single-sampled-image) is addressed in source: the 1× branch omits the resolve attachment and checks sample counts for the actual color and depth formats, usages, and extent. Device validation is pending.
- [Audit finding 8](../TECHNICAL_AUDIT.md#8-surface-setup-assumes-dimensions-and-transforms-that-may-not-apply) is addressed in source for capabilities, variable extent, and pre-rotation. The first device run of the pre-rotation path produced stretched geometry; the projection was using the identity-oriented image extent for its aspect. The source now uses the display extent, and revalidation is pending. The frame loop now recreates the swapchain in place when present fences are available; device validation of orientation, extent, and the persistent `VK_SUBOPTIMAL_KHR` is pending. See [frame result handling](frame-lifecycle-and-synchronization.md#frame-result-handling-and-swapchain-recreation).
- The [mobile GPU hypotheses](../TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) require device checks for shared attachment overlap, tile stores, sample shading cost, and the 1× path. The source-level `STORE` on multisampled color and the memory flags alone do not quantify bandwidth or prove a hazard.
- `VK_SUBOPTIMAL_KHR` can persist even after recreation; the loop caps repeated suboptimal recreations at three and then keeps rendering with the current chain. Compare the logged window/display/image extents and `preTransform` against the surface's current transform on the device that reported the warning.

## Future Considerations

The wrapper boundaries support local alternatives: provide dynamic viewport state instead of one pipeline per extent, compare 1× and MSAA paths under identical scenes, or treat extent-dependent resources as a group during recreation. Comparing sample shading levels or transient attachment store behavior requires holding the rest of the scene and resolution constant to isolate the GPU cost. None of these alternatives is shown as part of the current pipeline.
