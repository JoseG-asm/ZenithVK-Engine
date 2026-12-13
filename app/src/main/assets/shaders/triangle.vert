#version 450

// mvp matrix uniform buffer object
layout(set = 0, binding = 0) uniform UniformBufferObject {
    mat4 view;
    mat4 proj;
} ubo;

// Per-object transform used by the traditional path: one dynamic offset per draw.
layout(std140, set = 2, binding = 0) uniform ObjectTransform {
    mat4 model;
} obj;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inTexCoord;

// Per-instance transform, read from the image transform arena bound as an instance vertex buffer.
// The engine writes the same matrices to that arena for both paths, so the traditional path can bind
// one instance and the instanced path bind the whole image with firstInstance at the group start.
layout(location = 3) in vec4 inInstance0;
layout(location = 4) in vec4 inInstance1;
layout(location = 5) in vec4 inInstance2;
layout(location = 6) in vec4 inInstance3;

layout(location = 0) out vec3 fragColor;
layout(location = 1) out vec2 fragTexCoord;

void main() {
    // Instanced draws carry a full matrix per instance; a one-instance draw carries the same matrix the
    // dynamic uniform block holds, so reading the attribute is correct for both paths.
    const mat4 model = mat4(inInstance0, inInstance1, inInstance2, inInstance3);
    gl_Position = ubo.proj * ubo.view * model * vec4(inPosition, 1.0);
    fragColor = inColor;
    fragTexCoord = inTexCoord;
}
