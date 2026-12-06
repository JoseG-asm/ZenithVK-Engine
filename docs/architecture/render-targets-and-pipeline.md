# Swapchain, Render Targets, and Graphics Pipeline

[Index](../README.md) · Previous: [Engine Lifetime and Resource Ownership](engine-lifecycle-and-ownership.md) · Next: [Frame Lifecycle and CPU/GPU Synchronization](frame-lifecycle-and-synchronization.md)

The swapchain supplies the images Android can present. The renderer does not draw the multisampled color output directly into those single-sampled images: it draws into a separate color attachment, uses a depth attachment, and resolves color into the acquired image inside the render pass. This chapter describes how those objects are created and how the fixed graphics pipeline uses them.

## As Implemented

### Swapchain selection

[`Renderer::Renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L65-L94) reads the native window dimensions and constructs a `customExtent`, but passes `nullptr` for that argument when constructing `Swapchain`. The active path thus uses the surface-derived extent, not the calculated `customExtent`.

[`Swapchain::createSwapchain`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L64-L218) makes these decisions:

1. Query surface capabilities, formats, and present modes. Capabilities describe what the WSI can accept, including image count limits, extent limits, transforms, and composite alpha modes. These queries are tied to the selected physical device and surface, not just the device in isolation.
2. Prefer `VK_FORMAT_B8G8R8A8_SRGB` with `VK_COLOR_SPACE_SRGB_NONLINEAR_KHR`; otherwise choose `formats[0]`. Prefer `VK_PRESENT_MODE_MAILBOX_KHR`; fall back to `VK_PRESENT_MODE_FIFO_KHR`. FIFO queues requests in order; mailbox allows an older pending request to be replaced by a newer one. Graphics submissions and displayed frames can therefore have different rates.
3. Use `currentExtent` when it is fixed. In the variable-extent branch the code takes `surfaceWindowExtent` from that same value and clamps it; it does not use the calculated native window dimensions. The current source thus clamps a sentinel when this branch is selected. If a non-null custom extent were passed, it would change `createInfo.imageExtent` without changing the later stored `chosenExtent`.
4. Request one more image than the minimum, bounded by `maxImageCount` when the maximum is nonzero. After `vkCreateSwapchainKHR`, call `vkGetSwapchainImagesKHR` and use the returned count as `SwapchainDetails::imageCount`. The request and actual count are different quantities. For example, a minimum of two and an unbounded maximum yield a request for three images, but the engine bases its arrays, including [presentation wait semaphores](frame-lifecycle-and-synchronization.md#resource-indexing), on the returned count `N`. Neither quantity sets `MAX_FRAMES_IN_FLIGHT`.
5. Use concurrent sharing if the graphics and present queue families differ, otherwise use exclusive sharing. Choose the first supported composite alpha candidate from the list; select identity for `preTransform` without testing it against the supported transforms. Set `oldSwapchain = VK_NULL_HANDLE`. This is the initial creation path; there is no connected recreation path.

Source: [swapchain.cpp, requested image count](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L141-L145).

```cpp
uint32_t imageCount = m_swapchain_info.capabilities.minImageCount + 1;
if (m_swapchain_info.capabilities.maxImageCount > 0 &&
    imageCount > m_swapchain_info.capabilities.maxImageCount) {
    imageCount = m_swapchain_info.capabilities.maxImageCount;
}
```

Source: [swapchain.cpp, retrieve the actual swapchain images](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L206-L218).

```cpp
uint32_t actualImageCount = 0;
VkResult r = m_getSwapchainImagesKHR(m_vulkanDevice->GetDevice(), m_vulkanSwapChain,
                                     &actualImageCount, nullptr);

m_swapChainImages.resize(actualImageCount);
r = m_getSwapchainImagesKHR(m_vulkanDevice->GetDevice(), m_vulkanSwapChain, &actualImageCount,
                            m_swapChainImages.data());

// fill details of swapchain crated
m_swapchain_details.imageCount = actualImageCount;
m_swapchain_details.extent = chosenExtent;
m_swapchain_details.format = chosenFormat;
m_swapchain_details.present_mode = chosenPresent;
```

The retrieval calls have a count query followed by a fill call. This path does not check `r`; the rest of the renderer assumes that the resulting image list and metadata are valid. [`createImageViews`](../../app/src/main/cpp/src/zenith/graphics/renderpass/swapchain.cpp#L222-L241) creates a 2D color view for each swapchain image. The view describes how the image is used by graphics; it is not a copy of the image. The swapchain supplies the `VkImage` handles, while the wrapper owns the views it creates.

```mermaid
flowchart TD
    Surface["Android Vulkan surface and physical device"]
    Capabilities["Query capabilities, formats and present modes"]
    Select["Choose format, extent, image count, sharing and present mode"]
    Create["vkCreateSwapchainKHR with oldSwapchain null"]
    Enumerate["vkGetSwapchainImagesKHR returns actual image count N"]
    Views["Create one color view for each image"]
    Shared["Create shared MSAA color and depth targets"]
    Pass["Create Renderpass"]
    FB["Create one framebuffer per swapchain image"]
    Surface --> Capabilities --> Select --> Create --> Enumerate --> Views
    Views --> Shared --> Pass --> FB
```

### Depth, multisampling, and the attachment graph

[`Msaa::createColorImageMsaa`](../../app/src/main/cpp/src/zenith/graphics/antialiasing/msaa.cpp#L24-L61) intersects `framebufferColorSampleCounts` and `framebufferDepthSampleCounts`. It searches from 64× to 2× and otherwise selects 1×. It creates the color image with the selected count, swapchain format, optimal tiling, `TRANSIENT_ATTACHMENT | COLOR_ATTACHMENT` usage, and device-local memory. [`DepthBuffer::createDepthResources`](../../app/src/main/cpp/src/zenith/graphics/buffers/depthbuffer.cpp#L28-L74) tries `D32_SFLOAT`, `D32_SFLOAT_S8_UINT`, then `D24_UNORM_S8_UINT` for optimal-tiling depth attachment support. It uses the **same** sample count, creates a depth view, and records a one-shot `UNDEFINED` → `DEPTH_STENCIL_ATTACHMENT_OPTIMAL` transition through the command buffer wrapper. These are separate attachments; MSAA determines how many samples they hold per pixel, while depth determines which covered samples may contribute.

[`Renderpass::createRenderPass`](../../app/src/main/cpp/src/zenith/graphics/renderpass/renderpass.cpp#L21-L90) declares a single graphics subpass:

| Attachment index | View in framebuffer `i` | Samples | Load / store | Initial → subpass → final layout |
| --- | --- | --- | --- | --- |
| `0` | Shared MSAA color view | Selected MSAA count | `CLEAR` / `STORE` | `UNDEFINED` → `COLOR_ATTACHMENT_OPTIMAL` → `COLOR_ATTACHMENT_OPTIMAL` |
| `1` | Shared depth view | Same as color | `CLEAR` / `DONT_CARE` for depth | `UNDEFINED` → `DEPTH_STENCIL_ATTACHMENT_OPTIMAL` → `DEPTH_STENCIL_ATTACHMENT_OPTIMAL` |
| `2` | Swapchain color view `i`, the resolve target | `VK_SAMPLE_COUNT_1_BIT` | `DONT_CARE` / `STORE` | `UNDEFINED` → `COLOR_ATTACHMENT_OPTIMAL` → `PRESENT_SRC_KHR` |

[`Framebuffer::createFramebuffers`](../../app/src/main/cpp/src/zenith/graphics/renderpass/framebuffer.cpp#L26-L49) selects exactly those views in that order. Each framebuffer changes the resolve view with `i`; it refers to the **same two** color/depth attachments for the multisampled work. The render pass describes how the attachments are used; the framebuffer identifies the specific views and dimensions used for that instance. The primary command buffer chooses `framebuffer[i]` and supplies white color and depth `1.0` with stencil `0` as the two clear entries. The pass clears attachments 0 and 1 and uses `DONT_CARE` for stencil load/store. Declaring the initial layouts `UNDEFINED` allows old contents to be discarded; the pass does not preserve the depth contents or depend on its one-shot setup layout as its initial layout. See [primary recording](command-buffers.md#primary-recording).

Source: [renderpass.cpp, subpass and external dependency](../../app/src/main/cpp/src/zenith/graphics/renderpass/renderpass.cpp#L65-L78).

```cpp
VkSubpassDescription subpass{};
subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
subpass.colorAttachmentCount = 1;
subpass.pResolveAttachments = &colorAttachmentResolveRef;
subpass.pColorAttachments = &colorAttachmentRef;
subpass.pDepthStencilAttachment = &depthAttachmentRef;

VkSubpassDependency dependency = {};
dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
dependency.dstSubpass = 0;
dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
```

`srcSubpass = VK_SUBPASS_EXTERNAL` gives the dependency a source outside this render pass. Stage masks identify portions of work involved in execution ordering; access masks identify the memory accesses in scope. Neither the declaration of attachment layouts nor the fact that submissions use a shared graphics queue proves that every shared attachment use is correctly ordered. The [audit's attachment-sharing hypothesis](../TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) identifies the scopes that need validation with overlapping frames.

```mermaid
flowchart LR
    Framebuffer0["Framebuffer for image 0"]
    FramebufferI["Framebuffer for image i"]
    Color["0: shared multisampled color view"]
    Depth["1: shared depth view"]
    Resolve0["2: resolve view of swapchain image 0"]
    ResolveI["2: resolve view of swapchain image i"]
    Present["Presentation uses the resolved swapchain image"]
    Framebuffer0 --> Color
    Framebuffer0 --> Depth
    Framebuffer0 --> Resolve0
    FramebufferI --> Color
    FramebufferI --> Depth
    FramebufferI --> ResolveI
    Color -->|"subpass resolve when rendering to image i"| ResolveI
    ResolveI --> Present
```

### Graphics pipeline and draw

[`Pipeline::createGraphicsPipeline`](../../app/src/main/cpp/src/zenith/graphics/pipelines/pipeline.cpp#L37-L203) creates the pipeline layout from the camera, texture, and transform descriptor layouts, supplies a vertex and fragment module with `main` entry points, and assembles fixed state. The pipeline has:

- One vertex binding (`sizeof(Vertex)` stride) and three attributes: position, color, and UV. The demo is a non-indexed **triangle strip** of four vertices. See [the GLSL interface](descriptors-and-shaders.md#the-shader-interface).
- Viewport and scissor equal to the stored swapchain extent; no dynamic state. The viewport has positive width and height and depth range `[0, 1]`. See [projection and viewport mapping](transforms-and-camera.md#camera-projection) for the projection's Y sign flip.
- Fill rasterization, no culling, counter-clockwise front face, no blending, depth test and write enabled, and `VK_COMPARE_OP_LESS`. Depth is cleared to `1.0`; a closer depth can pass and replace it. There is no separate translucent or post-processing pass.
- Rasterization samples from `Msaa`, sample shading enabled and `minSampleShading = 1.0f`, no custom sample mask or alpha-to-coverage. MSAA describes multiple coverage/depth/color samples and the resolve; sample shading controls how often fragments are shaded within that coverage. ZenithVK requests full sample shading even though the fragment shader simply samples a texture.
- A render pass and subpass 0 in the pipeline create info. `vkCreateGraphicsPipelines` is called with a null pipeline cache. Resize or a format change can affect both pipeline compatibility and the fixed extent baked into the state.

Follow one draw, assuming the resources and synchronization are valid:

1. **Fetch, transform, and assemble.** The `vkCmdDraw` recorded by the encoder takes `vertexCount = 4`, `instanceCount = 1`, and zero for `firstVertex` and `firstInstance`. The vertex shader transforms each position to clip space and passes through the UV. The strip forms triangles `(0, 1, 2)` and `(2, 1, 3)`, sharing an edge. Vulkan clips and applies the viewport; [the worked vertex example](transforms-and-camera.md#worked-vertex-example) calculates the coordinates for vertex 0.
2. **Cover and shade.** Rasterization determines which samples of the framebuffer the triangles cover. The fragment shader uses the interpolated UV to [sample the texture](descriptors-and-shaders.md#texture-sampling). The depth test and write decide what contributes to the multisampled color attachment. Samples not overwritten by the draw retain the pass's white clear value.
3. **Resolve and present.** The subpass resolves the multisampled color to attachment 2, then the render pass leaves the result in `PRESENT_SRC_KHR`. The present request selects that same `i` and waits on `renderFinished[i]`; see [the frame timeline](frame-lifecycle-and-synchronization.md#one-frame-through-the-source).

```mermaid
flowchart LR
    Vertex["Interleaved Vertex data"]
    VS["Vertex shader: projection times view times model"]
    Assemble["Triangle-strip primitives, clipping and viewport"]
    Raster["Sample coverage and rasterization"]
    FS["Fragment shader: sample texture"]
    Depth["Depth attachment: LESS test and depth write"]
    Color["Multisampled color output"]
    Resolve["Resolve to swapchain image i inside the subpass"]
    Layout["Final layout PRESENT_SRC_KHR"]
    Vertex --> VS --> Assemble --> Raster --> FS --> Color --> Resolve --> Layout
    Raster -.->|"fragment depth and sample coverage"| Depth
    Depth -.->|"gates color contribution; tests may be early or late"| Color
```

The diagram describes data flow, not a mandated ordering of early and late fragment tests. [`CommandEncoder::recordCommands`](../../app/src/main/cpp/src/zenith/core/components/command_encoder.cpp#L85-L126) binds the pipeline, sets, and vertex buffer before emitting the draw inside a secondary. [Frame Lifecycle](frame-lifecycle-and-synchronization.md) follows the actual submit and present requests.

## Vulkan Contract

| Area | Preconditions and lifetime requirements |
| --- | --- |
| Swapchain creation | The chosen format/color space pair, extent, image count, usage, alpha, and transform must fit the queried surface capabilities. A format list must exist before selecting from it. A valid image index from acquire is needed before selecting its framebuffer. |
| Sample counts and resolve | The selected image formats, usages, extent, and sample count must support the image creation. Color and depth sample counts for this pipeline must match the rendering configuration. An active color resolve uses a multisampled source and a single-sampled target. |
| Framebuffer and render pass | Attachment order, format, sample count, and extent must match the pass and framebuffer. Layout transitions and memory dependencies must cover the relevant work. Keeping the view alive is distinct from establishing when its image is ready to read or write. |
| Pipeline and recordings | The bound pipeline must be compatible with the render pass/subpass and descriptor interface. Fixed pipeline extent and recorded framebuffer handles are part of the setup and command dependencies. Replacing those resources requires dealing with their recorded and pending users. |
| Output | Successful rendering writes the resolved image for `i` and ends it in the layout expected by presentation. The presentation wait semaphore coordinates when the image may be consumed, independently of the layout description. |

API reference: [VkSwapchainCreateInfoKHR](https://docs.vulkan.org/refpages/latest/refpages/source/VkSwapchainCreateInfoKHR.html), [VkSubpassDescription and resolve rules](https://docs.vulkan.org/refpages/latest/refpages/source/VkSubpassDescription.html#VUID-VkSubpassDescription-pResolveAttachments-00848), and [VkFramebufferCreateInfo](https://docs.vulkan.org/refpages/latest/refpages/source/VkFramebufferCreateInfo.html).

## Inferred Intent

The fixed pipeline and render pass keep the demo's recorded command stream stable. Performing resolve within the subpass makes the color/depth/resolve relationship explicit and can suit tile-based GPUs. Sharing depth and MSAA attachments saves memory compared with duplicating them per image; it introduces reuse dependencies when frames overlap. Selecting the highest sample count and full sample shading emphasizes coverage and shading quality, but there is no measured quality/performance trade-off in the source.

## Known Issues and Validation

- [Audit finding 6](../TECHNICAL_AUDIT.md#6-the-1-msaa-fallback-still-resolves-a-single-sampled-image) covers the 1× branch still requesting resolve and the format/usage-specific sample count checks. The normal multisampled path and the fallback are not interchangeable.
- [Audit finding 8](../TECHNICAL_AUDIT.md#8-surface-setup-assumes-dimensions-and-transforms-that-may-not-apply) covers empty or failed queries, the variable-extent branch, and the transform assumption. The frame loop now stops on an out-of-date swapchain or lost surface; [in-place recreation](../TECHNICAL_AUDIT.md#4-acquire-submit-and-present-lack-failure-propagation-and-recovery) remains pending. See [frame result handling](frame-lifecycle-and-synchronization.md#frame-result-handling).
- The [mobile GPU hypotheses](../TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) require device checks for shared attachment overlap, tile stores, and sample shading cost. The source-level `STORE` on multisampled color and the memory flags alone do not quantify bandwidth or prove a hazard.

## Future Considerations

The wrapper boundaries support local alternatives: validate the format/usage/sample combination, provide a rendering configuration with no resolve when appropriate, or treat extent-dependent resources as a group during recreation. Comparing sample shading levels or transient attachment store behavior requires holding the rest of the scene and resolution constant to isolate the GPU cost. None of these alternatives are shown as part of the current pipeline.
