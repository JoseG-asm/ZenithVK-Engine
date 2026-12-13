# Scene, Renderables, and Entities

[Index](../README.md) · Previous: [Vulkan Memory, Staging, and Uploads](memory-and-uploads.md) · Next: [Transformations, Camera, and Projection](transforms-and-camera.md)

`Scene` is both the coordinator for the frame and the owner of its content. It contains two ways of organizing that content. The active demo stores complete `Renderable` objects by string tag. The entity path stores components by entity ID in separate typed managers. Both paths are visited by the current frame and feed one scene-level recording: every draw that targets an image lands in that image's single secondary command buffer. The demo still builds and draws one `Renderable` and creates no entities.

## As Implemented

### What Scene owns

[`Scene::Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L105-L265) borrows `Pipeline`, `DescriptorSet`, `Swapchain`, `Device`, and `CommandBuffer` from the renderer. It owns:

- `m_renderablesMap`, an `unordered_map` from string tag to `unique_ptr<Renderable>`, and a scratch list that carries the current image's single secondary handle.
- An `Entity` ID generator, the list of entity IDs, an optional default camera ID, and five `ComponentManager<T>` instances for `Transform`, `Sampler2D`, `TextureLoader`, `MeshManager`, and `Camera`. The managers are constructed even though the demo does not add entities.
- One `CommandEncoder` for the whole scene. It allocates one secondary per swapchain image and records every draw of that image into it, so the command buffer count does not grow with the number of objects.
- One acquire semaphore and one initially signaled fence per graphics slot, one initially signaled fence used only to drain an abandoned acquire, one render-finished semaphore per actual swapchain image, one present-retirement fence per image when present fences are available, and the last outstanding image association per slot. [Frame Lifecycle](frame-lifecycle-and-synchronization.md#resource-indexing) documents how those handles are used.

[`Scene::~Scene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L267-L294) confirms pending uploads, clears the renderables, the churn meshes and the component managers while the shared mesh arena is still alive, drains deferred retirements, and destroys the synchronization objects. [`destroyFrameSynchronization`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L296-L334) retires any still-pending present fence before destroying it, then destroys present fences, per-image render-finished semaphores, slot semaphores and fences, and the drain fence. This fallback exists for construction failures; normal teardown relies on the renderer's [shutdown ordering](engine-lifecycle-and-ownership.md#teardown), and the device, pool, and borrowed contexts must still exist during these destructors.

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
        SetTransform()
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
    Scene *-- CommandEncoder : owns the only recorder
    Renderable *-- Transform : owns
    Renderable *-- Camera : owns
    Renderable *-- MeshManager : owns
    Renderable *-- Sampler2D : owns
    Renderable *-- TextureLoader : owns
    CommandEncoder ..> MeshManager : borrows per appended draw
    CommandEncoder ..> TextureLoader : borrows per appended draw
    TextureLoader ..> Sampler2D : borrows
