VARYING vec3 world;
VARYING vec3 turned;
VARYING vec3 own;   // across and up in meters from its middle, 1 on its face, 0 on an edge
VARYING vec4 which; // its number, half its width, half its height, 1 on a roof
VARYING float along; // how far ahead

@common
@street
@place
@haze
// The big signs, one every 48 m, by turns on each side: over the street where the house is tall
// enough to hang them from, on its roof where it is not.
void MAIN()
{
    float i = floor(here.x / 48.0) + outwards(INSTANCE_INDEX), s = mod(i, 2.0) < 0.5 ? 1.0 : -1.0, x = i * 48.0 + 36.0 - here.x, k = i * 2.0 + 1.0;
    vec2 f = front(k, s), t = heading(x);
    bool roof = f.y < 19.0;
    vec2 size = roof ? vec2(17.0, 5.0) : vec2(10.0, 3.1);
    float up = roof ? f.y - 0.2 : 11.8 + 3.0 * hash(mod(k, LAP / LOT) + side_(s) + 77.0), from = roof ? f.x + 0.4 : f.x - size.x + 0.2;
    world = put(x, vec3(VERTEX.x * 0.7, up + VERTEX.y * size.y, s * (from + VERTEX.z * size.x)), t);
    turned = vec3(NORMAL.x * t.x - NORMAL.z * s * t.y, NORMAL.y, NORMAL.x * t.y + NORMAL.z * s * t.x);
    // To be read from left to right on both faces.
    float across = (VERTEX.z - 0.5) * size.x * s * (NORMAL.x > 0.0 ? -1.0 : 1.0);
    own = vec3(across, (VERTEX.y - 0.5) * size.y, abs(NORMAL.x));
    which = vec4(hash(mod(k, LAP / LOT) + side_(s) + 1700.0), size * 0.5, roof ? 1.0 : 0.0);
    along = x;
    POSITION = !mine(x) ? vec4(2.0, 2.0, 2.0, 1.0) : VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
