// The logo and the name of Omarchy as omarchy.org/brand has them, side by side, in cells
// from their middle: 106 across and 19 up. How far inside their strokes a place is, how much of
// the pixel they cover, and what is lit for the music, a letter for each note.
float name_in(vec2 m) { return abs(m.x) < 45.0 && abs(m.y) < 14.0 ? (0.5 - textureLod(title, (m + vec2(45.5, 14.5)) / vec2(91.0, 29.0), 0.0).r) * 8.0 : -4.0; }
float mark_in(vec2 m) { m /= 1.26667; return max(abs(m.x), abs(m.y)) < 12.0 ? (0.5 - textureLod(outline, (m + 12.5) / 25.0, 0.0).r) * 10.1 : -4.0; }
float inside(vec2 m) { return m.x < -31.0 ? mark_in(m - vec2(-43.5, 0.0)) : name_in(m - vec2(12.5, 0.0)); }
// Down a sign: the logo upright on top, and the name below it, turned.
float inside_down(vec2 m) { return m.y > 31.0 ? mark_in(m - vec2(0.0, 43.5)) : name_in(vec2(-m.y - 12.5, m.x)); }
float stroke(float d, float cells) { float w = max(cells * 0.7, 0.12); return smoothstep(-w, w, d); }
float sung(float x) { return heard(floor(clamp((x - 12.5) / 81.0 + 0.5, 0.0, 0.999) * 7.0) / 7.0); }
// Its five bands of light, from the palest on top to the darkest.
vec3 banded(vec3 c, float y)
{
    float t = 0.5 - y / 19.0;
    return t < 0.263 ? mix(c, vec3(1.0), 0.66) : t < 0.368 ? mix(c, vec3(1.0), 0.34) : t < 0.579 ? c : t < 0.737 ? c * 0.68 : c * 0.44;
}
