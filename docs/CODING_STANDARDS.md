# ZenithVK C++ Coding Standards

These standards apply to first-party C++ code. Required conventions govern new and modified code; engineering recommendations depend on the subsystem, ownership, and cost of the change. Preserve established spelling and formatting in surrounding code where the repository varies.

## Required conventions

### Names, formatting, and files

- Target standard C++26 with compiler extensions disabled, as configured in [CMakeLists.txt](../app/src/main/cpp/CMakeLists.txt#L5-L10).
- Use PascalCase for types (`DepthBuffer`, `PipelineConfigInfo`), lowerCamelCase for operations, parameters, and locals (`recordCommands`, `imageCount`), and `m_` followed by lowerCamelCase for private state (`m_vulkanDevice`). Keep data fields such as `imageCount` and `dirty` unprefixed. Follow existing accessor families such as `Get...` and `Set...`; preserve API and ABI names, including JNI exports.
- Use upper snake case for named configuration constants, as in `FRAME_WAIT_TIMEOUT_NS`. Keep existing type aliases such as `u32` and `EntityID` where the surrounding code uses them. Follow the component's namespace: `Scene`, for example, is in `ZenithVK::Graphics` even though it lives under `core/components`.
- Indent with four spaces and put opening braces on the same line. In new files, write pointer and reference declarations like `Device* device` and `const Vertex& vertex`. Match nearby code where spacing varies, and keep unrelated formatting out of a change.
- Use `#pragma once` in new headers and include a translation unit's own header first when it has one. Keep declarations and short accessors in headers and non-template resource setup and teardown in the matching source file. Use forward declarations where sufficient and include the headers needed by new code directly. See [renderer.h](../app/src/main/cpp/src/zenith/graphics/renderer.h) for the declaration layout. Register new native translation units in `ZENITH_SOURCES` in [CMakeLists.txt](../app/src/main/cpp/CMakeLists.txt).
- Write names and comments in English. Use short comments to explain non-obvious contracts such as shader bindings, ownership, and synchronization. For example, [transform.h](../app/src/main/cpp/src/zenith/core/components/transform.h#L13-L17) records the shader set and binding for `ObjectTransform`.

### Architecture and ownership

- Preserve the active JNI → `Engine` → `Application` → `Renderer` → `Scene`/`Renderable` path and the existing subsystem boundaries unless the developer approves a change. Extend concrete wrappers and compose them at the existing owner. Treat alternative or experimental paths as local implementations; adopting one as the default requires an architectural decision.
- Use `std::unique_ptr` for exclusive dynamically allocated ownership. Use pointers or references for borrowed contexts such as `Device` and `Swapchain`, and keep the owner alive for the duration of the borrow. Make ownership transfers explicit, as in `m_scene->addObject({"cube", std::move(object)});` in [renderer.cpp](../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L126-L135).
- Pair resource acquisition with cleanup, including when a later step fails during construction. Make copy and move behavior explicit for owners of raw Vulkan handles. Stop and join the render thread before tearing down the objects it uses. Wait for the relevant GPU work before destroying the resources it uses.

### Vulkan contracts

- Use the existing `Driver` and typed `PFN_vk*` dispatch. Resolve entry points at the appropriate scope and verify required entry points before calling them. Value-initialize Vulkan structs, set `sType` where required, and keep flags, layouts, and bindings explicit. [Sampler2D::createTextureSampler](../app/src/main/cpp/src/zenith/graphics/textures/sampler2d.cpp#L20-L48) illustrates this setup style.
- Check `VkResult` where the outcome is handled, and use returned handles or indices only when the result makes them valid. Use `Util::CHECK_VK_RESULT` for operations where a non-success result is fatal; handle recoverable acquire and present outcomes in the swapchain flow. Check device requirements and descriptor pool capacity when changing resource creation. Keep C++ exceptions from escaping JNI entry points.
- Keep frame slots, swapchain image indices, and presentation completion distinct. Write mapped data before submitting work that reads it, and wait for prior use before overwriting it. Track presentation semaphore reuse separately from graphics submission completion. When changing buffer layouts or descriptor bindings, keep the C++ definitions, pipeline layout, and shaders in sync.

## Context-dependent engineering recommendations

### Modern C++

- Adopt modern language and library features, including C++26 features new to this repository, when they clarify a contract, simplify ownership or control flow, or improve performance. Check support in both the compiler and standard library of the pinned Android NDK.
- Use `auto` where the initializer makes the type clear or the exact type is incidental, such as iterators and lambdas. Keep types explicit at Vulkan and JNI boundaries and where width or conversion matters.
- Use templates, concepts, and `constexpr` when they express a real compile-time contract. Explicit instantiation in the `.cpp`, as in [Scene](../app/src/main/cpp/src/zenith/core/components/scene.cpp#L293-L340), is an option when the supported type set is deliberately closed. Keep the abstraction proportional to the problem.

### Android rendering performance

- Reuse recorded command buffers when their recorded inputs remain valid; re-record when those inputs change. Preserve the distinction between resources indexed by frame slot and those indexed by swapchain image when extending command recording or uniform buffers.
- Use staging with device-local resources and persistent mapping for frequently updated uniforms where those choices suit the workload. Consider batching uploads when synchronous one-shot transfers become costly. Prefer waits tied to the resource being reused over device-wide waits in the frame loop.
- Choose present mode, MSAA sample count, and sample shading based on device support and the quality, latency, bandwidth, and GPU cost of the change. Treat the current settings as configuration choices. For renderer changes, explain the expected performance effects and give the developer focused steps to verify them manually in Android Studio.
