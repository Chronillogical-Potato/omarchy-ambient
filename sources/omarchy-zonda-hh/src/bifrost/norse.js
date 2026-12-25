.pragma library
// What stands by the bridge of the gods: straight and flat here, bent by the shaders.
var V = Qt.vector3d, U = Qt.vector2d;

function sheet() { return { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] }; }
// Far corners that no triangle uses: the shaders move the rest.
function wide(m) {
    [-1, 1].forEach(function (s) { put(m, V(s * 320, s * 120, s * 260), V(0, 1, 0), U(0, 0), U(-1, 0)); });
    return m;
}
function put(m, p, n, uv, kind) { m.positions.push(p); m.normals.push(n); m.uv0s.push(uv); m.uv1s.push(kind); return m.positions.length - 1; }
function unit(v) { var l = Math.sqrt(v.x * v.x + v.y * v.y + v.z * v.z) || 1; return V(v.x / l, v.y / l, v.z / l); }
// A sheet of places at(u, v), its normals from its neighbours. uv0 is (u, v).
function patch(m, nu, nv, kind, at, flip) {
    var first = m.positions.length, d = 1e-3;
    for (var j = 0; j <= nv; ++j) for (var i = 0; i <= nu; ++i) {
        var u = i / nu, v = j / nv, p = at(u, v), a = at(Math.min(1, u + d), v), b = at(Math.max(0, u - d), v), c = at(u, Math.min(1, v + d)), e = at(u, Math.max(0, v - d));
        var x = V(a.x - b.x, a.y - b.y, a.z - b.z), y = V(c.x - e.x, c.y - e.y, c.z - e.z), n = unit(V(x.y * y.z - x.z * y.y, x.z * y.x - x.x * y.z, x.x * y.y - x.y * y.x));
        put(m, p, flip ? V(-n.x, -n.y, -n.z) : n, U(u, v), kind);
        if (i && j) { var k = first + j * (nu + 1) + i, l = k - nu - 1; m.indexes.push(l - 1, l, k, l - 1, k, k - 1); }
    }
    return m;
}
// A tube along line(t), as thick as thick(t).
function tube(m, around, along, kind, line, thick, flat) {
    return patch(m, around, along, kind, function (u, t) {
        var d = 1e-3, a = line(Math.min(1, t + d)), b = line(Math.max(0, t - d)), c = line(t), w = unit(V(a.x - b.x, a.y - b.y, a.z - b.z));
        var s = Math.abs(w.z) > .95 ? unit(V(-w.y, w.x, 0)) : unit(V(w.y, -w.x, 0)), q = V(w.y * s.z - w.z * s.y, w.z * s.x - w.x * s.z, w.x * s.y - w.y * s.x), r = thick(t), g = u * Math.PI * 2, x = Math.cos(g) * r, y = Math.sin(g) * r * (flat || 1);
        return V(c.x + s.x * x + q.x * y, c.y + s.y * x + q.y * y, c.z + s.z * x + q.z * y);
    });
}
// (around, along) for what a shader rolls up and bends.
function roll(around, along) { return wide(patch(sheet(), around, along, U(0, 0), function (u, v) { return V(u, v, 0); })); }

