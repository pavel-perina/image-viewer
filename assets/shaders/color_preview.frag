#version 440
// A colour edit over the image as shown, the same stages as applyColor in core/color_edit.cpp:
// white balance and exposure by a matrix on linear RGB, then tone in stops as a gain by the
// pixel's norm, a tone curve on the samples, lightness and chroma in Oklab, then a cube, from one
// lookup image made by colorLutImage: the cube's slices side by side, then a row per curve.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float cubeSize;      // 0 without a cube
    float chroma;        // gain on Oklab a and b
    float useTone;       // 1 to apply the tone curve
    float useLightness;  // 1 to apply the lightness curve
    vec4 domainMin;      // of the cube, R, G, B
    vec4 domainMax;
    float adjust;        // 0 passes the colours through, to be dithered
    float ditherStep;    // one step of the output, or 0 when another pass follows
    mat4 whiteMatrix;    // white balance on linear RGB, in its upper 3 x 3
    vec4 luminance;      // weights of R, G, B for the luminance of the picture's RGB
    float useWhite;      // 1 to apply white balance
    float cubeStrength;  // the cube's result mixed with its input, from 0 to 1
    float vibrance;      // -1 to 1, as vibrantChroma in core/color_edit.cpp
    float protectSkin;   // 1 to have vibrance act at a third on skin
    float useZones;      // 1 to apply tone in stops
    float brightestNorm; // 1 to read a pixel's tone from its brightest channel, 0 from luminance
    float linearInput;   // 1 when the source is linear light, unclipped, rather than encoded
    float linearOutput;  // 1 to hand linear light to a pass that encodes at its end
    float useBase;       // 1 when Clarity or Local read the base, and it is there
    float clarity;       // -1 to 1, as LocalTone in core/local_tone.h
    float areaContrast;  // the same
    float localAmount;   // 0 to 1
    vec4 baseMap;        // from qt_TexCoord0 to the image, 0 to 1: scale x, y, then offset x, y
    float useHaze;       // 1 when Haze is set and its map is there
    vec4 haze;           // as core/haze.cpp: strength, the floor of t, sparing of the sky, the gain
    vec4 airlight;       // the haze's colour in linear light
    float shoulderWhite; // what the shoulder brings back to white, 1 for none
    float ownColors;     // 1 when the picture's RGB is not the screen's, so the edit works in it
    mat4 toPicture;      // linear RGB of the screen to the picture's, in its upper 3 x 3
    mat4 toScreen;       // and back
    mat4 mixToSrgb;      // linear RGB of the picture to linear sRGB, for Oklab
    vec4 mixLow;         // colours to gray, as GrayMix in core/gray_mix.h: gains of the first four
    vec4 mixHigh;        // and of the last four, in stops
    vec4 baseMixLow;     // the same of the mix the base was made with
    vec4 baseMixHigh;
    float useMix;        // 1 to turn colours to gray first
    float useBaseMix;    // 1 when the base was made from a mix
    float darkAreas;     // -1 to 1, as LocalTone
    float lightAreas;
};
layout(binding = 1) uniform sampler2D source;
layout(binding = 2) uniform sampler2D lut;
layout(binding = 3) uniform sampler2D toneBase;  // a and b of the maps of mapAt, one below another

const int kCurveSamples = 256;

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

vec3 decode(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}

vec3 encode(vec3 c) {
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}

vec3 toOklab(vec3 c) {
    vec3 lms = vec3(0.4122214708 * c.r + 0.5363325363 * c.g + 0.0514459929 * c.b,
                    0.2119034982 * c.r + 0.6806995451 * c.g + 0.1073969566 * c.b,
                    0.0883024619 * c.r + 0.2817188376 * c.g + 0.6299787005 * c.b);
    lms = sign(lms) * pow(abs(lms), vec3(1.0 / 3.0));
    return vec3(0.2104542553 * lms.x + 0.7936177850 * lms.y - 0.0040720468 * lms.z,
                1.9779984951 * lms.x - 2.4285922050 * lms.y + 0.4505937099 * lms.z,
                0.0259040371 * lms.x + 0.7827717662 * lms.y - 0.8086757660 * lms.z);
}

