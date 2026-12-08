# Scene, Renderables, and Entities

[Index](../README.md) · Previous: [Vulkan Memory, Staging, and Uploads](memory-and-uploads.md) · Next: [Transformations, Camera, and Projection](transforms-and-camera.md)

`Scene` is both the coordinator for the frame and the owner of its content. It contains two ways of organizing that content. The active demo stores complete `Renderable` objects by string tag. The entity path stores components by entity ID in separate typed managers. Both paths are visited by the current frame: each complete entity with an encoder contributes a secondary draw. The demo still builds and draws one `Renderable` and creates no entities.

## As Implemented

### What Scene owns

[`Scene::Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L36-L140) borrows `Pipeline`, `DescriptorSet`, `Swapchain`, `Device`, and `CommandBuffer` from the renderer. It owns:

- `m_renderablesMap`, an `unordered_map` from string tag to `unique_ptr<Renderable>`, and a scratch list of secondary command buffer handles for the current image.
- An `Entity` ID generator, the list of entity IDs, an optional default camera ID, and six `ComponentManager<T>` instances for `Transform`, `Sampler2D`, `TextureLoader`, `MeshManager`, `Camera`, and `CommandEncoder`. The managers are constructed even though the demo does not add entities.
- One acquire semaphore and one initially signaled fence per graphics slot, one initially signaled fence used only to drain an abandoned acquire, one render-finished semaphore per actual swapchain image, one present-retirement fence per image when present fences are available, and the last outstanding image association per slot. [Frame Lifecycle](frame-lifecycle-and-synchronization.md#resource-indexing) documents how those handles are used.

[`Scene::~Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L142-L175) clears the active renderables and destroys the synchronization objects; its owned members are then destroyed. [`destroyFrameSynchronization`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L147-L175) retires any still-pending present fence before destroying it, then destroys present fences, per-image render-finished semaphores, slot semaphores and fences, and the drain fence. This fallback exists for construction failures; normal teardown relies on the renderer's [shutdown ordering](engine-lifecycle-and-ownership.md#teardown), and the device, pool, and borrowed contexts must still exist during these destructors.

```mermaid
classDiagram
    class Scene {
        addObject()
        removeObject()
        GetObject()
        newEntity()
        removeEntity()
        addComponent()
        GetComponent()
        drawScene()
        prepareDraws()
        waitForPresentation()
        -preparePresentFence()
        -abortAcquiredFrame()
    }
    class Renderable {
        prepareDraw()
        recordCommands()
        update()
        SetTransform()
        GetSecondaryCommandBuffer()
        GetTransform()
    }
    class Entity {
        createEntity()
    }
    class ComponentManager {
        add()
        remove()
        has()
        Get()
    }
    class Transform
    class Camera
    class MeshManager
    class Sampler2D
    class TextureLoader
    class CommandEncoder
    Scene *-- Renderable : owns by tag
    Scene *-- Entity : owns ID generator
    Scene *-- ComponentManager : owns a manager per concrete type
    Renderable *-- Transform : owns
    Renderable *-- Camera : owns
    Renderable *-- MeshManager : owns
    Renderable *-- Sampler2D : owns
    Renderable *-- TextureLoader : owns
    Renderable *-- CommandEncoder : owns
    CommandEncoder ..> MeshManager : borrows
    CommandEncoder ..> TextureLoader : borrows
    TextureLoader ..> Sampler2D : borrows
```

### The active Renderable path

In [`Renderer::createSwapchainResources`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L95-L99), after creating `Scene`, the renderer constructs one `Renderable` with the path for `statue.jpg` and passes it to `addObject` under the tag `"cube"`. Its name is not a primitive type: [the vertex data](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L20-L25) contain four positions at `z = 0`, with `x` and `y` each at `±0.5`. The renderer draws a textured quad as a triangle strip.

Walk through [`Renderable::Renderable`](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L27-L37):

