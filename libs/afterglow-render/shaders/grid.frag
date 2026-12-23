// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#version 440

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vColor;
layout(location = 2) flat in uint vKind;
layout(location = 3) in vec2 vLocal;
layout(location = 4) flat in vec4 vParams;
layout(location = 5) flat in vec2 vSize;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform Frame {
    vec2 viewport;
    float textGamma;
};

layout(binding = 1) uniform sampler2D grayAtlas;
layout(binding = 2) uniform sampler2D colorAtlas;

const uint KindSolid = 0u;
const uint KindGrayGlyph = 1u;
const uint KindColorGlyph = 2u;
const uint KindUndercurl = 3u;
const uint KindDotted = 4u;
const uint KindDashed = 5u;
const uint KindSubpixelGlyph = 6u;
const uint KindLinearGlyph = 7u;
const uint KindRedactBlur = 8u;

float redactHash(vec2 p, float seed)
{
    vec3 q = fract(vec3(p.xyx + seed * 0.13) * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

float redactSmoothNoise(vec2 p, float seed)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = redactHash(i, seed);
    float b = redactHash(i + vec2(1.0, 0.0), seed);
    float c = redactHash(i + vec2(0.0, 1.0), seed);
    float d = redactHash(i + vec2(1.0, 1.0), seed);
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec4 premul(vec4 c, float coverage)
{
    float a = c.a * coverage;
    return vec4(c.rgb * a, a);
}

void main()
{
    if (vKind == KindSolid) {
        fragColor = premul(vColor, 1.0);
    } else if (vKind == KindGrayGlyph) {
        fragColor = premul(vColor, pow(texture(grayAtlas, vUv / vec2(textureSize(grayAtlas, 0))).r, 1.0 / textGamma));
    } else if (vKind == KindLinearGlyph) {
        // Fixed densities (shade characters): no text gamma.
        fragColor = premul(vColor, texture(grayAtlas, vUv / vec2(textureSize(grayAtlas, 0))).r);
    } else if (vKind == KindSubpixelGlyph) {
        vec3 coverage = pow(texture(colorAtlas, vUv / vec2(textureSize(colorAtlas, 0))).rgb, vec3(1.0 / textGamma));
        fragColor = vec4(coverage * vColor.a, 0.0);
    } else if (vKind == KindColorGlyph) {
        fragColor = texture(colorAtlas, vUv / vec2(textureSize(colorAtlas, 0))) * vColor.a;
    } else if (vKind == KindUndercurl) {
        // vParams.x: line thickness, vParams.y: wavelength. Phase follows the
        // absolute x so adjacent runs join seamlessly.
        float thickness = vParams.x;
        float amplitude = max(0.0, (vSize.y - thickness) * 0.5);
        float centre = vSize.y * 0.5;
        float y = centre + amplitude * sin(gl_FragCoord.x * 6.2831853 / vParams.y);
        float d = abs(vLocal.y - y);
        fragColor = premul(vColor, clamp(thickness * 0.5 + 0.5 - d, 0.0, 1.0));
    } else if (vKind == KindRedactBlur) {
        // Frosted blur/mosaic over redacted cells: vParams = (cellW, cellH, seed, 0).
        // Zero information from the original text reaches this shader.
        float cw = max(2.0, vParams.x);
        float ch = max(2.0, vParams.y);
        float seed = vParams.z;
        vec2 uv = vLocal / max(vSize, vec2(1.0));
        // Coarse mosaic tiles snapped to whole framebuffer pixels, blended with smooth
        // blur lobes to resemble Gaussian-blurred text strokes.
        float tileSize = max(2.0, round(min(cw, ch) * 0.28));
        vec2 mosaicCoord = floor(vLocal / tileSize);
        float mosaic = redactHash(mosaicCoord, seed);
        vec2 blurCoord = vec2(vLocal.x / (cw * 0.55), vLocal.y / (ch * 0.42));
        float blurLobe = redactSmoothNoise(blurCoord, seed + 17.0);
        // Softly feathered text-height envelope so lines stay visually distinct.
        float vBand = smoothstep(0.04, 0.24, uv.y) * smoothstep(0.04, 0.22, 1.0 - uv.y);
        float hEdge = min(cw * 0.28, vSize.x * 0.25);
        float hBand = smoothstep(0.0, max(1.0, hEdge), vLocal.x)
            * smoothstep(0.0, max(1.0, hEdge), vSize.x - vLocal.x);
        float veil = 0.30 + 0.34 * blurLobe + 0.16 * mosaic;
        float coverage = clamp(veil * vBand * hBand, 0.0, 1.0);
        fragColor = premul(vColor, coverage);
    } else {
        // Dotted and dashed: vParams.x is the length of each on and off segment.
        float on = step(mod(gl_FragCoord.x, vParams.x * 2.0), vParams.x);
        fragColor = premul(vColor, on);
    }
}