// A curtain on both sides of the road: x along it, y from its foot (0) to its top (1), z the side.
function curtains() {
    var m = sheet(), xs = [], x = -264, rows = [0, .06, .16, .32, .52, .74];
    while (x < 268) { xs.push(x); x += 1 + Math.abs(x) * .03; }
    [-1, 1].forEach(function (s) {
        var first = m.positions.length;
        xs.forEach(function (x, i) {
            rows.forEach(function (y, j) {
                put(m, V(x, y, s), V(0, 0, s), U(0, 0), U(0, 0));
                if (i && j) { var k = first + i * rows.length + j, l = k - rows.length; m.indexes.push(l - 1, l, k, l - 1, k, k - 1); }
            });
        });
    });
    return wide(m);
}
// A rune stone, 1 high and 0.6 wide, its faces to +x and -x, on a stack of rock (kind 1).
function stone() {
    var m = sheet();
    [1, -1].forEach(function (s) {
        patch(m, 14, 22, U(0, s), function (u, y) {
            var k = u * 2 - 1, top = 1 - .10 * k * k - .06 * k, w = .27 * (1 - .16 * y) * (1 - Math.pow(Math.max(0, (y - .72) / .28), 2.6) * .62) * (1 + .03 * Math.sin(y * 9)), t = .085 * Math.pow(Math.max(0, 1 - Math.pow(Math.abs(k), 5)), .5) * Math.pow(Math.max(0, 1 - Math.pow(y, 9)), .5);
            return V(s * t, y * top, k * w);
        }, s < 0);
    });
    patch(m, 20, 12, U(1, 0), function (u, v) {
        var a = u * Math.PI * 2, e = 1 - v, r = v < .10 ? v / .10 * .46 : .46 + .20 * Math.pow((v - .10) / .9, 1.3) + .05 * Math.sin(a * 3 + v * 9) + .035 * Math.sin(a * 5 - v * 17);
        return V(Math.cos(a) * r, .02 - 3.4 * Math.max(0, v - .07) + (v < .10 ? .03 * Math.sin(a * 2) : 0), Math.sin(a) * r);
    });
    return wide(m);
}
// A long ship, 22 m from stem to stern, its bow to +x. Kinds: 0 the hull, 1 the sail, 2 spars and stems, 3 shields.
function ship() {
    var m = sheet();
    function keel(k) { return -1.1 + 1.9 * Math.pow(Math.abs(k), 4); }
    function gunwale(k) { return .55 + 1.7 * Math.pow(Math.abs(k), 3); }
    function beam(k) { return 2.35 * Math.pow(Math.max(0, 1 - Math.pow(Math.abs(k), 2.4)), .8); }
    [1, -1].forEach(function (s) {
        patch(m, 30, 8, U(0, s), function (u, v) {
            var k = u * 2 - 1, y = keel(k) + (gunwale(k) - keel(k)) * v;
            return V(k * 10.2, y, s * (beam(k) * Math.pow(v, .5) + .04));
        }, s > 0);
        for (var i = 0; i < 9; ++i) {
            var x = -4.8 + i * 1.2, k = x / 10.2, y = gunwale(k) - .22, z = beam(k) + .12, c = put(m, V(x, y, s * (z + .16)), V(0, 0, s), U(0, 0), U(3, i)), first = m.positions.length;
            for (var j = 0; j <= 12; ++j) { var a = j / 12 * Math.PI * 2; put(m, V(x + Math.cos(a) * .56, y + Math.sin(a) * .56, s * z), unit(V(Math.cos(a) * .4, Math.sin(a) * .4, s)), U(Math.cos(a), Math.sin(a)), U(3, i)); if (j) m.indexes.push(c, first + j - 1, first + j); }
        }
    });
    // The deck.
    patch(m, 14, 2, U(2, 0), function (u, v) { var k = (u * 2 - 1) * .92; return V(k * 10.2, gunwale(k) - .42, (v * 2 - 1) * beam(k) * .94); }, true);
    // Both ends rise and curl; the one ahead ends in a head.
    [1, -1].forEach(function (s) {
        tube(m, 8, 34, U(2, s), function (t) {
            if (t < .5) { var q = t / .5; return V(s * (9.0 + 2.1 * q - .5 * q * q * q), .2 + 4.6 * Math.pow(q, 1.35), 0); }
            var w = (t - .5) / .5, a = w * (s > 0 ? 4.6 : 7.6), r = .95 * (1 - .72 * w);
            return V(s * (10.6 - .95 + Math.cos(a) * r - .0), 4.8 + Math.sin(a) * r, 0);
        }, function (t) { return .30 - .17 * t + (s > 0 && t > .90 ? .16 * Math.sin((t - .90) / .10 * Math.PI) : 0); }, .7);
    });
    tube(m, 7, 4, U(2, 0), function (t) { return V(.3, -.4 + 11.4 * t, 0); }, function (t) { return .17 - .07 * t; });
    tube(m, 6, 4, U(2, 0), function (t) { return V(.55, 10.0, (t * 2 - 1) * 5.0); }, function (t) { return .11; });
    // The sail, full of wind.
    patch(m, 14, 12, U(1, 0), function (u, v) {
        var k = u * 2 - 1, h = v, full = 1.9 * (1 - k * k * .8) * Math.sin(Math.PI * Math.min(1, .12 + h * .80));
        return V(.6 + full, 2.5 + 7.4 * h, k * (4.5 + .3 * h));
    });
    return m;
}
// A raven: a body like a spindle and two wings that the shader beats. uv0.x is how far out on the wing.
function raven() {
    var m = sheet();
    tube(m, 7, 14, U(0, 0), function (t) { return V(.34 - t * .72, .03 * Math.sin(t * 3), 0); }, function (t) { return t < .22 ? .012 + .045 * Math.pow(t / .22, .7) : t < .75 ? .057 + .03 * Math.sin((t - .22) / .53 * Math.PI) : .057 * (1 - .4 * (t - .75) / .25); }, .8);
    // The tail, a wedge.
    patch(m, 4, 2, U(2, 0), function (u, v) { var k = u * 2 - 1; return V(-.34 - v * (.26 - .10 * k * k), .0, k * (.03 + .11 * v)); });
    [1, -1].forEach(function (s) {
        patch(m, 12, 3, U(1, s), function (u, v) {
            var front = .16 + .10 * Math.sin(u * 2.6) - .26 * u * u, chord = (.30 - .06 * u) * (1 - Math.pow(u, 5) * .75), notch = u > .55 ? .035 * Math.sin(u * 60) * v : 0;
            return V(front - v * (chord + notch), .015 * (1 - v), s * (.04 + u * .74));
        });
    });
    return m;
}
// The letters of the Vikings (the sixteen of the younger row), as strokes in a box 0.6 wide and 1 high.
var RUNES = {
    u: [[.12, 0, .12, 1], [.12, 1, .50, .68], [.50, .68, .50, 0]],
    r: [[.12, 0, .12, 1], [.12, 1, .50, .77], [.50, .77, .12, .50], [.12, .50, .52, 0]],
    k: [[.14, 0, .14, 1], [.14, .42, .52, .94]],
    i: [[.30, 0, .30, 1]],
    a: [[.30, 0, .30, 1], [.08, .38, .52, .62]],
    s: [[.14, 1, .14, .42], [.14, .42, .48, .66], [.48, .66, .48, 0]],
    t: [[.30, 0, .30, 1], [.30, 1, .05, .70], [.30, 1, .55, .70]],
    b: [[.12, 0, .12, 1], [.12, 1, .48, .76], [.48, .76, .12, .52], [.12, .52, .48, .26], [.48, .26, .12, 0]],
    m: [[.30, 0, .30, 1], [.30, .48, .05, .92], [.30, .48, .55, .92]],
    l: [[.20, 0, .20, 1], [.20, 1, .50, .70]],
    ":": [[.30, .28, .30, .36], [.30, .64, .30, .72]]
};
// Grimnismal 44, "Bilrost of bridges, the ash Yggdrasil of trees", as a carver would have
// written it, and the name of the place this road leads to: "umarki".
var TEXT = "bilrust:brua:askr:uktrasils:umarki:";
function strokes() {
    var out = [];
    for (var i = 0; i < TEXT.length; ++i) RUNES[TEXT[i]].forEach(function (s) { out.push([i + .2 + s[0], s[1], i + .2 + s[2], s[3]]); });
    return out;
}

