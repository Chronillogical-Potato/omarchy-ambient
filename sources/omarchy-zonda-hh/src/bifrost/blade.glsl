// The bridge hangs from a pair of blades every 96 m, halfway between two marks. How far
// out from the edge and how high one is, from its foot in the sea (0) to its tip (1).
vec2 blade(float t) { return vec2(1.9 + 5.2 * sin(t * 2.35) * t, -14.0 + 50.0 * t); }
float pylon(int i) { return (floor(here.x / 96.0) + float(i / 2) - 3.0) * 96.0 + 48.0 - here.x; }
// Far ahead they rise out of the haze.
float risen(float x) { return smoothstep(262.0, 190.0, x); }
