#version 440
layout(location = 0) in vec2 texCoord;
layout(location = 1) in vec4 color;
layout(location = 2) in vec2 localPos;
layout(location = 0) out vec4 fragColor;
// cells.vert declares only the block's first three members: the scene graph
// sizes the shared buffer from the larger stage.
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 skewParams;   // width, height, signed skew, slanted-edge AA half-width
    vec4 borderColor;  // premultiplied
    vec4 borderParams; // stroke width, AA half-width, 1 / slope of the slanted edges
};
layout(binding = 1) uniform sampler2D atlas;
// Single-channel Grayscale8/R8 atlas carries coverage in .r across all GL/GLES/RHI
// backends; analytical slanted-edge clip replaces the second mask draw pass.
// The background quad alone carries a negative texture coordinate: it counts as
// fully covered and is the only quad that paints the stroke, so a translucent
// border is laid down once however many cells cross it.
void main() {
    bool background = texCoord.x < 0.0;
    float cov = background ? 1.0 : texture(atlas, texCoord).r;
    float w = skewParams.x;
    float h = skewParams.y;
    float t = h > 0.0 ? clamp(localPos.y / h, 0.0, 1.0) : 0.0;
    float k = abs(skewParams.z);
    float xL = skewParams.z > 0.0 ? k * (1.0 - t) : k * t;
    float xR = skewParams.z > 0.0 ? w - k * t : w - k * (1.0 - t);
    float edge = min(localPos.x - xL, xR - localPos.x);
    vec4 c = color * cov;
    if (borderParams.x > 0.0) {
        // Perpendicular distance to the nearest of the four edges.
        float d = min(edge * borderParams.z, min(localPos.y, h - localPos.y));
        float stroke = 1.0 - smoothstep(borderParams.x - borderParams.y, borderParams.x + borderParams.y, d);
        c *= 1.0 - stroke;
        if (background) c += borderColor * (qt_Opacity * stroke);
    }
    if (skewParams.z != 0.0 && skewParams.y > 0.0)
        c *= smoothstep(-skewParams.w, skewParams.w, edge);
    fragColor = c;
}
