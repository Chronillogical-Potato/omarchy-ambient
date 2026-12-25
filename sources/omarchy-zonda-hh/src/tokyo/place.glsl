// Puts a piece whose own middle lies x meters ahead: `aside` meters off the middle of the
// road, turned with it. p is along it, up, and away from the road's middle.
vec2 heading(float x) { return normalize(vec2(1.0, middle(x + 1.0).x - middle(x - 1.0).x) * vec2(2.0, 1.0)); }
vec3 put(float x, vec3 p, vec2 t) { vec2 m = middle(x); return vec3(x + p.x * t.x - p.z * t.y, p.y + m.y, m.x + p.x * t.y + p.z * t.x); }
// Far ahead the town comes up out of the haze.
float risen(float x) { return smoothstep(285.0, 200.0, x); }
