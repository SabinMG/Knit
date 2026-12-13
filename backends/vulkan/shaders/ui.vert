#version 450
// Knit vertex: pixel position, uv, RGBA8 colour (normalised by the vertex fetch).
layout(location = 0) in vec2 inPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;

// Pixels → clip space: clip = pos * scale + translate (y down, like Vulkan).
layout(push_constant) uniform PushConstants {
    vec2 scale;
    vec2 translate;
} pc;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUv;

void main() {
    vColor = inColor;
    vUv = inUv;
    gl_Position = vec4(inPos * pc.scale + pc.translate, 0.0, 1.0);
}
