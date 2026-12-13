# Transformations, Camera, and Projection

[Index](../README.md) · Previous: [Scene, Renderables, and Entities](scene-and-components.md)

This chapter follows a vertex from the demo's local quad coordinates to the Vulkan viewport. The code stores object transforms on the CPU, passes three matrices through UBOs, and multiplies them in GLSL. The camera projection uses the display extent's aspect ratio and is then rotated in clip space for the surface's current transform, while the viewport covers the identity-oriented swapchain image. The math explains the intended coordinates for given input data; it does not establish which bytes the current GPU can read on any particular frame. That ordering is documented in [Frame Lifecycle](frame-lifecycle-and-synchronization.md#one-frame-through-the-source).

## As Implemented

### Coordinate spaces

The inputs are:

- **Local position** from the mesh vertex. The demo quad's local coordinates lie at `z = 0`.
- **Model matrix `M`** from `Transform`, placing the object in world space. The demo has no parent transform to compose.
- **View matrix `V`** from the fixed camera eye and target, transforming world coordinates into camera space.
- **Projection matrix `P`** from the camera setup and **display** aspect ratio, producing clip coordinates that `clipTransform` subsequently maps into the identity-oriented image.
- **Clip transform `C`** from the surface transform, rotating and optionally mirroring clip XY so the compositor displays the identity-oriented image in the current orientation.

