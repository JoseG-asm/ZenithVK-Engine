# Transformations, Camera, and Projection

[Index](../README.md) · Previous: [Scene, Renderables, and Experimental Entities](scene-and-components.md)

This chapter follows a vertex from the demo's local quad coordinates to the Vulkan viewport. The code stores object transforms on the CPU, passes three matrices through UBOs, and multiplies them in GLSL. The math explains the intended coordinates for given input data; it does not establish which bytes the current GPU can read on any particular frame. That ordering is documented in [Frame Lifecycle](frame-lifecycle-and-synchronization.md#one-frame-through-the-source).

## As Implemented

### Coordinate spaces

The inputs are:

- **Local position** from the mesh vertex. The demo quad's local coordinates lie at `z = 0`.
- **Model matrix `M`** from `Transform`, placing the object in world space. The demo has no parent transform to compose.
- **View matrix `V`** from the fixed camera eye and target, transforming world coordinates into camera space.
- **Projection matrix `P`** from the camera setup and swapchain aspect ratio, producing clip coordinates.

Source: [triangle.vert, position and varying writes](../../app/src/main/assets/shaders/triangle.vert#L20-L24).

```glsl
void main() {
    gl_Position = ubo.proj * ubo.view * obj.model * vec4(inPosition, 1.0);
    fragColor = inColor;
    fragTexCoord = inTexCoord;
}
```

The shader operates on a **column vector**. From right to left, `M` applies the model transform, `V` applies the camera transform, and `P` applies perspective. Appending `w = 1` to a position lets the homogeneous matrix represent translation. The vertex shader writes clip coordinates; Vulkan clips, divides by `w`, and uses the viewport to produce framebuffer coordinates. The fragment shader receives interpolated varyings and samples using the UV, as described in [Descriptor Allocation and Shader Bindings](descriptors-and-shaders.md#the-shader-interface).

```mermaid
flowchart LR
    Local["Mesh local position with w = 1"]
    World["World coordinates"]
    View["View coordinates"]
    Clip["Homogeneous clip coordinates"]
    NDC["Normalized device coordinates"]
    FB["Framebuffer coordinates"]
    Local -->|"multiply by M"| World
    World -->|"multiply by V"| View
    View -->|"multiply by P"| Clip
    Clip -->|"clip and divide xyz by w"| NDC
    NDC -->|"viewport transform"| FB
```

### Model transform

[`Transform`](../../app/src/main/cpp/src/zenith/core/components/transform.h#L19-L76) starts with zero position and rotation and unit scale. `translate` and `rotate` add to their vectors; `scaleBy` multiplies scale components. Its `rotate` overload whose arguments are called `pitch`, `yaw`, and `roll` adds them to `rotation.x`, `.y`, and `.z`. There is no quaternion or hierarchy step in this code.

Source: [transform.h, initialization of the model matrix](../../app/src/main/cpp/src/zenith/core/components/transform.h#L31-L46).

```cpp
glm::mat4 getModelMatrix() const {
    glm::mat4 model(1.0f);

    // position x, y, z
    model = glm::translate(model, position);

    // rotation x, y, z
    model = glm::rotate(model, rotation.x, glm::vec3(1, 0, 0));
    model = glm::rotate(model, rotation.y, glm::vec3(0, 1, 0));
    model = glm::rotate(model, rotation.z, glm::vec3(0, 0, 1));

    // scale x, y, z
    model = glm::scale(model, scale);

    return model;
}
```

The GLM operations shown post-multiply the input matrix. Starting with identity, the expression is:

$$
M = T(\mathrm{position}) \, R_x(\theta_x) \, R_y(\theta_y) \, R_z(\theta_z) \, S(\mathrm{scale}).
$$

For a column vector this means **scale, rotate around Z, rotate around Y, rotate around X, then translate**. The order the source builds matrices is the reverse of their application to a vertex. Rotations do not generally commute, so changing the order changes the result when several angles are nonzero. The translation being leftmost also means the local rotation does not orbit the model's translation around the world origin.

In the demo only `rotation.y` changes. With default translation and scale and zero X/Z rotations, the model is simply the right-handed Y rotation, written below in rows:

$$
R_y(\theta)=
\begin{bmatrix}
\cos\theta & 0 & \sin\theta & 0 \\
0 & 1 & 0 & 0 \\
-\sin\theta & 0 & \cos\theta & 0 \\
0 & 0 & 0 & 1
\end{bmatrix}.
$$

The rotation uses the model's Y axis, even though the camera uses world Z as its up reference. They are two independent choices in the source.

### Camera view

`Camera` owns the UBO storage; it is not a separate scene controller that computes a changing view. [`Scene::update`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L390-L403) passes camera position `(1, 2, 2)` to `UniformBuffer::updateCameraBuffer`. That function computes:

- eye: `e = (1, 2, 2)`;
- target: `c = (0, 0, 0)`;
- reference up: `a_up = (0, 0, 1)`.

Using GLM's default right-handed `lookAt` convention (no left-handed override is configured in the first-party code), define the forward, right, and corrected up directions:

$$
\mathbf f = \operatorname{normalize}(\mathbf c-\mathbf e),\qquad
\mathbf s = \operatorname{normalize}(\mathbf f\times\mathbf a_{\mathrm{up}}),\qquad
\mathbf u = \mathbf s\times\mathbf f.
$$

The camera looks along negative view Z. The reference up vector is used to build the basis; it need not be perpendicular to the sight line. `lookAt` first moves the eye to the origin and expresses points in the resulting basis. In row notation for column vectors:

$$
V =
\begin{bmatrix}
s_x & s_y & s_z & -\mathbf s\cdot\mathbf e \\
u_x & u_y & u_z & -\mathbf u\cdot\mathbf e \\
-f_x & -f_y & -f_z & \mathbf f\cdot\mathbf e \\
0 & 0 & 0 & 1
\end{bmatrix}.
$$

For the source values, $\mathbf{f}=(-1,-2,-2)/3$, $\mathbf{s}=(-2,1,0)/\sqrt{5}$, and $\mathbf{u}=(-2,-4,5)/(3\sqrt{5})$. The world origin consequently maps to `(0, 0, -3)` in view space. The input eye must differ from the target, and the up reference must not be parallel to the forward direction, or the basis cannot be normalized.

```mermaid
flowchart TD
    Eye["Eye e = (1, 2, 2)"]
    Target["Target c = (0, 0, 0)"]
    Up["Reference up = (0, 0, 1)"]
    Forward["Forward f = normalized target minus eye"]
    Right["Right s = normalized cross of f and up"]
    CameraUp["Camera up u = cross of s and f"]
    View["View matrix: basis and eye translation"]
    Eye --> Forward
    Target --> Forward
    Up --> Right
    Forward --> Right
    Right --> CameraUp
    Forward --> CameraUp
    Eye --> View
    Forward --> View
    Right --> View
    CameraUp --> View
```

### Camera projection

[`core/engine.h`](../../app/src/main/cpp/src/zenith/core/engine.h#L39-L43) configures GLM with `GLM_FORCE_RADIANS` and `GLM_FORCE_DEPTH_ZERO_TO_ONE`. Camera projection uses a **vertical** field of view of `45°` converted to radians, aspect `width / height` from the stored swapchain extent, near `0.1`, and far `200`. It then flips the vertical scale with `ubo.proj[1][1] *= -1.0f`. GLM matrix indexing is column then row; `[1][1]` is the Y diagonal entry. With the pipeline's positive-height viewport, the flip maps positive view-space Y toward the top of the framebuffer.

Source: [shader.cpp, `UniformBuffer::updateCameraBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L121-L140).

```cpp
void ZenithVK::Graphics::UniformBuffer::updateCameraBuffer(float deltaTime, u32 currentImage, glm::vec3 cameraPos) {
    Camera::UniformBufferObject ubo{};
    auto swapChainExtent = m_vulkanSwapChain->GetSwapchainDetails().extent;

    ubo.view = glm::lookAt(cameraPos, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f));

    float aspect = static_cast<float>(swapChainExtent.width) /
                   static_cast<float>(swapChainExtent.height);

    ubo.proj = glm::perspective(
            glm::radians(45.0f), // fov
            aspect, //  a = w/h to make scalar factor
            0.1f, // z near plane component
            200.0f // z far plane component
    );

    ubo.proj[1][1] *= -1.0f;

    memcpy(uniformCameraBuffers[currentImage]->GetMappedPtr(), &ubo, sizeof(ubo));
}
```

With aspect $a = W/H$, vertical FOV $\theta$, $d=1/\tan(\theta/2)$, and near/far distances $z_n,z_f>0$, the resulting right-handed, zero-to-one matrix **after** the Y flip is:

$$
P =
\begin{bmatrix}
d/a & 0 & 0 & 0 \\
0 & -d & 0 & 0 \\
0 & 0 & z_f/(z_n-z_f) & z_n z_f/(z_n-z_f) \\
0 & 0 & -1 & 0
\end{bmatrix}.
$$

If the clip coordinates are $(x_c,y_c,z_c,w_c)$, the perspective divide gives $(x_c/w_c,y_c/w_c,z_c/w_c)$, where $w_c=-z_{\mathrm{view}}$. A greater view distance reduces the projected X/Y magnitude for fixed view X/Y. View Z at `-0.1` maps to depth 0, and at `-200` maps to depth 1; the mapping between them is nonlinear. That is compatible with the active pipeline's depth clear of `1.0` and comparison `LESS`. Near and far must be positive with near less than far, and the extent height must be nonzero for the aspect calculation.

For the positive viewport extents used by [`Pipeline::createGraphicsPipeline`](../../app/src/main/cpp/src/zenith/graphics/pipelines/pipeline.cpp#L95-L108), framebuffer coordinates before rasterization sample placement are:

$$
x_\mathrm{fb} = x_0 + W(1+x_\mathrm{ndc})/2,\qquad
y_\mathrm{fb} = y_0 + H(1+y_\mathrm{ndc})/2.
$$

The implementation uses origin `(0, 0)` and min/max depth `0` and `1`. The viewport makes NDC XY positions meaningful in the target image; it does not replace clipping or the perspective divide.

### Worked vertex example

Take the first [quad vertex](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L19-L25), `(-0.5, -0.5, 0)`, with the default `Transform` so `M` is identity. Use the source camera parameters and an **illustrative** extent of `1600 × 900` (aspect `16/9`). This extent is an example, not a fixed engine setting or a measured viewport.

| Space | Coordinates (rounded) | Derivation |
| --- | --- | --- |
| Local and world | `(-0.5, -0.5, 0, 1)` | The default transform leaves the local point unchanged. |
| View | `(0.223607, 0.447214, -3.500000, 1)` | Dot the world position with the view basis and include the eye translation. |
| Clip | `(0.303657, -1.079669, 3.401701, 3.500000)` | Multiply by the above projection matrix at aspect `16/9`. |
| NDC | `(0.086759, -0.308477, 0.971915)` | Divide clip XYZ by clip W. |
| Framebuffer | approximately `(869.4, 311.2)` | Apply the positive `1600 × 900` viewport. These are continuous coordinates, not an assertion about which discrete samples are covered. |

This is the result of the stated input matrices, not a claim about the rendered first frame. The current shader data depends on when the UBOs are written and read.

### Per-frame upload and animation

After an accepted present request, [`Scene::update`](../../app/src/main/cpp/src/zenith/core/components/scene.cpp#L390-L403) computes camera `view`/`proj` and `Transform::getModelMatrix()` for each renderable and writes the corresponding buffers indexed by the acquired image. These ranges are exposed to GLSL through sets 0 and 2. It then invokes `onUpdate`. In [`Renderer::renderer`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L114-L144), the callback borrows `"cube"` and uses:

$$
\Delta\theta_y = \operatorname{radians}(45^\circ)\,\Delta t,
$$

with `deltaTime` in seconds. For a CPU loop delta of `0.016 s`, the increment is `0.72°`, approximately `0.01257 rad`. This `45°/s` angular speed is independent of the camera's `45°` field of view.

The **source order** is submit/present request, write matrix bytes, then increment the stored rotation. Consequently, matrix data calculated by a call to `update` represent the transform before that call's callback. Whether a given GPU draw observes a particular matrix is not guaranteed by this order. `deltaTime` is not used inside the camera/model buffer copy methods to animate the matrices; it is used by the rotation callback.

```mermaid
flowchart LR
    Eye["Fixed eye and swapchain extent"]
    CameraMath["lookAt and perspective with Y flip"]
    Pose["Transform position, rotation and scale"]
    ModelMath["getModelMatrix"]
    CameraUBO["Camera UBO for i, set 0 binding 0"]
    ModelUBO["Transform UBO for i, set 2 binding 0"]
    VS["Vertex shader computes P times V times M times position"]
    Callback["onUpdate increments Y after the copies"]
    Eye --> CameraMath --> CameraUBO --> VS
    Pose --> ModelMath --> ModelUBO --> VS
    Callback -->|"changes stored transform for later matrix calculation"| Pose
```

The graph shows data dependencies, not device execution order. See [Descriptor Allocation](descriptors-and-shaders.md#writing-descriptors) for binding identity and [Frame Lifecycle](frame-lifecycle-and-synchronization.md#one-frame-through-the-source) for the CPU/GPU timeline.

## Vulkan Contract

| Stage | Preconditions and results |
| --- | --- |
| CPU model and view | Finite inputs and a valid camera basis yield world and view transforms. Transform order and matrix storage must match how GLSL consumes the values. |
| CPU projection | Valid extent, FOV, camera basis, and clipping distances yield the right-handed zero-to-one projection used here. Keeping a positive viewport height while changing the Y correction changes framebuffer orientation. |
| CPU–shader handoff | Matrices must be laid out as the GLSL blocks expect, bound to valid ranges, and written in time for the consuming draw. `alignas(16)` does not publish data to the GPU or detect shader interface drift. |
| Clip and viewport | Vulkan uses the homogeneous clip coordinates from `gl_Position`. For the active depth convention, clip Z is in `[0, w]` for points that survive depth clipping. Perspective division and viewport mapping must match the pipeline's actual extent and depth range. |

See the [Vulkan specification on vertex post-processing](https://docs.vulkan.org/spec/latest/chapters/vertexpostproc.html) and [VkViewport](https://docs.vulkan.org/refpages/latest/refpages/source/VkViewport.html).

## Inferred Intent

The split between model and camera matrices matches the separate descriptor sets and allows CPU-side owner changes without changing the shader expression. Using simple Euler TRS is transparent for the one-axis demo; rotation order matters once multiple axes are animated. A hard-coded stationary camera reduces the demo's input requirements, but recalculating view and projection per object per frame may become unnecessary work in larger scenes.

## Known Issues and Validation

- [Audit finding 2](../TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them) addresses the late UBO writes, first-use initialization, and the ordering of the rotation callback relative to the matrix copy.
- [Audit finding 8](../TECHNICAL_AUDIT.md#8-surface-setup-assumes-dimensions-and-transforms-that-may-not-apply) applies to aspect and viewport when the effective extent does not match stored metadata. [Finding 11](../TECHNICAL_AUDIT.md#11-ubos-are-per-object-but-camera-and-transform-sets-are-global-per-image) explains why uploading distinct model matrices does not by itself bind each object to its own range.
- The worked example is a numerical check of the formulas on stated inputs. Device validation would need to inspect the packaged shader interface, verify the data available before draw, and compare actual geometry, orientation, and aspect with a known test extent.

## Future Considerations

Camera data could be shared across objects and recomputed only when its inputs change, while model changes remain per object. Establishing a clear update boundary before the consuming submit is independent of the choice of camera data model. Neither change requires rewriting the GLSL transform order or abandoning the existing GLM conventions.