// n by n places at random, each with the ones after it: across, up and both.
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

// As gas() in the shaders: a color without its grey, softer where there is none.
function bows(colors, light) {
    const line = v => v <= .04045 ? v / 12.92 : Math.pow((v + .055) / 1.055, 2.4), step = (a, b, x) => { const t = Math.min(Math.max((x - a) / (b - a), 0), 1); return t * t * (3 - 2 * t); };
    return colors.map(function (q) {
        const c = [line(q.r), line(q.g), line(q.b)], most = Math.max(c[0], c[1], c[2], .05), hue = 1 - Math.min(c[0], c[1], c[2]) / most, pale = .78 - .23 * light, much = pale + (1 - pale) * step(.04, .18, hue);
        return c.map(v => (.75 * Math.pow(v / most, 1.7) + .25 * v / most) * much);
    });
}
// Four of them from the one at `from`, as the columns of a matrix.
function columns(m, all, from) {
    const c = [0, 1, 2, 3].map(i => all[(from + i) % 6]);
    m.m11 = c[0][0]; m.m12 = c[1][0]; m.m13 = c[2][0]; m.m14 = c[3][0];
    m.m21 = c[0][1]; m.m22 = c[1][1]; m.m23 = c[2][1]; m.m24 = c[3][1];
    m.m31 = c[0][2]; m.m32 = c[1][2]; m.m33 = c[2][2]; m.m34 = c[3][2];
    return m;
}