Source: [triangle.vert, position and varying writes](../../app/src/main/assets/shaders/triangle.vert#L20-L24).

```glsl
void main() {
    gl_Position = ubo.proj * ubo.view * obj.model * vec4(inPosition, 1.0);
    fragColor = inColor;
    fragTexCoord = inTexCoord;
}
```

The shader operates on a **column vector**. From right to left, `M` applies the model transform, `V` applies the camera transform, `P` applies perspective and the Y flip, and `C` is already folded into `ubo.proj` on the CPU. Appending `w = 1` to a position lets the homogeneous matrix represent translation. The vertex shader writes clip coordinates; Vulkan clips, divides by `w`, and uses the viewport to produce framebuffer coordinates. The fragment shader receives interpolated varyings and samples using the UV, as described in [Descriptor Allocation and Shader Bindings](descriptors-and-shaders.md#the-shader-interface).

```mermaid
flowchart LR
    Local["Mesh local position with w = 1"]
    World["World coordinates"]
    View["View coordinates"]
    Clip["Clip coordinates with pre-rotation"]
    NDC["Normalized device coordinates"]
    FB["Framebuffer coordinates of the swapchain image"]
    Local -->|"multiply by M"| World
    World -->|"multiply by V"| View
    View -->|"multiply by P, then C"| Clip
    Clip -->|"clip and divide xyz by w"| NDC
    NDC -->|"viewport transform"| FB
```

### Model transform

[`Transform`](../../app/src/main/cpp/src/zenith/core/components/transform.h#L14-L34) starts with zero position and rotation and unit scale. `translate` and `rotate` add to their vectors; `scaleBy` multiplies scale components. Its `rotate` overload whose arguments are called `pitch`, `yaw`, and `roll` adds them to `rotation.x`, `.y`, and `.z`. There is no quaternion or hierarchy step in this code.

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

`Scene` owns the camera UBO storage and publishes the demo camera position `(1, 2, 2)` for the acquired image during `Scene::prepareDraws`, immediately before the draw is appended. The five-argument overload receives the pose of the shared free-fly `CameraController`, which integrates the joystick state once per frame and is used by the demo and the stress scene alike. `UniformBuffer::updateCameraBuffer` computes:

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

### Camera projection, extent, and pre-rotation

[`core/engine.h`](../../app/src/main/cpp/src/zenith/core/engine.h#L39-L43) configures GLM with `GLM_FORCE_RADIANS` and `GLM_FORCE_DEPTH_ZERO_TO_ONE`. Camera projection uses a **vertical** field of view of `45°` converted to radians, aspect `width / height` from `SwapchainDetails::displayExtent`, and a near/far pair. The default pose matches the original demo framing at `(1, 2, 2)` looking at the origin with near `0.1` and far `200`; when the stress harness frames the planar grid, `CameraController::frameSphere` widens both planes from the grid radius and the resulting distance so a 10 000 cube lattice stays inside the depth range. The projection then flips the vertical scale with `ubo.proj[1][1] *= -1.0f`. GLM matrix indexing is column then row; `[1][1]` is the Y diagonal entry. With the pipeline's positive-height viewport, the flip maps positive view-space Y toward the top of the framebuffer.

The aspect comes from `displayExtent`, the surface extent in the current display orientation. It does **not** come from the identity-oriented image `extent`: [`configureOrientation`](render-targets-and-pipeline.md#swapchain-selection-and-orientation) swaps width and height for 90°/270° transforms, and the framebuffer and viewport cover exactly that image. The projection stays in display orientation; `clipTransform` then rotates the projected geometry into the image. For example, a landscape app on a device whose surface reports `ROTATE_90` can have a display extent of `2400 × 1080` and an image extent of `1080 × 2400`. The projection aspect is `2400 / 1080 = 2.222`, not `1080 / 2400 = 0.45`. Using the image ratio compresses the horizontal field of view and stretches geometry along the displayed long axis; the developer reported a stretched image on the first device run of this path, when the source still used the image ratio.

After the Y flip, the code multiplies the projection by `SwapchainDetails::clipTransform` on the left:

```cpp
ubo.proj[1][1] *= -1.0f;
ubo.proj = target.clipTransform * ubo.proj;
```

Source: [shader.cpp, `UniformBuffer::updateCameraBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L63-L111).

`clipTransform` is a rotation about Z by the current transform's angle, with its X column negated for horizontally mirrored transforms. The resulting clip-space point is $C \cdot (\mathrm{Yflip} \cdot P) \cdot V \cdot M \cdot \mathbf p$. This is the pre-rotation step: the renderer keeps the swapchain image in the identity orientation declared by `preTransform` and rotates the geometry in clip space so composition places it upright in the surface. The projection aspect is a display-space quantity; `C` changes the orientation of the projected geometry, not its proportions.

With aspect $a = W_d/H_d$ (display extent), vertical FOV $\theta$, $d=1/\tan(\theta/2)$, near/far distances $z_n,z_f>0$, and $C=I$ for identity orientation, the resulting right-handed, zero-to-one matrix **after** the Y flip is:

$$
P =
\begin{bmatrix}
d/a & 0 & 0 & 0 \\
0 & -d & 0 & 0 \\
0 & 0 & z_f/(z_n-z_f) & z_n z_f/(z_n-z_f) \\
0 & 0 & -1 & 0
\end{bmatrix}.
$$

If the clip coordinates are $(x_c,y_c,z_c,w_c)$, the perspective divide gives $(x_c/w_c,y_c/w_c,z_c/w_c)$, where $w_c=-z_{\mathrm{view}}$. A greater view distance reduces the projected X/Y magnitude for fixed view X/Y. View Z at `-0.1` maps to depth 0, and at `-200` maps to depth 1; the mapping between them is nonlinear. That is compatible with the active pipeline's depth clear of `1.0` and comparison `LESS`. Near and far must be positive with near less than far, and the display extent height must be nonzero for the aspect calculation.

For the positive viewport extents used by [`Pipeline::createGraphicsPipeline`](../../app/src/main/cpp/src/zenith/graphics/pipelines/pipeline.cpp#L94-L101), framebuffer coordinates before rasterization sample placement are:

$$
x_\mathrm{fb} = x_0 + W(1+x_\mathrm{ndc})/2,\qquad
y_\mathrm{fb} = y_0 + H(1+y_\mathrm{ndc})/2.
$$

The implementation uses origin `(0, 0)` and min/max depth `0` and `1`. The viewport makes NDC XY positions meaningful in the target image; it does not replace clipping or the perspective divide. For a rotated surface, `C` acts on NDC before this viewport mapping. Because the projection uses the display aspect and the viewport dimensions are the identity-oriented image extent (`W_i = H_d` and `H_i = W_d` for 90°/270°), the composed display has the same pixel scale on both axes. The image is not rendered with a stretched projection; it contains the display-oriented projection rotated into the image orientation.

### Worked vertex example

Take the first [quad vertex](../../app/src/main/cpp/src/zenith/core/components/renderable.cpp#L22-L27), `(-0.5, -0.5, 0)`, with the default `Transform` so `M` is identity. Use the source camera parameters, an **illustrative** display extent of `1600 × 900` (aspect `16/9`), an identity-oriented image extent of the same size, and identity orientation so $C=I$. This extent is an example, not a fixed engine setting or a measured viewport.

| Space | Coordinates (rounded) | Derivation |
| --- | --- | --- |
| Local and world | `(-0.5, -0.5, 0, 1)` | The default transform leaves the local point unchanged. |
| View | `(0.223607, 0.447214, -3.500000, 1)` | Dot the world position with the view basis and include the eye translation. |
| Clip | `(0.303657, -1.079669, 3.401701, 3.500000)` | Multiply by the above projection matrix at aspect `16/9`. |
| NDC | `(0.086759, -0.308477, 0.971915)` | Divide clip XYZ by clip W. |
| Framebuffer | approximately `(869.4, 311.2)` | Apply the positive `1600 × 900` viewport. These are continuous coordinates, not an assertion about which discrete samples are covered. |

This is the result for an identity model matrix. In the demo the animation callback can rotate the quad before the first model matrix is written. For a 90° transform on the same display, the image extent would be `900 × 1600`, but the projection aspect would remain `16/9` from the display extent; $C$ would rotate the clip XY by 90°, and the viewport would map the result into `900 × 1600`. The rotated image is composed back to `1600 × 900` without changing the projection's aspect.

### Per-frame upload and animation

After acquiring an image, waiting for its tracked graphics submission, and preparing the present fence, `Scene` invokes `onUpdate`. In [`Renderer::runFrames`](../../app/src/main/cpp/src/zenith/graphics/renderer.cpp#L257-L270), the callback borrows `"cube"` and uses:

$$
\Delta\theta_y = \operatorname{radians}(45^\circ)\,\Delta t,
$$

with `deltaTime` measured in seconds by the monotonic clock between callbacks, or from thread entry for the first callback. For a delta of `0.016 s`, the increment is `0.72°`, approximately `0.01257 rad`. This `45°/s` angular speed is independent of the camera's `45°` field of view.

`Scene::prepareDraws` then publishes the image's camera and each object's model matrix. [`UniformBuffer::updateCameraBuffer`](../../app/src/main/cpp/src/zenith/graphics/pipelines/shader.cpp#L63-L111) computes `view`, `proj`, and `clipTransform` once per image, and the scene's transform arena receives `Transform::getModelMatrix()` per draw before the draw is appended. Both updates cache their last inputs: the camera is skipped when the eye, target, aspect, near/far planes, or `clipTransform` are unchanged, and a transform slot is skipped when its matrix is byte-identical, so only animated objects write each frame. Set 0 selects the camera and set 2 the transform, with a dynamic offset per draw. The animation advances before the matrix calculation, and the coherent writes finish before the submission that consumes them, including the first draw for each image.

```mermaid
flowchart LR
    Eye["Fixed eye and display extent"]
    CameraMath["lookAt, display-aspect perspective with Y flip, then clipTransform"]
    Pose["Transform position, rotation and scale"]
    ModelMath["getModelMatrix"]
    CameraUBO["Camera UBO for i, set 0 binding 0"]
    ModelUBO["Transform UBO for i, set 2 binding 0"]
    VS["Vertex shader computes P times V times M times position"]
    Callback["onUpdate increments Y before matrix calculation"]
    Eye --> CameraMath --> CameraUBO --> VS
    Pose --> ModelMath --> ModelUBO --> VS
    Callback -->|"updates the pose for this draw"| Pose
```

The graph shows data dependencies, not device execution order. See [Descriptor Allocation](descriptors-and-shaders.md#writing-descriptors-and-replacing-components) for binding identity and [Frame Lifecycle](frame-lifecycle-and-synchronization.md#one-frame-through-the-source) for the CPU/GPU timeline.

## Vulkan Contract

| Stage | Preconditions and results |
| --- | --- |
| CPU model and view | Finite inputs and a valid camera basis yield world and view transforms. Transform order and matrix storage must match how GLSL consumes the values. |
| CPU projection | A nonzero display extent height, valid FOV, camera basis, and clipping distances yield the right-handed zero-to-one projection used here. The aspect must use the display extent; the viewport covers the identity-oriented image extent. |
| Pre-rotation | `preTransform` must be supported by the surface, `clipTransform` must correspond to the same transform, the image extent must describe the identity-oriented image, and the projection aspect must describe the display orientation. Keeping a positive viewport height while changing the Y correction changes framebuffer orientation. |
| CPU–shader handoff | Matrices must be laid out as the GLSL blocks expect, bound to valid ranges, and written in time for the consuming draw. `alignas(16)` does not publish data to the GPU or detect shader interface drift. |
| Clip and viewport | Vulkan uses the homogeneous clip coordinates from `gl_Position`. For the active depth convention, clip Z is in `[0, w]` for points that survive depth clipping. Perspective division and viewport mapping must match the pipeline's actual extent and depth range. |

See the [Vulkan specification on vertex post-processing](https://docs.vulkan.org/spec/latest/chapters/vertexpostproc.html), [VkViewport](https://docs.vulkan.org/refpages/latest/refpages/source/VkViewport.html), and Android's [Vulkan pre-rotation](https://developer.android.com/games/optimize/vulkan-prerotation) guidance.

## Inferred Intent

The split between model and camera matrices matches the separate descriptor sets and allows CPU-side owner changes without changing the shader expression. Using simple Euler TRS is transparent for the one-axis demo; rotation order matters once multiple axes are animated. A hard-coded stationary camera reduces the demo's input requirements, while building the projection from the display extent and applying the clip transform keeps the image and display orientations consistent without a composition pass.

## Known Issues and Validation

- The source correction for [audit finding 2](../TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them) can be checked by stopping in `Scene::prepareDraws` on the first use of each image and inspecting the camera and arena slots before submit.
- [Audit finding 8](../TECHNICAL_AUDIT.md#8-surface-setup-assumes-dimensions-and-transforms-that-may-not-apply) is addressed in source for aspect and pre-rotation. The first device run of the pre-rotation path produced stretched geometry; the projection was using the identity-oriented image extent for its aspect. The source now uses `displayExtent`, and device revalidation is pending. On a device that reports a non-identity `currentTransform`, compare the logged window/display/image extents, the composed image orientation, and the projection aspect against a known test extent. `VK_SUBOPTIMAL_KHR` can persist independently of this math; see [frame result handling](frame-lifecycle-and-synchronization.md#frame-result-handling-and-swapchain-recreation).
- [Audit finding 11](../TECHNICAL_AUDIT.md#11-ubos-are-per-object-but-camera-and-transform-sets-are-global-per-image) is addressed in source by per-component descriptor sets, so uploading distinct model matrices now binds each object to its own range. Device validation with two objects is pending.
- The worked example is a numerical check of the formulas on stated inputs. Device validation would need to inspect the packaged shader interface, verify the data available before draw, and compare actual geometry, orientation, and aspect with a known test extent, including the 90° case.

## Future Considerations

A scene camera could be shared across objects and recomputed only when its inputs change, while model changes remain per object. A cached projection would need invalidation on extent or transform changes. Both kinds of data would continue to use the same pre-submit publication boundary and GLSL transform order.
