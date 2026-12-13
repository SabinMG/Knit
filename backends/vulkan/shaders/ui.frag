#version 450
// Output = colour × texture(uv) × coverage (see knit::Vertex). Coverage is 1 for plain vertices;
// for shapes it comes from the rounded box's signed distance at the shape position.
// UI colours are sRGB-encoded; when the render target is an *_SRGB format the hardware encodes
// on write, so decode first to avoid double gamma.
layout(constant_id = 0) const bool kLinearOutput = false;

layout(set = 0, binding = 0) uniform sampler2D uTexture;

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vUv;
layout(location = 2) in vec2 vShapePos;
layout(location = 3) in vec2 vHalfSize;
layout(location = 4) in vec4 vRadii;
layout(location = 5) in float vBorder;
layout(location = 0) out vec4 outColor;

vec3 srgbToLinear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}

// Signed distance from p to a box of half-size b with corner radius r (negative inside).
float roundBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float coverage() {
    if (vHalfSize.x <= 0.0) return 1.0;
    vec2 p = vShapePos;
    // This quadrant's corner (y down): radii are top-left, top-right, bottom-right, bottom-left.
    float r = p.x < 0.0 ? (p.y < 0.0 ? vRadii.x : vRadii.w) : (p.y < 0.0 ? vRadii.y : vRadii.z);
    float c = clamp(0.5 - roundBox(p, vHalfSize, r), 0.0, 1.0);
    if (vBorder > 0.0) {
        vec2 inner = vHalfSize - vBorder;
        if (inner.x > 0.0 && inner.y > 0.0)
            c *= clamp(0.5 + roundBox(p, inner, max(r - vBorder, 0.0)), 0.0, 1.0);
    }
    return c;
}

void main() {
    vec4 c = vColor * texture(uTexture, vUv);
    c.a *= coverage();
    if (kLinearOutput) c.rgb = srgbToLinear(c.rgb);
    outColor = c;
}
