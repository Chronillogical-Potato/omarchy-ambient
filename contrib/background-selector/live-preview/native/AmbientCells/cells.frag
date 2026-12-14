#version 440
layout(location = 0) in vec2 texCoord;
layout(location = 1) in vec4 color;
layout(location = 2) in vec2 localPos;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 skewParams;
};
layout(binding = 1) uniform sampler2D atlas;
// Single-channel Grayscale8/R8 atlas carries coverage in .r across all GL/GLES/RHI
// backends; analytical slanted-edge clip replaces the second mask draw pass.
void main() {
    float cov = texture(atlas, texCoord).r;
    if (skewParams.z != 0.0 && skewParams.y > 0.0) {
        float t = clamp(localPos.y / skewParams.y, 0.0, 1.0);
        float k = abs(skewParams.z);
        float xL = skewParams.z > 0.0 ? k * (1.0 - t) : k * t;
        float xR = skewParams.z > 0.0 ? skewParams.x - k * t : skewParams.x - k * (1.0 - t);
        float edge = min(localPos.x - xL, xR - localPos.x);
        cov *= smoothstep(-skewParams.w, skewParams.w, edge);
    }
    fragColor = color * cov;
}
