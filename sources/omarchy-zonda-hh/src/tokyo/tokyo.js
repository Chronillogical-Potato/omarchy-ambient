.pragma library
// Tokyo, piece by piece: straight and flat here, put in place by the shaders.
var V = Qt.vector3d, U = Qt.vector2d;

function sheet() { return { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] }; }
// Far corners that no triangle uses: the shaders move the rest.
function wide(m) { [-1, 1].forEach(function (s) { put(m, V(s * 420, s * 160, s * 300), V(0, 1, 0), U(0, 0), U(-1, 0)); }); return m; }
function put(m, p, n, uv, kind) { m.positions.push(p); m.normals.push(n); m.uv0s.push(uv); m.uv1s.push(kind); return m.positions.length - 1; }
function face(m, a, b, c, d, n, kind) {
    var i = put(m, a, n, U(0, 0), kind); put(m, b, n, U(1, 0), kind); put(m, c, n, U(1, 1), kind); put(m, d, n, U(0, 1), kind);
    m.indexes.push(i, i + 1, i + 2, i, i + 2, i + 3);
}
// A box from (x0, y0, z0) to (x1, y1, z1). uv0 goes across each face and up it, as it reads from outside.
function block(m, x0, y0, z0, x1, y1, z1, k, l) {
    var q = U(k, l || 0);
    face(m, V(x0, y0, z0), V(x0, y0, z1), V(x0, y1, z1), V(x0, y1, z0), V(-1, 0, 0), q);
    face(m, V(x1, y0, z1), V(x1, y0, z0), V(x1, y1, z0), V(x1, y1, z1), V(1, 0, 0), q);
    face(m, V(x1, y0, z0), V(x0, y0, z0), V(x0, y1, z0), V(x1, y1, z0), V(0, 0, -1), q);
    face(m, V(x0, y0, z1), V(x1, y0, z1), V(x1, y1, z1), V(x0, y1, z1), V(0, 0, 1), q);
    face(m, V(x0, y1, z0), V(x0, y1, z1), V(x1, y1, z1), V(x1, y1, z0), V(0, 1, 0), q);
    face(m, V(x0, y0, z1), V(x0, y0, z0), V(x1, y0, z0), V(x1, y0, z1), V(0, -1, 0), q);
    return m;
}
// One of 1 by 1 by 1, standing on the ground, its front to -z.
function house() { return wide(block(sheet(), -.5, 0, 0, .5, 1, 1, 0)); }
// Slices of a shape along x; the shaders find its normals.
function loft(m, slices, kind, closed) {
    var first = m.positions.length, n = slices[0].length;
    slices.forEach(function (s, i) {
        s.forEach(function (p, j) {
            put(m, V(p[0], p[1], p[2]), V(0, 1, 0), U(i, j), kind);
            if (i && j) { var k = first + i * n + j, l = k - n; m.indexes.push(l - 1, l, k, l - 1, k, k - 1); }
        });
    });
    if (closed) [0, slices.length - 1].forEach(function (i) { for (var j = 1; j < n - 1; ++j) m.indexes.push(first + i * n, first + i * n + j, first + i * n + j + 1); });
    return m;
}
// The gate of a shrine over the whole road. Kinds: 0 lacquer, 1 the black of its feet and
// its roof, 2 the tablet.
function torii() {
    var m = sheet();
    [-1, 1].forEach(function (s) {
        [[-9, -1.2, .80, 1], [-1.2, 10.6, .62, 0]].forEach(function (p) {
            var a = [], b = [];
            for (var i = 0; i <= 12; ++i) { var g = i / 12 * Math.PI * 2, c = Math.cos(g), d = Math.sin(g); a.push([c * p[2], p[0], s * (9.5 - p[0] * .045) + d * p[2]]); b.push([c * p[2] * .92, p[1], s * (9.5 - p[1] * .045) + d * p[2] * .92]); }
            loft(m, [a, b], U(p[3], 0));
        });
    });
    block(m, -.30, 8.1, -11.2, .30, 8.95, 11.2, 0);
    // The two beams on top, that rise to their ends.
    [[10.6, .75, .52, 12.0, 0], [11.35, .70, .78, 13.0, 1]].forEach(function (b) {
        var s = [];
        for (var i = 0; i <= 14; ++i) {
            var k = i / 7 - 1, z = k * (b[3]), y = b[0] + 1.15 * Math.pow(Math.abs(k), 2.6);
            s.push([[-b[2], y, z], [-b[2] * 1.12, y + b[1], z], [b[2] * 1.12, y + b[1], z], [b[2], y, z], [-b[2], y, z]]);
        }
        loft(m, s, U(b[4], 0), true);
    });
    block(m, -.42, 8.75, -.95, .42, 10.75, .95, 2);
    return wide(m);
}
// The green signs of the expressway on their frame. Kinds: 0 steel, 1 a panel (uv1.y which).
function gantry() {
    var m = sheet();
    [-1, 1].forEach(function (s) { block(m, -.22, -1, s * 8.35 - .22, .22, 9.0, s * 8.35 + .22, 0); });
    block(m, -.16, 6.55, -8.4, .16, 6.85, 8.4, 0); block(m, -.16, 8.7, -8.4, .16, 9.0, 8.4, 0);
    [-1, 1].forEach(function (s, i) { block(m, -.40, 6.3, s * 3.45 - 3.1, -.26, 9.4, s * 3.45 + 3.1, 1, i); });
    return wide(m);
}
// A bullet train, 100 m of it, its rail at y = 0. uv0.x is how far into its nose.
function train() {
    var xs = [], m = sheet(), most = 50;
    for (var i = 0; i <= 10; ++i) xs.push(-most + 11 * Math.pow(i / 10, 1.6));
    for (var x = -36; x <= 36; x += 4) xs.push(x);
    for (i = 10; i >= 0; --i) xs.push(most - 11 * Math.pow(i / 10, 1.6));
    loft(m, xs.map(function (x) {
        var t = Math.min(1, (most - Math.abs(x)) / 11), high = .75 + 2.75 * Math.pow(t, .62), w = 1.55 * Math.pow(Math.min(1, .16 + t * 1.15), .55), out = [];
        for (var j = 0; j <= 12; ++j) { var g = -.30 + (Math.PI + .60) * j / 12, c = Math.cos(g), s = Math.sin(g); out.push([x, .35 + (high - .35) * Math.max(0, Math.sign(s) * Math.pow(Math.abs(s), .62)), w * Math.sign(c) * Math.pow(Math.abs(c), .5)]); }
        return out;
    }), U(0, 0), true);
    return wide(m);
}
// The tower: struts from end to end, each a strip that the shader turns to the eye. The
// normal is the way to its other end, uv0 (its side, 0 at one end and 1 at the other), uv1 (how thick, how high).
function tower() {
    var m = sheet(), rows = 15;
    function half(h) { return .128 * Math.pow(1 - h, 2.1) + .0065; }
    function strut(a, b, w) {
        var d = V(b[0] - a[0], b[1] - a[1], b[2] - a[2]), i = m.positions.length;
        [[a, -1, 0], [a, 1, 0], [b, 1, 1], [b, -1, 1]].forEach(function (c) { put(m, V(c[0][0], c[0][1], c[0][2]), d, U(c[1], c[2]), U(w, c[0][1])); });
        m.indexes.push(i, i + 1, i + 2, i, i + 2, i + 3);
    }
    var levels = [];
    for (var i = 0; i <= rows; ++i) levels.push(.90 * (1 - Math.pow(1 - i / rows, 1.25)));
    for (i = 0; i < rows; ++i) {
        var a = levels[i], b = levels[i + 1], p = half(a), q = half(b);
        [[1, 1], [1, -1], [-1, -1], [-1, 1]].forEach(function (c, j, all) {
            var n = all[(j + 1) % 4];
            strut([c[0] * p, a, c[1] * p], [c[0] * q, b, c[1] * q], 1.6);
            strut([c[0] * q, b, c[1] * q], [n[0] * q, b, n[1] * q], .8);
            strut([c[0] * p, a, c[1] * p], [n[0] * q, b, n[1] * q], .7); strut([n[0] * p, a, n[1] * p], [c[0] * q, b, c[1] * q], .7);
        });
    }
    strut([0, .90, 0], [0, 1, 0], 1.2);
    // Its two decks.
    [[.435, .052, 9], [.462, .050, 9], [.740, .024, 6]].forEach(function (d) { strut([-d[1], d[0], 0], [d[1], d[0], 0], d[2]); strut([0, d[0], -d[1]], [0, d[0], d[1]], d[2]); });
    return wide(m);
}
// A rival: a wedge with flat faces. Kinds: 0 the body, 1 a wheel (uv0.x from its middle), 2 the wing.
function rival() {
    var m = sheet();
    loft(m, [[-2.14, .90, .36, .86, .66, .87], [-2.02, .98, .22, .94, .68, .96], [-1.40, 1.0, .15, .95, .66, 1.06], [-.70, .97, .15, .90, .60, 1.19], [.10, .96, .15, .85, .60, 1.13], [.80, .97, .15, .79, .66, .83], [1.45, .97, .15, .69, .60, .72], [2.02, .90, .19, .54, .44, .55], [2.16, .74, .28, .43, .34, .44]].map(function (s) {
        var x = s[0], w = s[1], l = s[2], b = s[3], g = s[4], t = s[5], h = l + (b - l) * .52;
        return [[x, l, -w * .92], [x, h, -w], [x, b, -w * .94], [x, t, -g], [x, t, g], [x, b, w * .94], [x, h, w], [x, l, w * .92]];
    }), U(0, 0), true);
    [[1.34, .33], [-1.36, .35]].forEach(function (w) {
        [-1, 1].forEach(function (s) {
            var c = put(m, V(w[0], w[1], s * 1.0), V(0, 0, s), U(0, 0), U(1, 0)), n = 14, first = m.positions.length;
            for (var i = 0; i <= n; ++i) {
                var a = i / n * Math.PI * 2, x = w[0] + Math.cos(a) * w[1], y = w[1] + Math.sin(a) * w[1];
                put(m, V(x, y, s * 1.0), V(0, 0, s), U(1, a), U(1, 0)); put(m, V(x, y, s * .70), V(Math.cos(a), Math.sin(a), 0), U(1.2, a), U(1, 0));
                if (i) { var k = first + i * 2; m.indexes.push(c, k - 2, k, k - 2, k - 1, k + 1, k - 2, k + 1, k); }
            }
        });
    });
    block(m, -2.20, 1.20, -.95, -1.86, 1.235, .95, 2);
    [-1, 1].forEach(function (s) { block(m, -2.02, .92, s * .60 - .02, -1.90, 1.21, s * .60 + .02, 2); });
    return wide(m);
}
// The line that ends a lap: a screen over the road (kind 0) and its shadow on the ground (1).
function line() {
    var m = sheet();
    face(m, V(0, 6.2, -7), V(0, 6.2, 7), V(0, 9.0, 7), V(0, 9.0, -7), V(-1, 0, 0), U(0, 0));
    face(m, V(-2, .03, -7), V(-2, .03, 7), V(2, .03, 7), V(2, .03, -7), V(0, 1, 0), U(1, 0));
    return wide(m);
}
function flat() { var m = sheet(); face(m, V(-1, 0, -1), V(-1, 0, 1), V(1, 0, 1), V(1, 0, -1), V(0, 1, 0), U(0, 0)); return wide(m); }
