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
// A slab of glass, 1 high and 0.4 wide, cut on the slant at its top; its faces look to +x
// and -x. uv0 is the place on the face, uv1.x 1 on its edges.
function slab() {
    var m = sheet(), o = [[-.2, 0], [.2, 0], [.2, 1], [-.2, .86]], w = .022;
    [1, -1].forEach(function (s) {
        var first = m.positions.length;
        o.forEach(function (p) { put(m, V(s * w, p[1], p[0]), V(s, 0, 0), U(p[0], p[1]), U(0, s)); });
        m.indexes.push(first, first + 1, first + 2, first, first + 2, first + 3);
    });
    o.forEach(function (p, i) {
        var q = o[(i + 1) % 4], n = unit(V(0, p[0] - q[0], q[1] - p[1])), first = m.positions.length;
        [[p, w], [q, w], [q, -w], [p, -w]].forEach(function (c) { put(m, V(c[1], c[0][1], c[0][0]), n, U(c[0][0], c[0][1]), U(1, 0)); });
        m.indexes.push(first, first + 1, first + 2, first, first + 2, first + 3);
    });
    return wide(m);
}
// Nine stays ahead of a blade and nine behind: x along one, y across it, z which one.
function stays() {
    var m = sheet();
    for (var k = -9; k <= 9; ++k) if (k) {
        var first = m.positions.length;
        for (var i = 0; i <= 5; ++i) {
            [-1, 1].forEach(function (y) { put(m, V(i / 5, y, k), V(0, 1, 0), U(0, 0), U(0, 0)); });
            if (i) { var l = first + i * 2; m.indexes.push(l - 2, l - 1, l + 1, l - 2, l + 1, l); }
        }
    }
    return wide(m);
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
// Grimnismal 44, "Bilrost of bridges, the ash Yggdrasil of trees", as it would have been
// written then, and the name of the place this road leads to: "umarki".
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
