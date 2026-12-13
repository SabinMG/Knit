#version 450
// Knit vertex (see knit::Vertex): pixel position, uv, RGBA8 colour (normalised by the vertex
// fetch), and the shape fields: position from the centre, half-size, corner radii, border.
// Plain (non-shape) vertices have half-size 0.
layout(location = 0) in vec2 inPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inShapePos;
layout(location = 4) in vec2 inHalfSize;
layout(location = 5) in vec4 inRadii;
layout(location = 6) in float inBorder;

// Pixels → clip space: clip = pos * scale + translate (y down, like Vulkan).
layout(push_constant) uniform PushConstants {
    vec2 scale;
    vec2 translate;
} pc;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUv;
layout(location = 2) out vec2 vShapePos;
layout(location = 3) out vec2 vHalfSize;
layout(location = 4) out vec4 vRadii;
layout(location = 5) out float vBorder;

void main() {
    vColor = inColor;
    vUv = inUv;
    vShapePos = inShapePos;
    vHalfSize = inHalfSize;
    vRadii = inRadii;
    vBorder = inBorder;
    gl_Position = vec4(inPos * pc.scale + pc.translate, 0.0, 1.0);
}
