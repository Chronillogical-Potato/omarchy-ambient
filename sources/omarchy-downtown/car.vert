VARYING vec3 lamp;

float hash(float n) { return fract(sin(n * 12.9898 + 1.7) * 43758.5453); }

void MAIN()
{
    float i = float(INSTANCE_INDEX);
    float a = hash(i), b = hash(i + 0.31), c = hash(i + 0.57);
    bool east = a < 0.5;
    float way = c < 0.5 ? -1.0 : 1.0;
    float road = (floor(b * 40.0) - 20.0) * 30.0 + 15.0;
    // A twentieth of them fly.
    float high = step(0.95, hash(i + 0.83));
    float speed = 26.0 + 30.0 * hash(i + 0.71) + high * 50.0;
    float reach = east ? 1200.0 : 960.0;
    float s = (fract(a * 7.0 + way * time * floor(speed / reach * 6283.1853 + 0.5) / 6283.1853) - 0.5) * reach;
    vec2 at = east ? vec2(s, road + way * 1.1) : vec2(road - way * 1.1, s);
    float y = mix(0.7, 74.0 + 30.0 * hash(i + 0.9), high);

    vec3 size = vec3(3.0, 0.9, 1.0) * mix(1.0, 1.5, high);
    vec3 v = VERTEX * 0.01 * size;
    if (!east) v = v.zyx;
    vec3 world = vec3(at.x, y, at.y) + v;

    float away = distance(at, outage.xy), age = time - outage.z;
    vec2 heading = east ? vec2(way, 0.0) : vec2(0.0, way);
    float coming = step(0.0, dot(heading, CAMERA_POSITION.xz - at));
    vec3 hue = mix(hueE.rgb, mix(ink.rgb, vec3(1.0), 0.5), coming);
    hue = mix(hue, hueC.rgb, high);
    lamp = mix(hue * 3.0, mix(ink.rgb, hue, 0.6), light);
    float far = smoothstep(420.0, 1350.0, distance(world, CAMERA_POSITION));
    vec3 haze = mix(sky.rgb * 0.55 + mix(hueB.rgb, hueA.rgb, 0.5) * 0.30, mix(vec3(1.0), sky.rgb, 0.5), light);
    lamp = mix(lamp, haze, far);
    POSITION = VIEWPROJECTION_MATRIX * vec4(world, 1.0);
}
