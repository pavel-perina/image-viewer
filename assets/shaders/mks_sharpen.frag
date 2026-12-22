#version 440
// The last pass of Magic Kernel Sharp 2013: Sharp's weights -1/4, 3/2, -1/4 in each direction on
// the reduced picture, in display encoding, where a dip beside a dark edge is as visible as the
// peak beside a light one. In linear light the same weights take the dark side to black.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float sharpen;    // 0 when the kernel before has sharpened already, which is when enlarging
    float ditherStep; // one step of the output
    vec2 deviceSize;  // the view in device pixels
    vec2 texSize;     // the source, with a pixel more on each side than the view
    vec4 imageRect;   // left, top, right and bottom of the image in the view, from 0 to 1
};
layout(binding = 1) uniform sampler2D source;

// Triangular noise from -1 to 1 per channel, from the pixel's place: two of Dave Hoskins' hashes
// without sine, which stay random at any position and need no integers. Added before the output
// is rounded, a step wide, it turns bands into an even grain finer than the eye resolves.
vec3 hashed(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yxz + 33.33);
    return fract((p3.xxy + p3.yzz) * p3.zyx);
}

vec3 dither(vec2 p) {
    return hashed(p) + hashed(p + vec2(57.31, 19.17)) - 1.0;
}

void main() {
    if (qt_TexCoord0.x < imageRect.x || qt_TexCoord0.y < imageRect.y || qt_TexCoord0.x >= imageRect.z || qt_TexCoord0.y >= imageRect.w)
        discard;
    const vec2 texel = floor(qt_TexCoord0 * deviceSize) + 1.5;
    vec3 sum = textureLod(source, texel / texSize, 0.0).rgb;
    if (sharpen > 0.5) {
        sum *= 2.25;
        for (int side = -1; side <= 1; side += 2) {
            const float s = float(side);
            sum -= 0.375 * textureLod(source, (texel + vec2(s, 0.0)) / texSize, 0.0).rgb;
            sum -= 0.375 * textureLod(source, (texel + vec2(0.0, s)) / texSize, 0.0).rgb;
            sum += 0.0625 * textureLod(source, (texel + vec2(s, s)) / texSize, 0.0).rgb;
            sum += 0.0625 * textureLod(source, (texel + vec2(s, -s)) / texSize, 0.0).rgb;
        }
    }
    fragColor = vec4(clamp(sum, 0.0, 1.0) + dither(gl_FragCoord.xy) * ditherStep, 1.0) * qt_Opacity;
}
