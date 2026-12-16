#version 440
// One selector card in a single pass: no layer, no FBO, no mask item.
//
// The card is a parallelogram (skew != 0) that morphs into a rounded rectangle
// (skew -> 0, radius -> 10). Its photo is cover-cropped here exactly like
// Image.PreserveAspectCrop, an optional hi-res copy cross-fades over it, a dim
// tint and an inner stroke go on top, and the edges are anti-aliased
// analytically. No fwidth(): the GLSL ES 100 variant needs no extension.
//
// Every color uniform is premultiplied; MorphCard.qml passes vector4d values.
// The output is premultiplied, as the scene graph blends it.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 cardSize;      // item size in logical pixels
    vec2 texSize;       // decoded size of src
    vec2 heroTexSize;   // decoded size of heroSrc (texSize while it falls back to src)
    float skew;         // horizontal lean in px; > 0 puts the top-left corner at x = skew
    float radius;       // corner radius in px
    float borderWidth;  // inner stroke in px, 0 for none
    float aa;           // half the anti-aliasing ramp in px: 0.5 / devicePixelRatio
    vec4 borderColor;
    vec4 dimColor;      // tint over the photo; alpha is its strength
    vec4 bgColor;       // the card while no photo is ready
    float heroMix;      // 0 = src only, 1 = heroSrc only
    float hasTex;       // 0 draws bgColor, 1 draws the photo
    // Normalized atlas rectangles (xy offset, zw size) Qt fills in because
    // MorphCard sets supportsAtlasTextures; (0, 0, 1, 1) for a standalone texture.
    vec4 qt_SubRect_src;
    vec4 qt_SubRect_heroSrc;
};

layout(binding = 1) uniform sampler2D src;
layout(binding = 2) uniform sampler2D heroSrc;

// The part of a texture of size tex that PreserveAspectCrop shows on the card.
vec2 coverUv(vec2 uv, vec2 tex) {
    vec2 card = max(cardSize, vec2(1.0));
    vec2 t = max(tex, vec2(1.0));
    float scale = max(card.x / t.x, card.y / t.y);
    vec2 visible = card / (t * scale);
    return (vec2(1.0) - visible) * 0.5 + uv * visible;
}

// Signed distance to the sheared rounded box: negative inside. Shearing makes
// the slanted edges' horizontal distance longer than the perpendicular one by
// slope; dividing it out keeps the anti-aliasing ramp one device pixel wide.
float cardDistance(vec2 p) {
    vec2 c = p - cardSize * 0.5;
    float h = max(cardSize.y, 1.0);
    float k = clamp(skew, -cardSize.x, cardSize.x);
    vec2 q = vec2(c.x + k * c.y / h, c.y);
    vec2 halfSize = vec2(max(cardSize.x - abs(k), 0.0), cardSize.y) * 0.5;
    float r = clamp(radius, 0.0, min(halfSize.x, halfSize.y));
    float slope = sqrt(1.0 + (k / h) * (k / h));
    vec2 d = abs(q) - halfSize + vec2(r);
    d.x /= slope;
    return length(max(d, vec2(0.0))) + min(max(d.x, d.y), 0.0) - r;
}

// Coverage of a shape whose distance is d: 1 inside, 0 outside, a ramp of
// 2 * aa across the edge.
float coverage(float d) {
    return clamp(0.5 - d / (2.0 * max(aa, 0.0001)), 0.0, 1.0);
}

void main() {
    vec2 p = qt_TexCoord0 * cardSize;
    float d = cardDistance(p);
    float inside = coverage(d);

    vec2 uvSrc = qt_SubRect_src.xy + qt_SubRect_src.zw * coverUv(qt_TexCoord0, texSize);
    vec2 uvHero = qt_SubRect_heroSrc.xy + qt_SubRect_heroSrc.zw * coverUv(qt_TexCoord0, heroTexSize);
    vec4 photo = mix(texture(src, uvSrc), texture(heroSrc, uvHero), clamp(heroMix, 0.0, 1.0));
    vec4 base = mix(bgColor, photo, clamp(hasTex, 0.0, 1.0));
    base = dimColor + base * (1.0 - dimColor.a);

    // The stroke lies inside the outline: covered where d > -borderWidth.
    float stroke = borderWidth > 0.0 ? coverage(-(d + borderWidth)) : 0.0;
    vec4 color = mix(base, borderColor, stroke);

    fragColor = color * (inside * qt_Opacity);
}
