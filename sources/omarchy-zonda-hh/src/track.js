.pragma library
// The track and its lights, straight and flat: the shaders bend them along the
// lap. swing() and climb() are the same curves as in the shaders.
var V = Qt.vector3d, U = Qt.vector2d;
var LAP = 6144, TURN = Math.PI * 2 / LAP;

// Each gives the place, its slope and its bend at s meters along the lap.
function wave(s, parts) {
    var y = 0, slope = 0, bend = 0;
    parts.forEach(function (p) {
        var w = p[1] * TURN, a = w * s + p[2];
        y += p[0] * Math.sin(a); slope += p[0] * w * Math.cos(a); bend -= p[0] * w * w * Math.sin(a);
    });
    return [y, slope, bend];
}
function swing(s) { return wave(s, [[60, 7, 0], [14, 17, 1.3], [3, 31, 4.1]]); }
function climb(s) { return wave(s, [[10, 5, .7], [2, 13, 2]]); }

function sheet() { return { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] }; }
// Far corners that no triangle uses: the shaders move the rest, and the scene
// must not leave it out for being where it was before.
function wide(m) {
    [-1, 1].forEach(function (s) { m.positions.push(V(s * 320, s * 120, s * 260)); m.normals.push(V(0, 1, 0)); m.uv0s.push(U(0, 0)); m.uv1s.push(U(0, 0)); });
    return m;
}
// Along the lap: close together by the car, further apart away from it.
function steps() {
    var out = [], x = -/*Q*/264/*q*//*T*/396/*t*/;
    while (x < /*Q*/268/*q*//*T*/400/*t*/) { out.push(x); x += 1 + Math.abs(x) * .035; }
    return out;
}
// A strip along the road for each pair of points of a profile [z, y].
function strips(profile, xs) {
    var m = sheet();
    for (var j = 0; j < profile.length - 1; ++j) {
        var a = profile[j], b = profile[j + 1], l = Math.hypot(b[0] - a[0], b[1] - a[1]), n = V(0, Math.abs(b[0] - a[0]) / l, (a[1] - b[1]) / l * Math.sign(b[0] - a[0] || 1)), first = m.positions.length;
        xs.forEach(function (x, i) {
            [a, b].forEach(function (p, k) { m.positions.push(V(x, p[1], p[0])); m.normals.push(n); m.uv0s.push(U(i, k)); m.uv1s.push(U(j, 0)); });
            if (i) { var o = first + i * 2; m.indexes.push(o - 2, o, o - 1, o - 1, o, o + 1); }
        });
    }
    return m;
}
// The road by the car, where its shadow falls, and the rest of it.
function road(near) {
    var profile = [], xs = steps(), by = 4.6;
    for (var i = 0; i <= 12; ++i) profile.push([-7 + i * 7 / 6, 0]);
    if (near) return wide(strips(profile, [-by].concat(xs.filter(function (x) { return Math.abs(x) < by - .2; }), [by])));
    var m = strips(profile, xs.filter(function (x) { return x < -by - .2; }).concat([-by])), ahead = strips(profile, [by].concat(xs.filter(function (x) { return x > by + .2; }))), first = m.positions.length;
    ["positions", "normals", "uv0s", "uv1s"].forEach(function (k) { m[k] = m[k].concat(ahead[k]); });
    ahead.indexes.forEach(function (k) { m.indexes.push(first + k); });
    return wide(m);
}
function walls() {
    var m = sheet();
    [-1, 1].forEach(function (s) {
        var w = strips([[6.92, 0], [7.02, .14], [7.14, .92], [7.44, .96], [7.60, .90], [7.62, -2.2]], steps()), first = m.positions.length;
        w.positions.forEach(function (p, i) { m.positions.push(V(p.x, p.y, s * p.z)); m.normals.push(V(w.normals[i].x, w.normals[i].y, s * w.normals[i].z)); });
        m.uv0s = m.uv0s.concat(w.uv0s); m.uv1s = m.uv1s.concat(w.uv1s);
        w.indexes.forEach(function (k) { m.indexes.push(first + k); });
    });
    return wide(m);
}
// The marks over the road, as the shaders know them: which stand, and in what color.
var GATE = 16;
function hash(n) {
    var x = (Math.floor(n * 256 + .5) + 0x9e3779b9) >>> 0;
    x ^= x >>> 16; x = Math.imul(x, 0x7feb352d); x ^= x >>> 15; x = Math.imul(x, 0x846ca68b); x ^= x >>> 16;
    return ((x >>> 0) >>> 8) / 16777216;
}
function mod(a, b) { return a - b * Math.floor(a / b); }
/*R*/function stands(k) { return hash(Math.floor(mod(k, LAP / GATE) / 12) + 3) < .42 || mod(k, 3) < .5; }/*r*//*V*/function stands(k) { return mod(k, 6) < .5; }/*v*//*T*/function stands(k) { return Math.abs(mod(k, 12) - 6) < .5; }/*t*/
// The marks to pick up, as the shaders know them: how far aside each is, 99 for none.
var COIN = 12;
function coin(k) {
    k = mod(k, LAP / COIN);
    var row = Math.floor(k / 8), j = k - row * 8, from = Math.floor(hash(row + 131) * 5) - 2, to = hash(row + 197) < .45 ? from : Math.floor(hash(row + 251) * 5) - 2, t = j / 5;
    return j > 5 || hash(row + 71) < .15 ? 99 : 1.9 * (from + (to - from) * t * t * (3 - 2 * t));
}
function mix(a, b, t) { return a.map(function (v, i) { return v + (b[i] - v) * t; }); }
function linear(c) { return [c.r, c.g, c.b].map(function (v) { return v * (v * (v * .305306011 + .682171111) + .012522878); }); }
function gas(c, light) {
    var top = Math.max(c[0], c[1], c[2], .05), hue = Math.max(0, Math.min(1, (1 - Math.min(c[0], c[1], c[2]) / top - .04) / .14)), soft = .78 - .23 * light;
    soft += (1 - soft) * hue * hue * (3 - 2 * hue);
    return c.map(function (v) { v /= top; var p = Math.pow(v, 1.7); return (p + (v - p) * .25) * soft; });
}
// The four gases of a theme, in the order the stretches of the lap take them.
function gases(t) {
    var hues = [linear(t.accent), linear(t.magenta), linear(t.cyan), mix(linear(t.red), linear(t.yellow), .25)];
    hues.light = t.light;
    return hues;
}
function tint(k, hues) {
    var b = mod(k, LAP / GATE) / 12, f = b - Math.floor(b), t = Math.max(0, Math.min(1, (f - .9) / .1));
    return gas(mix(hues[Math.floor(b) % 4], hues[(Math.floor(b) + 1) % 4], t * t * (3 - 2 * t)), hues.light);
}
// A grid whose uv0 says all there is to know; uv1 is the same for the whole piece.
function grid(m, rows, cols, u1, v1) {
    var first = m.positions.length;
    for (var i = 0; i <= rows; ++i) for (var j = 0; j <= cols; ++j) { m.positions.push(V(i / rows, j / cols, 0)); m.normals.push(V(0, 1, 0)); m.uv0s.push(U(i / rows, j / cols)); m.uv1s.push(U(u1, v1)); }
    for (i = 0; i < rows; ++i) for (j = 0; j < cols; ++j) { var a = first + i * (cols + 1) + j, b = a + cols + 1; m.indexes.push(a, b, a + 1, a + 1, b, b + 1); }
}
// What the lamps of the tail leave in the air: how high and how far aside each is.
function trails() {
    var m = sheet();
    [[.604, .724], [.490, .742]].forEach(function (l) { grid(m, 40, 2, l[0], l[1]); grid(m, 40, 2, l[0], -l[1]); });
    return wide(m);
}
/*D*/// n by n places at random, each with the ones after it: across, up and both.
function dice(n) {
    const one = new Uint8Array(n * n), all = new Uint8Array(n * n * 4);
    let seed = 0x2f6e2b1;
    for (let i = 0; i < one.length; ++i) {
        seed ^= seed << 13; seed ^= seed >>> 17; seed ^= seed << 5;
        one[i] = seed >>> 11;
    }
    for (let y = 0, k = 0; y < n; ++y)
        for (let x = 0; x < n; ++x) {
            const u = (x + 1) % n, v = (y + 1) % n * n;
            all[k++] = one[y * n + x]; all[k++] = one[y * n + u];
            all[k++] = one[v + x]; all[k++] = one[v + u];
        }
    return all.buffer;
}
/*d*/