1. Own a `Sampler2D`, then construct `TextureLoader` with a borrow of that sampler. The loader uploads `statue.jpg` and writes a texture descriptor set. That image and sampler must remain valid for the draw using that set.
2. Own a `Transform`, which creates its per-image model UBOs and its own transform set batch. The transform supplies position, rotation, and scale and computes the model matrix on demand.
3. Own a `MeshManager` using the hard-coded vertices. It copies them to its CPU vector and creates and uploads a device vertex buffer. `VertexBuffer` borrows that CPU vector from `MeshManager`. See [vertex upload](memory-and-uploads.md#vertex-upload).
4. Own a `Camera`, which creates its own camera UBOs and set batch. The camera's fixed eye position is supplied when `prepareDraw` updates the buffer.
5. Own a `CommandEncoder` that borrows the pipeline, command allocator, swapchain, and device. It allocates secondaries for the swapchain images and records or reuses an image's draw through `prepareDraw`.

| Part | Responsibility in the active draw | Important interaction |
| --- | --- | --- |
| `Transform` | Store position, rotation, and scale and provide model matrix and UBO. | The encoder writes the model for image `i`; set 2 selects this transform's buffer. |
| `Camera` | Own camera UBO storage. | The encoder supplies the position; view, projection, Y flip, and `clipTransform` are produced in `UniformBuffer`. There is no entity-selected active camera on this path. |
| `MeshManager` | Own CPU vertex data and the `VertexBuffer` wrapper. | `CommandEncoder` borrows the mesh and uses the device buffer and CPU vertex count. |
| `Sampler2D` and `TextureLoader` | Define sampling, upload decoded texels, and supply the texture set. | The loader owns the image and view but borrows the sampler; the pool supplies the texture set. |
| `CommandEncoder` | Write per-object UBOs, record, and cache the per-image draw. | Borrows mesh, texture, camera, and transform through `DrawResources`. Its secondaries become references in the primary. |

Source: [scene.cpp, moving the renderable into the tag map](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L537-L543).

```cpp
void ZenithVK::Graphics::Scene::addObject(
        std::pair<std::string, std::unique_ptr<Renderable>> renderable) {
    if (!renderable.second) throw std::invalid_argument("Cannot add a null renderable");
    if (m_renderablesMap.contains(renderable.first)) waitForDraws();
    m_commandBuffers->invalidatePrimaries();
    m_renderablesMap.insert_or_assign(std::move(renderable.first), std::move(renderable.second));
}
```

The assignment transfers the `unique_ptr` to `Scene`. Replacing an existing tag waits for every tracked submission before destroying the previous object, then invalidates the recorded primaries. `GetObject` returns a borrow or `nullptr` when the tag is absent; it no longer inserts an empty entry. Both facts matter because a recorded primary still refers to the old secondary until invalidation.

[`Renderable::~Renderable`](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L40) uses member destruction: the encoder frees its secondaries through the command pool, and the camera, transform, texture, mesh, and sampler release their Vulkan resources with the descriptors and buffers they own. The component destructors free their descriptor sets back to the pool. On normal shutdown the renderer has already joined the render thread and confirmed device and presentation completion before the map is cleared.

```mermaid
sequenceDiagram
    participant R as Renderer initialization
    participant S as Scene
    participant O as Renderable
    participant D as Texture, transform, mesh and camera
    participant E as CommandEncoder
    R->>S: create Scene with borrowed contexts and synchronization by slot and image
    R->>O: make_unique Renderable for statue.jpg
    O->>D: create sampler and texture, then transform, mesh and camera
    O->>E: create encoder borrowing pipeline and allocator
    E->>E: allocate secondary buffers by swapchain image
    R->>S: addObject with tag cube and move ownership
    Note over S,E: UBO writes and recording happen later for the acquired image.
```

### Scene participation in the frame

After acquiring image `i`, waiting for any tracked prior reader, and preparing the present fence, [`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L334-L432) invokes the renderer's callback, which borrows `"cube"` and advances its rotation. [`Scene::prepareDraws`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L604-L624) then builds the secondary list:

1. For every `Renderable` in the tag map, call `object->prepareDraw(i)`. This writes that object's camera and transform UBOs for `i` and records or reuses its secondary.
2. For every entity ID, look up the entity's encoder. If it is absent, skip it. Resolve the camera with `cameraFor(id)`: the entity's own camera when present, otherwise the default camera. Require a texture, transform, and mesh as well; a missing dependency logs a warning and skips only that draw.
3. Append each returned secondary handle to `m_secondaryBuffersPerFrame`. The primary executes that list inside the render pass.

The scene submits the primary after a successful fence reset and presents using `renderFinished[i]`. See [Frame Lifecycle](frame-lifecycle-and-synchronization.md#one-frame-through-the-source) for why the uniform write and present semaphore each use a separate completion guarantee.

During normal startup the scene and resources are assembled before the render thread starts. The loop owns the normal frame mutations. Scene operations that change ownership (`addObject`, `removeObject`, `addComponent`, `removeEntity`, `SetTransform`) wait for submitted work before freeing or invalidating resources, but there is still no general concurrent editing protocol for another thread.

### The entity path

[`Entity::createEntity`](../../app/src/main/cpp/src/zenith/core/components/entity.cpp#L3-L5) returns `next++`; it is an ID generator, not a base class representing an object hierarchy. `Scene::newEntity()` appends the ID to `m_entities`. `ComponentManager<T>` is a typed `unordered_map<EntityID, unique_ptr<T>>`: `add` transfers ownership or replaces the prior entry, `remove` erases and destroys, `has` checks membership, and `Get` returns a borrowed pointer or null for a missing match. A borrow cannot remain valid after its owner has replaced or erased the component. There is no generation or coordinated entity-removal mechanism beyond the `Scene` helper.

Source: [scene.cpp, `newEntity`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L178-L184).

```cpp
EntityID ZenithVK::Graphics::Scene::newEntity() {
    auto id = m_entityManager->createEntity();

    // emplace back to scene entities
    m_entities.push_back(id);
    return id;
}
```

Source: [component_manager.h, ownership and lookup](../../app/src/main/cpp/src/zenith/core/components/component_manager.h#L17-L35).

```cpp
void add(EntityID e, std::unique_ptr<T> c) {
    data[e] = std::move(c);
}

void remove(EntityID e) {
    data.erase(e);
}

bool has(EntityID e) const {
    return data.find(e) != data.end();
}

T* Get(EntityID e) {
    auto it_component = data.find(e);

    if(it_component == data.end()) return nullptr;

    return it_component->second.get();
}
```

[`Scene::addComponent<T>` and `GetComponent<T>`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L187-L332) dispatch to those managers through `if constexpr` branches. The supported types are explicit; the definitions are in `scene.cpp` and the explicit instantiations define the compiled API surface. This is a small typed storage mechanism, not automatic discovery of arbitrary components or systems.

| Branch of `addComponent<T>` | What the code actually does |
| --- | --- |
| `Transform` or `Camera` | Rejects an ID that does not belong to the scene, waits for submitted work if replacing an existing component, invalidates entity draws, then constructs the same GPU-backed class used by `Renderable`, including its UBO allocation and own set batch. A camera becomes the default when none exists. |
| `Sampler2D` | Waits and invalidates on replacement, creates the sampler, and rebinds any texture already attached to the entity so it uses the new sampler. |
| `TextureLoader` | Requires the entity's sampler and a non-empty string path. Resolves the path against `m_assetDirectory`, then constructs the loader. A missing sampler or path throws. |
| `MeshManager` | Uses the supplied vertex vector when present; otherwise accepts an empty string and constructs the same demo vertices as the default. A non-empty string without vertices throws. |
| `CommandEncoder` | Requires the entity or default camera, a transform, and a mesh; otherwise throws. Creates a sampler and a texture from `dummy.jpg` when missing, adds the encoder, and removes those temporary components if construction throws. |
| Replacement in general | Waits for tracked submissions, invalidates primaries and every entity encoder, then constructs the new component. A throwing constructor can leave the old component in place. |

The camera lookup uses [`Scene::cameraFor`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L559-L562): the entity's camera if it has one, otherwise `m_defaultCamera`. This is how an entity with a transform, mesh, texture, and encoder but no local camera can draw through the scene default.

[`Scene::removeEntity`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L580-L602) waits for submitted work, invalidates the affected recordings, removes the encoder first and then texture, sampler, mesh, transform, and camera, and erases the ID. If the removed entity owned the default camera, the scene selects the first remaining entity that has one, or clears the default. Removal is therefore safe with respect to recorded secondaries, provided the wait could confirm completion.

```mermaid
flowchart TB
    subgraph Active["Active Renderable path"]
        CreateObject["Renderer constructs cube Renderable"]
        TagMap["Scene takes ownership in m_renderablesMap"]
        Prepare["prepareDraw(i) writes per-object UBOs and records secondaries"]
        DrawList["drawScene submits primaries and presents"]
        CreateObject --> TagMap --> Prepare --> DrawList
    end
    subgraph EntityPath["Entity path"]
        ID["newEntity appends a generated ID"]
        Components["addComponent stores instances in six typed managers"]
        Encoder["CommandEncoder requires camera, transform and mesh"]
        Visit["prepareDraws visits complete entities; default camera allowed"]
        ID --> Components --> Encoder --> Visit
    end
    Visit --> DrawList
```

### Presentation confirmation

[`Scene::waitForPresentation`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L475-L481) visits every present fence marked pending and waits with a two-second budget per fence. Device loss counts as retirement. The renderer calls it before destroying a swapchain generation; a false result makes teardown abandon the generation instead of destroying it. This function is separate from `vkDeviceWaitIdle`, which does not prove that the presentation engine released a semaphore or the swapchain.

## Vulkan Contract

The scene need not be a particular ECS to satisfy Vulkan. What matters is that the resources selected by each draw are valid and remain alive until use completes.

- **Before collecting a draw:** the active map must contain usable objects; the encoder's borrowed mesh, texture, camera, and transform, the required descriptor sets, the pipeline, and the per-image command allocations must be valid. A constructed entry or an ID alone is not enough. The entity visitor skips incomplete compositions instead of dereferencing missing components.
- **After changing an object or component:** replacement cannot free GPU-visible resources or a referenced secondary while they are pending. The scene waits on tracked slot fences and invalidates the affected primaries and secondaries before freeing. See [command cache dependencies](command-buffers.md#what-gets-cached-and-when-it-is-invalidated).
- **For an entity composition:** a lookup may be missing, and pointers from the managers are borrowed. Preserve the sampler for any associated texture and the mesh/texture for encoders using them. `addComponent<CommandEncoder>` validates the camera/transform/mesh dependency, and `prepareDraws` validates the full set before recording.
- **Across threads:** the current normal path builds before launch and mutates from the render thread. To accept changes from another thread, both C++ state and Vulkan host access must be synchronized, and resource reclamation must account for device completion. A map insertion and `unique_ptr` move alone provide no such guarantee.

## Inferred Intent

`Renderable` makes the demo's ownership graph concrete: one object can assemble everything needed to draw, and teardown has a clear owner. The typed storage allows different compositions without requiring one class hierarchy per object type, and reuses the same `Transform`, `Camera`, `MeshManager`, and encoder implementations. Both paths now feed the frame through `prepareDraws`, and per-component descriptor sets let each object bind its own matrices. The trade-off is that the demo still exercises only the `Renderable` path at runtime.

## Known Issues and Validation

- [Audit finding 9](../TECHNICAL_AUDIT.md#9-typed-composition-exists-but-does-not-feed-the-frame) is addressed in source: `prepareDraws` visits entity encoders and the primary skips an empty execute list. Device validation with at least one entity remains pending.
- [Audit finding 10](../TECHNICAL_AUDIT.md#10-component-creation-does-not-enforce-inputs-dependencies-or-id-validity) is partially addressed: `addComponent` rejects foreign IDs, missing texture paths, absent samplers, and incomplete draw compositions; `prepareDraws` checks the full dependency before recording. Validate each rejection path in a Debug run.
- [Audit finding 11](../TECHNICAL_AUDIT.md#11-ubos-are-per-object-but-camera-and-transform-sets-are-global-per-image) is addressed in source: each camera and transform allocates and frees its own descriptor sets.
- [Audit finding 12](../TECHNICAL_AUDIT.md#12-command-buffer-reuse-has-no-invalidation-protocol-for-scene-changes) now has a source-level invalidation protocol. [Finding 13](../TECHNICAL_AUDIT.md#13-accessors-and-replacements-can-silently-invalidate-scene-state) is addressed for `GetObject` (returns `nullptr`) and `SetTransform` (checks GPU completion before replacement). There is still no established safe concurrent editing path from other threads.

The source proves which collections are visited. Verifying draw behavior beyond the demo would require a case with multiple objects and distinct transforms, plus separate tests of missing and replaced dependencies under Vulkan validation. There are no such execution results in this documentation.

## Future Considerations

Both the tag map and typed managers can keep supplying a common collection of valid draw inputs while preserving `Scene`, the component classes, and `CommandEncoder`. A shared scene camera would reduce per-object UBO and set use; a per-frame dirty set would avoid resetting every encoder when one entity changes. Resource retirement from other threads would need a queue of scene commands processed by the render thread rather than direct mutation.