vec3 fromOklab(vec3 lab) {
    vec3 lms = vec3(lab.x + 0.3963377774 * lab.y + 0.2158037573 * lab.z,
                    lab.x - 0.1055613458 * lab.y - 0.0638541728 * lab.z,
                    lab.x - 0.0894841775 * lab.y - 1.2914855480 * lab.z);
    lms = lms * lms * lms;
    return vec3(4.0767416621 * lms.x - 3.3077115913 * lms.y + 0.2309699292 * lms.z,
                -1.2684380046 * lms.x + 2.6097574011 * lms.y - 0.3413193965 * lms.z,
                -0.0041960863 * lms.x - 0.7034186147 * lms.y + 1.7076147010 * lms.z);
}

bool inGamut(vec3 c) {
    return all(greaterThanEqual(c, vec3(-1e-6))) && all(lessThanEqual(c, vec3(1.0 + 1e-6)));
}

// As intoGamut in core/color_edit.cpp: lightness clamped, then as much chroma as fits, by halving.
vec3 intoGamut(vec3 lab) {
    lab.x = clamp(lab.x, 0.0, 1.0);
    vec3 rgb = fromOklab(lab);
    if (inGamut(rgb)) {
        return rgb;
    }
    float low = 0.0;
    float high = 1.0;
    for (int i = 0; i < 12; ++i) {
        const float middle = (low + high) * 0.5;
        if (inGamut(fromOklab(vec3(lab.x, lab.yz * middle)))) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return fromOklab(vec3(lab.x, lab.yz * low));
}

// As maxChroma, skinWeight and vibrantChroma in core/color_edit.cpp.
float maxChroma(float L, float hue) {
    if (L <= 0.0 || L >= 1.0) {
        return 0.0;
    }
    const vec2 direction = vec2(cos(hue), sin(hue));
    float low = 0.0;
    float high = 0.4;
    for (int i = 0; i < 12; ++i) {
        const float middle = (low + high) * 0.5;
        if (inGamut(fromOklab(vec3(L, direction * middle)))) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return low;
}

float skinWeight(float chroma, float hueDegrees) {
    const float distance = abs(mod(hueDegrees - 50.0 + 180.0, 360.0) - 180.0);
    if (distance >= 30.0 || chroma >= 0.2) {
        return 0.0;
    }
    const float band = 0.5 * (1.0 + cos(3.14159265 * distance / 30.0));
    const float fade = chroma <= 0.12 ? 1.0 : 0.5 * (1.0 + cos(3.14159265 * (chroma - 0.12) / 0.08));
    return band * fade;
}

float vibrantChroma(float L, float chroma, float hue) {
    float v = vibrance;
    if (protectSkin > 0.5) {
        v *= 1.0 - (2.0 / 3.0) * skinWeight(chroma, degrees(hue));
    }
    const float most = maxChroma(L, hue);
    const float room = most > 0.0 ? clamp(1.0 - chroma / most, 0.0, 1.0) : 0.0;
    return v > 0.0 ? chroma * (1.0 + v * room) : chroma / (1.0 - v * (1.0 - room));
}

// As fitByChroma in core/white_balance.cpp: towards the gray of the same luminance until the
// colour fits.
vec3 fitByChroma(vec3 c) {
    const float gray = clamp(dot(c, luminance.rgb), 0.0, 1.0);
    float keep = 1.0;
    for (int i = 0; i < 3; ++i) {
        if (c[i] > 1.0) {
            keep = min(keep, (1.0 - gray) / (c[i] - gray));
        } else if (c[i] < 0.0) {
            keep = min(keep, gray / (gray - c[i]));
        }
    }
    return gray + (c - gray) * max(keep, 0.0);
}

// As shouldered in core/shoulder.cpp.
const float kShoulderKnee = 0.5;
const float kShoulderMix = 0.15;
vec3 shouldered(vec3 c) {
    if (shoulderWhite <= 1.0 || max(c.r, max(c.g, c.b)) <= kShoulderKnee) {
        return c;
    }
    const float room = 1.0 - kShoulderKnee;
    const float end = (shoulderWhite - kShoulderKnee) / room;
    const vec3 mixed = mix(c, vec3(dot(c, luminance.rgb)), kShoulderMix);
    const vec3 t = max(mixed - kShoulderKnee, 0.0) / room;
    const vec3 pressed = kShoulderKnee + room * t * (1.0 + t / (end * end)) / (1.0 + t);
    const vec3 shaped = mix(mixed, pressed, step(kShoulderKnee, mixed));
    return (shaped - kShoulderMix * dot(shaped, luminance.rgb)) / (1.0 - kShoulderMix);
}

float curveAt(int row, float x) {
    const float position = clamp(x, 0.0, 1.0) * float(kCurveSamples - 1);
    const int i = min(int(position), kCurveSamples - 2);
    return mix(texelFetch(lut, ivec2(i, row), 0).r, texelFetch(lut, ivec2(i + 1, row), 0).r, position - float(i));
}

// As ToneGains in core/color_edit.cpp: the gain for a norm, by its log2 along the row.
const float kToneLowStops = -16.0;
const float kToneHighStops = 8.0;
const int kToneSamples = 4096;  // kLutToneSamples in ui/color_lut.h
float toneGain(int row, float norm) {
    const float stops = norm > 0.0 ? log2(norm) : kToneLowStops;
    const float position = clamp((stops - kToneLowStops) / (kToneHighStops - kToneLowStops), 0.0, 1.0) * float(kToneSamples - 1);
    const int i = min(int(position), kToneSamples - 2);
    return mix(texelFetch(lut, ivec2(i, row), 0).r, texelFetch(lut, ivec2(i + 1, row), 0).r, position - float(i));
}

// As core/local_tone.cpp: the log domain with its floor, the base read between the grid's places
// for the pixel's own value, and what the pixel takes from Local and Clarity.
const float kToneBaseFloor = 100.0;
const float kStopsPerUnit = 6.658211;  // log2(1 + kToneBaseFloor)
float logDomain(float y) {
    return log2(1.0 + kToneBaseFloor * max(y, 0.0)) / kStopsPerUnit;
}
float stopsOfLogDomain(float v) {
    return log2(max((exp2(v * kStopsPerUnit) - 1.0) / kToneBaseFloor, 1e-6));
}
// The coefficients of a map at a place: the base of the picture as it came, the haze's darkness, the
// base of the gray its colours are mixed to, or the wide base.
const int kBaseMap = 0;
const int kHazeMap = 1;
const int kMixedBaseMap = 2;
const int kAreaMap = 3;  // the wide surroundings of the base that detail is measured by
const int kSurroundMap = 4;  // how light the surroundings are, for Dark areas and Light areas
vec2 mapAt(vec2 uv, int map) {
    const ivec2 size = ivec2(textureSize(toneBase, 0).x, textureSize(toneBase, 0).y / 5);
    const vec2 f = clamp(uv * vec2(size) - 0.5, vec2(0.0), vec2(size - 1));
    const ivec2 i0 = min(ivec2(f), max(size - 2, ivec2(0)));
    const ivec2 i1 = min(i0 + 1, size - 1);
    const vec2 t = f - vec2(i0);
    const ivec2 below = ivec2(0, map * size.y);
    const vec2 top = mix(texelFetch(toneBase, i0 + below, 0).rg, texelFetch(toneBase, ivec2(i1.x, i0.y) + below, 0).rg, t.x);
    const vec2 bottom = mix(texelFetch(toneBase, ivec2(i0.x, i1.y) + below, 0).rg, texelFetch(toneBase, i1 + below, 0).rg, t.x);
    return mix(top, bottom, t.y);
}

// As bentGain in core/local_tone.cpp.
float bentGain(float exposure, float tone) {
    return tone >= 1.0 ? 1.0 : exposure / (1.0 + max(tone, 0.0) * (exposure - 1.0));
}

// As dehazed in core/haze.cpp, before the gain.
const float kSkyTolerance = 0.4;
vec3 dehazed(vec3 c, float darkness) {
    float t = clamp(1.0 - haze.x * clamp(darkness, 0.0, 1.0), haze.y, 1.0 / haze.y);
    if (haze.x > 0.0 && haze.z > 0.0) {
        const vec3 d = c - airlight.rgb;
        t += (1.0 - t) * min(haze.z, 1.0) * exp(-dot(d, d) / (2.0 * kSkyTolerance * kSkyTolerance));
    }
    return max((c - airlight.rgb) / t + airlight.rgb, 0.0) * haze.w;
}
float localContrast(float logY, float base, float area, float baseStops, float stops) {
    const float d = (logY - base) * kStopsPerUnit;
    const float detail = d * d * d / (d * d + 0.0004);  // kClarityNoiseStops squared
    const float m = baseStops + 2.5;                     // kClarityMiddleStops
    const float weight = exp(-m * m / 8.0);              // kClarityWidthStops 2
    const float areas = (areaContrast > 0.0 ? 2.0 : 1.0) * areaContrast  // kAreaMost
                        * exp(-m * m / 24.5) * (base - area) * kStopsPerUnit;  // kAreaWidthStops 3.5
    const float areaTone = exp2(max(baseStops, stops - 0.5));  // kAreaTextureStops
    return clamp(clarity * weight * detail + log2(bentGain(exp2(clamp(areas, -2.0, 2.0)), areaTone)), -2.0, 2.0);  // kClarityMostStops
}

// As areasGain in core/local_tone.cpp, which names the numbers.
float areasPlace(float linear) {
    const float y = clamp(linear, 1e-5, 1.0 - 1e-5);
    return log(y / (1.0 - y));
}
float areasGain(float tone, float surroundings) {
    const float around = encode(vec3(clamp(surroundings, 0.0, 1.0))).r;
    const float dark = darkAreas * max(0.0, 1.0 - around / 0.56);
    const float light = lightAreas * max(0.0, (around - 0.15) / 0.85);
    float move = 3.0 * dark + 1.7 * light;
    const float distance = areasPlace(tone) - areasPlace(surroundings);
    if (dark > 0.0) {
        move += 0.65 * dark * distance;
    }
    if (light > 0.0) {
        const float before = clamp(surroundings, 1e-5, 1.0 - 1e-5);
        const float after = before * bentGain(exp(1.7 * light), before);
        const float lost = clamp(pow(before / after, 5.0 / 12.0) * (1.0 - before) / (1.0 - after), 1.0, 3.0);
        move += (lost - 1.0) * distance / (1.0 + distance * distance);
    }
    return bentGain(exp(move), tone);
}

// As mixedGray in core/gray_mix.cpp, in two steps: the place of a colour, then its gains.
const float kMixHues[8] = float[8](29.0, 60.0, 100.0, 140.0, 195.0, 255.0, 300.0, 340.0);
struct MixPlace {
    float gray;
    float presence;
    float next;  // the share of the second slider
    int first;
};
MixPlace mixPlace(vec3 linear) {
    const vec3 lab = toOklab(mat3(mixToSrgb) * linear);
    const float s = clamp((length(lab.yz) / (max(lab.x, 0.0) + 0.05) - 0.01) / 0.11, 0.0, 1.0);
    MixPlace place = MixPlace(lab.x * lab.x * lab.x, s * s * (3.0 - 2.0 * s), 0.0, 0);
    if (place.presence <= 0.0) {
        return place;
    }
    float hue = degrees(atan(lab.z, lab.y));
    if (hue < 0.0) {
        hue += 360.0;
    }
    if (hue < kMixHues[0]) {
        hue += 360.0;
    }
    int i = 7;
    while (i > 0 && hue < kMixHues[i]) {
        --i;
    }
    const float end = i == 7 ? kMixHues[0] + 360.0 : kMixHues[i + 1];
    place.first = i;
    place.next = 0.5 * (1.0 - cos(3.14159265 * clamp((hue - kMixHues[i]) / (end - kMixHues[i]), 0.0, 1.0)));
    return place;
}
float mixStops(int i, vec4 low, vec4 high) { return i < 4 ? low[i] : high[i - 4]; }
float mixedGray(MixPlace p, vec4 low, vec4 high) {
    if (p.presence <= 0.0) {
        return p.gray;
    }
    const float stops = mix(mixStops(p.first, low, high), mixStops((p.first + 1) % 8, low, high), p.next);
    return p.gray * exp2(stops * p.presence);
}

vec3 cubeAt(ivec3 p, int n) {
    return texelFetch(lut, ivec2(p.r + p.b * n, p.g), 0).rgb;
}

// Tetrahedral, with the cases in the order ColorCube uses.
vec3 throughCube(vec3 c, int n) {
    vec3 f = clamp((c - domainMin.rgb) / (domainMax.rgb - domainMin.rgb), 0.0, 1.0) * float(n - 1);
    const ivec3 i = min(ivec3(f), ivec3(n - 2));
    f -= vec3(i);
    const vec3 c000 = cubeAt(i, n);
    const vec3 c111 = cubeAt(i + ivec3(1, 1, 1), n);
    vec3 first;
    vec3 second;
    vec3 w;
    if (f.r >= f.g) {
        if (f.g >= f.b) {
            first = cubeAt(i + ivec3(1, 0, 0), n); second = cubeAt(i + ivec3(1, 1, 0), n); w = f.rgb;
        } else if (f.r >= f.b) {
            first = cubeAt(i + ivec3(1, 0, 0), n); second = cubeAt(i + ivec3(1, 0, 1), n); w = f.rbg;
        } else {
            first = cubeAt(i + ivec3(0, 0, 1), n); second = cubeAt(i + ivec3(1, 0, 1), n); w = f.brg;
        }
    } else {
        if (f.b >= f.g) {
            first = cubeAt(i + ivec3(0, 0, 1), n); second = cubeAt(i + ivec3(0, 1, 1), n); w = f.bgr;
        } else if (f.b >= f.r) {
            first = cubeAt(i + ivec3(0, 1, 0), n); second = cubeAt(i + ivec3(0, 1, 1), n); w = f.gbr;
        } else {
            first = cubeAt(i + ivec3(0, 1, 0), n); second = cubeAt(i + ivec3(1, 1, 0), n); w = f.grb;
        }
    }
    return c000 + w.x * (first - c000) + w.y * (second - first) + w.z * (c111 - second);
}

void main() {
    const vec4 sampled = texture(source, qt_TexCoord0);
    if (sampled.a <= 0.0) {
        fragColor = vec4(0.0);
        return;
    }
    vec3 c = sampled.rgb / sampled.a;
    // Linear input is encoded once, where the first stage that works on encoded values needs it.
    bool encoded = linearInput < 0.5;
    // The edit works in the picture's own RGB, as applying does: a colour the picture holds but the
    // screen does not is then neither fitted nor measured as if it were out of range.
    const bool own = adjust > 0.5 && ownColors > 0.5;
    if (own) {
        c = mat3(toPicture) * (encoded ? decode(clamp(c, 0.0, 1.0)) : c);
        encoded = false;
    }
    const int n = adjust > 0.5 ? int(cubeSize + 0.5) : 0;
    const bool local = useBase > 0.5;
    const bool hazy = useHaze > 0.5;
    const bool mixing = useMix > 0.5;
    if (adjust > 0.5 && (useWhite > 0.5 || useZones > 0.5 || local || hazy || mixing)) {
        // What lies past white in linear input is still there for exposure and tone.
        vec3 linear = encoded ? decode(clamp(c, 0.0, 1.0)) : c;
        const vec2 place = qt_TexCoord0 * baseMap.xy + baseMap.zw;
        const float pictureLogY = logDomain(dot(luminance.rgb, linear));
        const vec2 pictureMap = hazy || (local && useBaseMix < 0.5) ? mapAt(place, kBaseMap) : vec2(0.0);
        const float pictureBase = pictureMap.x * pictureLogY + pictureMap.y;
        // Detail is what the light as it came has against its base: both of the picture, or both of
        // the gray by the mix the base was made with, which may be a moment behind the one shown.
        float logY = pictureLogY;
        float base = pictureBase;
        if (local && useBaseMix > 0.5) {
            logY = logDomain(mixedGray(mixPlace(linear), baseMixLow, baseMixHigh));
            const vec2 mixedMap = mapAt(place, kMixedBaseMap);
            base = mixedMap.x * logY + mixedMap.y;
        }
        // Haze first, while there is colour to know it by.
        if (hazy) {
            const vec2 darkness = mapAt(place, kHazeMap);
            linear = dehazed(linear, darkness.x * pictureBase + darkness.y);  // through the base, as in core
        }
        if (mixing) {
            linear = vec3(mixedGray(mixPlace(linear), mixLow, mixHigh));
        }
        if (useWhite > 0.5) {
            linear = mat3(whiteMatrix) * linear;
        }
        // Nothing is clipped before tone has used it.
        const float norm = brightestNorm > 0.5 ? max(linear.r, max(linear.g, linear.b)) : dot(luminance.rgb, linear);
        if (local) {
            // The zones and Contrast by the base's tone, Blacks by the pixel's, then Clarity.
            const float ratio = stopsOfLogDomain(base) - stopsOfLogDomain(logY);
            if (useZones > 0.5) {
                linear *= toneGain(n + 3, norm * exp2(localAmount * ratio));
                const float toned = brightestNorm > 0.5 ? max(linear.r, max(linear.g, linear.b)) : dot(luminance.rgb, linear);
                linear *= toneGain(n + 4, toned);
            }
            if (clarity != 0.0 || areaContrast != 0.0) {
                const vec2 areaMap = areaContrast != 0.0 ? mapAt(place, kAreaMap) : vec2(1.0, 0.0);
                linear *= exp2(localContrast(logY, base, areaMap.x * base + areaMap.y, log2(max(norm, 1e-9)) + ratio,
                                             log2(max(norm, 1e-9))));
            }
            if (darkAreas != 0.0 || lightAreas != 0.0) {
                const vec2 surroundMap = mapAt(place, kSurroundMap);
                linear *= areasGain(norm, norm * exp2(stopsOfLogDomain(surroundMap.x * logY + surroundMap.y) - stopsOfLogDomain(logY)));
            }
        } else if (useZones > 0.5) {
            linear *= toneGain(n + 2, norm);
        }
        c = encode(clamp(fitByChroma(shouldered(linear)), 0.0, 1.0));
        encoded = true;
    }
    if (!encoded) {
        c = encode(clamp(c, 0.0, 1.0));
    }
    if (adjust > 0.5 && useTone > 0.5) {
        c = vec3(curveAt(n, c.r), curveAt(n, c.g), curveAt(n, c.b));
    }
    if (adjust > 0.5 && (useLightness > 0.5 || chroma != 1.0 || vibrance != 0.0)) {
        vec3 lab = toOklab(decode(clamp(c, 0.0, 1.0)));
        if (useLightness > 0.5) {
            lab.x = curveAt(n + 1, lab.x);
        }
        lab.yz *= chroma;
        const float c0 = length(lab.yz);
        if (vibrance != 0.0 && c0 > 1e-7) {
            lab.yz *= vibrantChroma(lab.x, c0, atan(lab.z, lab.y)) / c0;
        }
        c = encode(clamp(intoGamut(lab), 0.0, 1.0));
    }
    if (n >= 2) {
        c = mix(c, throughCube(c, n), cubeStrength);
    }
    c = clamp(c, 0.0, 1.0);
    if (own) {
        c = clamp(mat3(toScreen) * decode(c), 0.0, 1.0);
        if (linearOutput < 0.5) {
            c = encode(c);
        }
    } else if (linearOutput > 0.5) {
        c = decode(c);
    }
    if (ditherStep > 0.0) {
        c += dither(gl_FragCoord.xy) * ditherStep;
    }
    fragColor = vec4(c * sampled.a, sampled.a) * qt_Opacity;
}
