#version 450
// Output = vertex colour × texture. UI colours are sRGB-encoded; when the render target is an
// *_SRGB format the hardware encodes on write, so decode first to avoid double gamma.
layout(constant_id = 0) const bool kLinearOutput = false;

layout(set = 0, binding = 0) uniform sampler2D uTexture;

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vUv;
layout(location = 0) out vec4 outColor;

vec3 srgbToLinear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}

void main() {
    vec4 c = vColor * texture(uTexture, vUv);
    if (kLinearOutput) c.rgb = srgbToLinear(c.rgb);
    outColor = c;
}
