VARYING vec2 spot;
VARYING vec3 toLight;
VARYING vec4 stance;
VARYING vec3 dye0;
VARYING vec3 dye1;
VARYING vec3 dye2;
VARYING vec3 dye3;
VARYING vec3 dye4;
VARYING vec3 dye5;

// The theme's colors in a circle, as deep as they go.
vec3 deep_(vec3 c) { float low = min(c.r, min(c.g, c.b)), high = max(c.r, max(c.g, c.b)); return mix(max(c - low * 0.80, 0.0) * high / max(high - low * 0.80, 0.05), c * 0.96, light * 0.35); }
void MAIN()
{
    // All of the picture, whatever its shape: 1 is half its height.
    spot = VERTEX.xy * 0.02 * vec2(aspect, 1.0);
    toLight = normalize(vec3(-0.45 + 0.3 * lean.x, 0.65 + 0.3 * lean.y, 0.62));
    // How the picture lies on the plane: a turn with its size, or where the middle of the fan is.
    float a = model > 1.5 ? 0.10 * sin(time * 0.043) : 0.35 + 0.15 * sin(time * 0.037);
    stance = vec4(model > 2.5 ? vec2(0.25 * sin(time * 0.05), 0.15 * sin(time * 0.07)) : vec2(cos(a), sin(a)) * (model > 1.5 ? 1.1 : 0.62), 0.0, 0.0);
    dye0 = deep_(hueR.rgb); dye1 = deep_(hueY.rgb); dye2 = deep_(hueG.rgb); dye3 = deep_(hueC.rgb); dye4 = deep_(hueB.rgb); dye5 = deep_(hueM.rgb);
    POSITION = vec4(VERTEX.x * 0.02, VERTEX.y * 0.02 * NDC_Y_UP, 0.0, 1.0);
}