```

### The active Renderable path

In [`Renderer::createSwapchainResources`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L118-L121), after creating `Scene`, the renderer constructs one `Renderable` with the path for `statue.jpg` and passes it to `addObject` under the tag `"cube"`. Its name is not a primitive type: [the vertex data](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L22-L27) contain four positions at `z = 0`, with `x` and `y` each at `±0.5`. The renderer draws that quad as two explicit triangles through six indices (`0,1,2,2,1,3`), because the pipeline assembles triangle lists.

Walk through [`Renderable::Renderable`](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L29-L41):

1. Own a `Sampler2D`, then construct `TextureLoader` with a borrow of that sampler. The loader uploads `statue.jpg` and writes a texture descriptor set. That image and sampler must remain valid for the draw using that set.
2. Own a `Transform`, which stores position, rotation, and scale and computes the model matrix on demand. It no longer allocates uniform buffers: the scene writes the matrix into the shared transform arena.
3. Own a `MeshManager` using the hard-coded vertices. It copies them to its CPU vector, suballocates vertex (and index) slices from the scene's `BufferArena`, and stages the bytes through the shared uploader. See [vertex upload](memory-and-uploads.md#vertex-upload).
4. Own a `Camera`, which only holds the eye position and up/forward vectors. The scene owns the camera UBO and set, so the camera no longer allocates GPU storage.
5. Do not own a command encoder any more. The scene's single recorder appends this object's draw to the recording of the acquired image, which is what keeps one object per draw instead of one command buffer per object.

| Part | Responsibility in the active draw | Important interaction |
| --- | --- | --- |
| `Transform` | Store position, rotation, and scale and provide the model matrix. | `Scene::prepareDraws` writes the model for image `i` into the transform arena; the dynamic offset selects the slot. |
| `Camera` | Hold the eye position and basis vectors. | `Scene::prepareDraws` supplies the position; the scene-owned `UniformBuffer` produces view, projection, Y flip, and `clipTransform`. There is no entity-selected active camera on this path. |
| `MeshManager` | Own the CPU vertex data and the vertex/index arena slices. | The recorder borrows the slices and the handle type (indexed or non-indexed). |
| `Sampler2D` and `TextureLoader` | Define sampling, upload decoded texels, and supply the texture set. | The loader owns the image and view but borrows the sampler; the pool supplies the texture set. |
| `CommandEncoder` | Record and cache every draw of one image. | Binds the shared camera set once, then the texture set and the dynamic transform set for each appended draw; indexed meshes bind their index buffer. Its per-image secondaries are referenced by the matching primary. |

Source: [scene.cpp, moving the renderable into the tag map](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L710-L723).

```cpp
void ZenithVK::Graphics::Scene::addObject(
        std::pair<std::string, std::unique_ptr<Renderable>> renderable) {
    if (!renderable.second) throw std::invalid_argument("Cannot add a null renderable");
    std::unique_ptr<Renderable> previous;
    if (m_renderablesMap.contains(renderable.first)) {
        previous = std::move(m_renderablesMap.at(renderable.first));
        previous->setInvalidationCallback(nullptr);
    }
    Renderable* object = renderable.second.get();
    m_renderablesMap.insert_or_assign(std::move(renderable.first), std::move(renderable.second));
    object->setInvalidationCallback([this]() { m_commands->invalidate(); });
    m_commands->invalidate();
    if (previous) releaseDeferred(std::move(previous));
}
```

The assignment transfers the `unique_ptr` to `Scene`. Replacing an existing tag detaches the previous object, invalidates the recordings and defers the old object's destructors through the [retirement queue](frame-lifecycle-and-synchronization.md#deferred-retirement-of-replaced-resources), so the render thread no longer waits for the device on the replacement path. The new object also receives a callback so `SetTransform` can invalidate the scene recording even though the encoder is no longer owned by the renderable. `GetObject` returns a borrow or `nullptr` when the tag is absent; it no longer inserts an empty entry. Both facts matter because a recorded secondary still refers to the old transform set until invalidation.

[`Renderable::~Renderable`](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L43) uses member destruction: the camera, transform, texture, mesh, and sampler release their Vulkan resources with the descriptors and buffers they own. The component destructors free their descriptor sets back to the pool. Command buffers belong to the scene recorder, which the scene destroys with its other members. On normal shutdown the renderer has already joined the render thread and confirmed device and presentation completion before the map is cleared.

```mermaid
sequenceDiagram
    participant R as Renderer initialization
    participant S as Scene
    participant O as Renderable
    participant D as Texture, transform, mesh and camera
    participant E as Scene CommandEncoder
    R->>S: create Scene with borrowed contexts and synchronization by slot and image
    S->>E: create the only encoder and allocate one secondary per image
    R->>O: make_unique Renderable for statue.jpg
    O->>D: create sampler and texture, then transform, mesh and camera
    R->>S: addObject with tag cube and move ownership
    S->>E: invalidate recordings; install the invalidation callback
    Note over S,E: UBO writes and recording happen later for the acquired image.
