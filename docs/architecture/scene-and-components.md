# Scene, Renderables, and Experimental Entities

[Index](../README.md) · Previous: [Vulkan Memory, Staging, and Uploads](memory-and-uploads.md) · Next: [Transformations, Camera, and Projection](transforms-and-camera.md)

`Scene` is both the coordinator for the frame and the owner of its content. It contains two ways of organizing that content. The active demo stores complete `Renderable` objects by string tag. The experimental path stores components by entity ID in separate typed managers. Both use the same kinds of graphics components; only the first feeds the frame today.

## As Implemented

### What Scene owns

[`Scene::Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L28-L109) borrows `Pipeline`, `DescriptorSet`, `Swapchain`, `Device`, and `CommandBuffer` from the renderer. It owns:

- `m_renderablesMap`, an `unordered_map` from string tag to `unique_ptr<Renderable>`, and a scratch list of secondary command buffer handles for the current image.
- An `Entity` ID generator, the list of entity IDs, and six `ComponentManager<T>` instances for `Transform`, `Sampler2D`, `TextureLoader`, `MeshManager`, `Camera`, and `CommandEncoder`. The managers are constructed even though the demo does not add entities.
- One acquire semaphore and initially signaled fence per graphics slot, one render-finished semaphore per actual swapchain image, the frame and image indices, and host-side delta time. [Frame Lifecycle](frame-lifecycle-and-synchronization.md#resource-indexing) documents how those handles are used.

[`Scene::~Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L111-L131) clears the active renderables and destroys the synchronization objects; its owned members are then destroyed. If creation fails partway, the same cleanup releases the handles already created before the render thread could use them. Normal destruction relies on the renderer's [shutdown ordering](engine-lifecycle-and-ownership.md#teardown); the device, pool, and other borrowed contexts must still exist during these destructors.

```mermaid
classDiagram
    class Scene {
        addObject()
        GetObject()
        newEntity()
        addComponent()
        GetComponent()
        drawScene()
        update()
    }
    class Renderable {
        recordCommands()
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

Near the end of [`Renderer::Renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L78-L107), after creating `Scene`, the renderer constructs one `Renderable` with the path for `statue.jpg` and passes it to `addObject` under the tag `"cube"`. Its name is not a primitive type: [the vertex data](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L19-L25) contain four positions at `z = 0`, with `x` and `y` each at `±0.5`. The renderer draws a textured quad as a triangle strip.

Walk through [`Renderable::Renderable`](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L27-L75):