```

### Scene participation in the frame

After acquiring image `i`, waiting for any tracked prior reader, and preparing the present fence, [`Scene::drawScene`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L484-L612) invokes the renderer's callback, which borrows `"cube"` and advances its rotation. [`Scene::prepareDraws`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L934-L1139) then builds the image's single recording:

1. Call `m_commands->beginDraws(i)`. It reuses the cached recording when the image was not invalidated.
2. Publish the shared camera UBO once for image `i`, then for every `Renderable` in the tag map write its model matrix into the image's transform arena slot and append the draw with the mesh handles and that slot.
3. For every entity ID, resolve the camera with `cameraFor(id)`: the entity's own camera when present, otherwise the default camera. Require a texture, transform, and mesh as well; a missing dependency logs a warning and skips only that draw. Publish its uniforms and append it the same way.
4. Call `m_commands->endDraws(i)` and push the returned handle into `m_secondaryBuffersPerFrame`. The primary executes it inside the render pass.

The scene submits the primary after a successful fence reset and presents using `renderFinished[i]`. See [Frame Lifecycle](frame-lifecycle-and-synchronization.md#one-frame-through-the-source) for why the uniform write and present semaphore each use a separate completion guarantee.

During normal startup the scene and resources are assembled before the render thread starts. The loop owns the normal frame mutations. Scene operations that change ownership (`addObject`, `removeObject`, `removeEntity`, `SetTransform`) invalidate the recordings and defer destruction through the retirement queue, while `addComponent` replacement keeps a bounded wait because it overwrites a component whose GPU resources a cached recording may still reference. There is still no general concurrent editing protocol for another thread.

### The entity path

[`Entity::createEntity`](../../app/src/main/cpp/src/zenith/core/components/entity.cpp#L3-L5) returns `next++`; it is an ID generator, not a base class representing an object hierarchy. `Scene::newEntity()` appends the ID to `m_entities`. `ComponentManager<T>` is a typed `unordered_map<EntityID, unique_ptr<T>>`: `add` transfers ownership or replaces the prior entry, `take` detaches the component without destroying it, `remove` erases and destroys, `has` checks membership, and `Get` returns a borrowed pointer or null for a missing match. `take` is what lets entity removal defer the destructor until the frames that referenced the resources retire. A borrow cannot remain valid after its owner has replaced or erased the component. There is no generation or coordinated entity-removal mechanism beyond the `Scene` helper.

Source: [scene.cpp, `newEntity`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L327-L333).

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

[`Scene::addComponent<T>` and `GetComponent<T>`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L336-L471) dispatch to those managers through `if constexpr` branches. The supported types are explicit; the definitions are in `scene.cpp` and the explicit instantiations define the compiled API surface. This is a small typed storage mechanism, not automatic discovery of arbitrary components or systems.

| Branch of `addComponent<T>` | What the code actually does |
| --- | --- |
| `Transform` or `Camera` | Rejects an ID that does not belong to the scene, waits for submitted work if replacing an existing component, invalidates entity draws, then constructs the data-only transform or camera. Neither allocates GPU storage any more: uniforms come from the scene-owned camera buffer and transform arena. A camera becomes the default when none exists. |
| `Sampler2D` | Waits and invalidates on replacement, creates the sampler, and rebinds any texture already attached to the entity so it uses the new sampler. |
| `TextureLoader` | Requires the entity's sampler and a non-empty string path. Resolves the path against `m_assetDirectory`, then constructs the loader. A missing sampler or path throws. |
| `MeshManager` | Uses the supplied vertex vector when present; otherwise accepts an empty string and constructs the same demo vertices as the default. A non-empty string without vertices throws. |
| `CommandEncoder` | Acts as the finalization marker of a draw entity: it requires the entity or default camera, a transform, and a mesh; otherwise it throws. It creates a sampler and a texture from `dummy.jpg` when missing, invalidates the scene's recordings so the new draw is recorded, and removes the temporary components if construction throws. It does not allocate a command buffer per entity. |
| Replacement in general | Waits for tracked submissions, invalidates the scene recordings, then constructs the new component. A throwing constructor can leave the old component in place. |

The camera lookup uses [`Scene::cameraFor`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L762-L765): the entity's camera if it has one, otherwise `m_defaultCamera`. This is how an entity with a transform, mesh, texture, and encoder but no local camera can draw through the scene default.

[`Scene::removeEntity`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L780-L815) detaches texture, sampler, mesh, transform, and camera with `ComponentManager::take`, erases the ID, invalidates the scene recordings, flushes staged copies, and defers the destructors through the retirement queue; the deferred release waits for upload completion only when a batch is still outstanding. If the removed entity owned the default camera, the scene selects the first remaining entity that has one, or clears the default. Removal is therefore safe with respect to recorded secondaries without a blocking device wait on the render thread.

```mermaid
flowchart TB
    subgraph Active["Active Renderable path"]
        CreateObject["Renderer constructs cube Renderable"]
        TagMap["Scene takes ownership in m_renderablesMap"]
        Prepare["prepareDraws publishes the camera and transform slots"]
        DrawList["drawScene submits one recording per image and presents"]
        CreateObject --> TagMap --> Prepare --> DrawList
    end
    subgraph EntityPath["Entity path"]
        ID["newEntity appends a generated ID"]
        Components["addComponent stores instances in five typed managers"]
        Encoder["CommandEncoder marker requires camera, transform and mesh"]
        Visit["prepareDraws visits complete entities; default camera allowed"]
        ID --> Components --> Encoder --> Visit
    end
    Prepare --> Recorder["Scene CommandEncoder appends every draw for image i"]
    Visit --> Recorder
    Recorder --> DrawList