1. Store borrowed graphics contexts. The constructor resolves several draw-related PFNs; actual draw recording is delegated to `CommandEncoder`.
2. Own a `Sampler2D`, then construct `TextureLoader` with a borrow of that sampler. The loader uploads `statue.jpg` and writes a texture descriptor set. That image and sampler must remain valid for the draw using that set.
3. Own a `Transform`, which creates its per-image model UBOs and writes the shared transform sets. Cache a raw pointer to that `UniformBuffer` for the `Scene` update path.
4. Own a `MeshManager` using the hard-coded vertices. It copies them to its CPU vector and creates and uploads a device vertex buffer. `VertexBuffer` borrows that CPU vector from `MeshManager`. See [vertex upload](memory-and-uploads.md#vertex-upload).
5. Own a `Camera`, which creates camera UBOs and writes the shared camera sets, and cache its UBO pointer. The camera component allocates and binds the data; its fixed position is supplied later by `Scene::update`.
6. Own a `CommandEncoder` that borrows the mesh and texture and the renderer's contexts. It allocates secondaries for the swapchain images, but records an image's draw when the scene first uses that image.

| Part | Responsibility in the active draw | Important interaction |
| --- | --- | --- |
| `Transform` | Store position, rotation, and scale and provide model matrix and UBO. | `Scene` computes the model data; shader set 2 selects its buffer through the shared descriptor arrays. |
| `Camera` | Own camera UBO storage. | `Scene` supplies the position; view and projection generation occurs in `UniformBuffer`. There is no entity-selected active camera on this path. |
| `MeshManager` | Own CPU vertex data and the `VertexBuffer` wrapper. | `CommandEncoder` borrows the mesh and uses the device buffer and CPU vertex count. |
| `Sampler2D` and `TextureLoader` | Define sampling, upload decoded texels, and supply the texture set. | The loader owns the image and view but borrows the sampler; the pool supplies the texture set. |
| `CommandEncoder` | Record and cache the per-image draw. | Borrows mesh, texture, pipeline, descriptor manager and allocator context. Its secondaries become references in the primary. |

Source: [scene.cpp, moving the renderable into the tag map](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L380-L388).

```cpp
void ZenithVK::Graphics::Scene::addObject(
        std::pair<std::string, std::unique_ptr<Renderable>> renderable) {
    m_renderablesMap[renderable.first] = (std::move(renderable.second));

}

ZenithVK::Graphics::Renderable *ZenithVK::Graphics::Scene::GetObject(std::string tag) {
    return m_renderablesMap[tag].get();
}
```

The assignment transfers the `unique_ptr` to `Scene`. An existing tag is replaced, destroying the previous object. `GetObject` returns a borrow. It also uses `operator[]`, so asking for an absent tag inserts an empty entry instead of just reporting absence. Both facts matter if anything tries to mutate the scene while a recorded primary still refers to the old secondary, or if a missing lookup becomes another object visited by the loop.

[`Renderable::~Renderable`](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L78-L84) resets the camera, transform, texture loader, encoder, and mesh in that order. The sampler is released by member destruction after the body. On normal shutdown the renderer has already joined the render thread and called the device wait before the map is cleared. A runtime map replacement runs the same object destructor without that shutdown sequence.

```mermaid
sequenceDiagram
    participant R as Renderer constructor
    participant S as Scene
    participant O as Renderable
    participant D as Texture, transform, mesh and camera
    participant E as CommandEncoder
    R->>S: create Scene with borrowed graphics contexts and synchronization by slot and image
    R->>O: make_unique Renderable for statue.jpg
    O->>D: create sampler and texture, then transform, mesh and camera
    O->>E: create encoder borrowing mesh and texture
    E->>E: allocate secondary buffers by swapchain image
    R->>S: addObject with tag cube and move ownership
    Note over S,E: Command recording happens later for the acquired image.
```

### Scene participation in the frame

[`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L296-L368) traverses **only `m_renderablesMap`** to record or retrieve the secondaries after acquiring a valid image. It passes that list to the primary and submits it after a successful fence reset, using the acquired image's render-finished semaphore for the signal consumed by present. After an accepted present request, [`Scene::update`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L390-L403) also traverses only that map, writing each object's camera and transform UBOs for the same image, then invokes the renderer's callback. The callback borrows `"cube"` through `GetObject` and increments its rotation. [Frame Lifecycle](frame-lifecycle-and-synchronization.md#one-frame-through-the-source) records the post-submit ordering and its synchronization caveat.

During normal startup the scene and resources are assembled before launching the thread. The loop owns the normal frame mutations. The source does not define a concurrent UI editing protocol or an object-removal path that protects the recordings already submitted.

### The experimental entity path

[`Entity::createEntity`](../../app/src/main/cpp/src/zenith/core/components/entity.cpp#L3-L5) returns `next++`; it is an ID generator, not a base class representing an object hierarchy. `Scene::newEntity()` appends the ID to `m_entities`. `ComponentManager<T>` is a typed `unordered_map<EntityID, unique_ptr<T>>`: `add` transfers ownership or replaces the prior entry, `remove` erases and destroys, `has` checks membership, and `Get` returns a borrowed pointer or null for a missing match. A borrow cannot remain valid after its owner has replaced or erased the component. There is no generation or coordinated entity-removal mechanism in `Scene`.

Source: [scene.cpp, `newEntity`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L134-L140).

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

[`Scene::addComponent<T>` and `GetComponent<T>`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L142-L234) dispatch to those managers through `if constexpr` branches. The supported types are explicit; the definitions are in `scene.cpp` and the [explicit instantiations](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L236-L290) define the compiled API surface. This is a small typed storage mechanism, not automatic discovery of arbitrary components or systems.

| Branch of `addComponent<T>` | What the code actually does |
| --- | --- |
| `Transform` or `Camera` | Constructs the same GPU-backed class used by `Renderable`, including its UBO allocation and shared set writes, and stores it under the ID. |
| `Sampler2D` | Creates a device-backed sampler in the sampler manager. |
| `TextureLoader` | Looks up that entity's sampler and throws if missing. Reads a string from the `variant`, then ignores it when constructing the loader, using the hard-coded `statue.jpg` path. |
| `MeshManager` | Constructs from a local demo vertex vector rather than using incoming mesh data. This is independent of the `Renderable` vector. |
| `CommandEncoder` | Reads `m_entities[0]` to look up a camera, looks up transform and mesh, and finds or creates a dummy texture and sampler. The camera and transform lookup results are not used to supply per-entity bindings. The mesh and texture pointers and the shared graphics contexts are passed into the encoder; a missing mesh is not rejected before recording would dereference it. |

The commented-out block in [`Renderer::Renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L88-L107) shows a possible entity construction sequence with camera, transform, sampler, texture, mesh, and encoder. It is not executed by the demo. Creating an encoder in the typed storage alone would not append its secondary to the active frame list.

```mermaid
flowchart TB
    subgraph Active["Active Renderable path"]
        CreateObject["Renderer constructs cube Renderable"]
        TagMap["Scene takes ownership in m_renderablesMap"]
        Traversal["drawScene and update traverse tag map"]
        DrawList["Collect secondary buffers for image i"]
        CreateObject --> TagMap --> Traversal --> DrawList
    end
    subgraph Experimental["Experimental Entity path"]
        ID["newEntity appends a generated ID"]
        Components["addComponent stores instances in six typed managers"]
        Encoder["CommandEncoder component borrows mesh and texture"]
        Boundary["No entity traversal feeds the active draw list"]
        ID --> Components --> Encoder --> Boundary
    end
```

## Vulkan Contract

The scene need not be a particular ECS to satisfy Vulkan. What matters is that the resources selected by each draw are valid and remain alive until use completes.

- **Before collecting a draw:** the active map must contain usable objects; the encoder's borrowed mesh and texture, required descriptor sets, pipeline, and per-image command allocations must be valid. A constructed entry or an ID alone is not enough.
- **After changing an object or component:** replacement cannot free GPU-visible resources or a referenced secondary while they are pending. A primary that embeds the old list may need invalidation before it is submitted again. See [command cache dependencies](command-buffers.md#what-gets-cached).
- **For an entity composition:** a lookup may be missing, and pointers from the managers are borrowed. Preserve the sampler for any associated texture and the mesh/texture for encoders using them. Validate those dependencies and entity arity before attempting an encoder draw; the experimental API does not enforce them all.
- **Across threads:** the current normal path builds before launch and mutates from the render thread. To accept changes from another thread, both C++ state and Vulkan host access must be synchronized, and resource reclamation must account for device completion. A map insertion and `unique_ptr` move alone provide no such guarantee.

## Inferred Intent

`Renderable` makes the demo's ownership graph concrete: one object can assemble everything needed to draw, and teardown has a clear owner. The typed storage experiments allow different compositions without requiring one class hierarchy per object type, and reuse the same `Transform`, `Camera`, `MeshManager`, and encoder implementations. The trade-off is that two storage paths do not automatically share a draw list, and the current transform and camera descriptor arrays assume a single effective binding per image.

## Known Issues and Validation

- [Audit finding 9](../TECHNICAL_AUDIT.md#9-typed-composition-exists-but-does-not-feed-the-frame) documents the disconnected traversal and zero-draw case. [Finding 10](../TECHNICAL_AUDIT.md#10-component-creation-does-not-enforce-inputs-dependencies-or-id-validity) covers unchecked inputs and dependencies of the experimental path.
- [Audit finding 11](../TECHNICAL_AUDIT.md#11-ubos-are-per-object-but-camera-and-transform-sets-are-global-per-image) explains why independently allocated uniform buffers are not enough to draw two independently bound objects.
- [Audit finding 12](../TECHNICAL_AUDIT.md#12-command-buffer-reuse-has-no-invalidation-protocol-for-scene-changes) covers recordings that outlive replacement. [Finding 13](../TECHNICAL_AUDIT.md#13-accessors-and-replacements-can-silently-invalidate-scene-state) covers missing-tag insertion and stale UBO pointers after `SetTransform`. There is no established safe concurrent editing path.

The source proves which collection is visited. Verifying draw behavior beyond the demo would require a case with multiple objects and distinct transforms, plus separate tests of missing and replaced dependencies under Vulkan validation. There are no such execution results in this documentation.

## Future Considerations

Both the tag map and typed managers can supply a common collection of valid draw inputs while preserving `Scene`, the component classes, and `CommandEncoder`. This would make the boundary between composition and rendering explicit. It does not require replacing the component storage or introducing a new rendering backend. Resource retirement and independent object bindings would need clear contracts before allowing arbitrary replacement while frames are pending.