```

### Presentation confirmation

[`Scene::waitForPresentation`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L648-L654) visits every present fence marked pending and waits with a two-second budget per fence. Device loss counts as retirement. The renderer calls it before destroying a swapchain generation; a false result makes teardown abandon the generation instead of destroying it. This function is separate from `vkDeviceWaitIdle`, which does not prove that the presentation engine released a semaphore or the swapchain.

## Vulkan Contract

The scene need not be a particular ECS to satisfy Vulkan. What matters is that the resources selected by each draw are valid and remain alive until use completes.

- **Before collecting a draw:** the active map must contain usable objects; the borrowed mesh, texture, camera, and transform, the required descriptor sets, the pipeline, and the per-image command allocations must be valid. A constructed entry or an ID alone is not enough. The entity visitor skips incomplete compositions instead of dereferencing missing components.
- **After changing an object or component:** replacement cannot free GPU-visible resources or a recorded secondary while they are pending. The scene invalidates the recording immediately and defers the destructors until the slots that may reference them retire; `addComponent` replacement keeps an explicit wait. See [command cache dependencies](command-buffers.md#what-gets-cached-and-when-it-is-invalidated).
- **For an entity composition:** a lookup may be missing, and pointers from the managers are borrowed. Preserve the sampler for any associated texture and the mesh/texture for the scene recorder. `addComponent<CommandEncoder>` validates the camera/transform/mesh dependency, and `prepareDraws` validates the full set before recording.
- **Across threads:** the current normal path builds before launch and mutates from the render thread. To accept changes from another thread, both C++ state and Vulkan host access must be synchronized, and resource reclamation must account for device completion. A map insertion and `unique_ptr` move alone provide no such guarantee.

## Inferred Intent

`Renderable` makes the demo's ownership graph concrete: one object can assemble everything needed to draw, and teardown has a clear owner. The typed storage allows different compositions without requiring one class hierarchy per object type, and reuses the same data-only `Transform`, `Camera`, and `MeshManager` implementations. Both paths feed one scene-level recording: every object and complete entity contributes its draws to the secondary of the current image, and the scene owns the camera buffer and the transform arena, so per-object uniform storage and per-object sets are gone. The trade-off is that the demo still exercises only the `Renderable` path at runtime unless a stress scene is enabled; with `RendererConfig::requested.stressObjects` above zero the scene instead draws that many cubes from one scene-owned indexed mesh, sharing the statue texture and writing only transform slots, and the original objects are skipped for that run.

## Known Issues and Validation

- [Audit finding 9](../TECHNICAL_AUDIT.md#9-typed-composition-exists-but-does-not-feed-the-frame) is addressed in source: `prepareDraws` visits entity compositions and appends their draws to the scene recording, which is always executed even when it contains no draws. Device validation with at least one entity remains pending.
- [Audit finding 10](../TECHNICAL_AUDIT.md#10-component-creation-does-not-enforce-inputs-dependencies-or-id-validity) is partially addressed: `addComponent` rejects foreign IDs, missing texture paths, absent samplers, and incomplete draw compositions; `prepareDraws` checks the full dependency before appending. Validate each rejection path in a Debug run.
- [Audit finding 11](../TECHNICAL_AUDIT.md#11-ubos-are-per-object-but-camera-and-transform-sets-are-global-per-image) is addressed in source: the scene owns one camera buffer per image and a transform arena addressed by dynamic offsets, so uniform storage and sets are `2 × N` instead of `2 × R × N`. The transform arena capacity still grows with the draw count, one slot per draw. Device validation of the dynamic-offset path is pending.
- [Audit finding 12](../TECHNICAL_AUDIT.md#12-command-buffer-reuse-has-no-invalidation-protocol-for-scene-changes) now has a source-level invalidation protocol. [Finding 13](../TECHNICAL_AUDIT.md#13-accessors-and-replacements-can-silently-invalidate-scene-state) is addressed for `GetObject` (returns `nullptr`) and `SetTransform` (checks GPU completion before replacement). There is still no established safe concurrent editing path from other threads.

The source proves which collections are visited. Verifying draw behavior beyond the demo would require a case with multiple objects and distinct transforms, plus separate tests of missing and replaced dependencies under Vulkan validation. There are no such execution results in this documentation.

## Future Considerations

Both the tag map and typed managers can keep supplying a common collection of valid draw inputs while preserving `Scene`, the component classes, and `CommandEncoder`. A shared scene camera would reduce per-object UBO and set use; a per-image dirty flag that tracks which objects changed would avoid recording every draw of an image when a single entity changes. Resource retirement from other threads would need a queue of scene commands processed by the render thread rather than direct mutation.
