.pragma library
// The temple, one mesh: columns, steps, roof and what fell off them. uv0.y is
// 0 for plain stone and 2 for the carved bands, along which uv0.x runs.
function build() {
    var V = Qt.vector3d, U = Qt.vector2d, pos = [], nor = [], uv = [], idx = [], seed = 5;
    var rnd = function () { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };
    // Balls for the fish to go around.
    var solid = [];
    var turn = function (v, r) {
        // Around z, then around y.
        var x = v.x * Math.cos(r.z) - v.y * Math.sin(r.z), y = v.x * Math.sin(r.z) + v.y * Math.cos(r.z);
        return V(x * Math.cos(r.y) + v.z * Math.sin(r.y), y, -x * Math.sin(r.y) + v.z * Math.cos(r.y));
    };
    var none = V(0, 0, 0);

    // A fluted shaft from y0 to y1; `broken` tilts and tears its top.
    function drum(at, r, y0, y1, taper, rot, broken) {
        var N = 80, M = 7, first = pos.length;
        for (var m = 0; m <= M; ++m) for (var k = 0; k <= N; ++k) {
            var a = k / N * Math.PI * 2, f = Math.abs(Math.sin(a * 10)), t = m / M;
            var rad = r * (1 - taper * t + 0.02 * Math.sin(t * 3.1)) * (0.90 + 0.10 * f);
            var y = y0 + (y1 - y0) * t;
            if (m === M && broken) y += broken * (Math.sin(a + 1) * 0.8 + 0.35 * Math.sin(a * 5) + 0.25 * Math.sin(a * 11));
            pos.push(at.plus(turn(V(Math.cos(a) * rad, y, Math.sin(a) * rad), rot)));
            // The hollow of each flute turns away from the middle.
            var tilt = Math.cos(a * 10) * Math.sign(Math.sin(a * 10)) * -0.75, c = Math.cos(a + tilt), s = Math.sin(a + tilt);
            nor.push(turn(V(c, 0, s), rot)); uv.push(U(0, 0));
            if (m < M && k < N) { var p = first + m * (N + 1) + k, q = p + N + 1; idx.push(p, q, p + 1, p + 1, q, q + 1); }
        }
        // Its ends.
        [0, M].forEach(function (m) {
            var c = pos.length, up = m ? 1 : -1;
            pos.push(at.plus(turn(V(0, m ? y1 - (broken || 0) * 0.5 : y0, 0), rot))); nor.push(turn(V(0, up, 0), rot)); uv.push(U(0, 0));
            for (var k = 0; k <= N; k += 2) { pos.push(pos[first + m * (N + 1) + k]); nor.push(turn(V(0, up, 0), rot)); uv.push(U(0, 0)); }
            for (var j = 0; j < N / 2; ++j) idx.push(c, c + 1 + j, c + 2 + j);
        });
    }
    function box(at, s, rot, carved) {
        rot = rot || none;
        [[0, 0, 1], [0, 0, -1], [1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0]].forEach(function (f) {
            var n = V(f[0], f[1], f[2]), a = Math.abs(f[1]) ? V(1, 0, 0) : V(0, 1, 0).crossProduct(n), b = n.crossProduct(a), c = pos.length;
            [[-1, -1], [1, -1], [1, 1], [-1, 1]].forEach(function (q) {
                var p = n.plus(a.times(q[0])).plus(b.times(q[1]));
                p = V(p.x * s.x / 2, p.y * s.y / 2, p.z * s.z / 2);
                pos.push(at.plus(turn(p, rot))); nor.push(turn(n, rot));
                uv.push(U(at.x + at.z + a.dotProduct(p), carved && !f[1] ? 2 : 0));
            });
            idx.push(c, c + 1, c + 2, c, c + 2, c + 3);
        });
    }
    function column(x, z, base, h, r, broken) {
        box(V(x, base + 0.5, z), V(r * 2.9, 1.0, r * 2.9));
        drum(V(x, 0, z), r * 1.22, base + 1.0, base + 1.9, -0.05, none, 0);
        drum(V(x, 0, z), r, base + 1.9, base + h - (broken ? 0 : 2.6), 0.16, none, broken);
        if (!broken) {
            drum(V(x, 0, z), r * 0.88, base + h - 2.6, base + h - 1.2, -0.45, none, 0);
            box(V(x, base + h - 0.6, z), V(r * 2.8, 1.2, r * 2.8));
        }
        for (var y = base + 2; y < base + h; y += r * 1.8) solid.push(Qt.vector4d(x, y, z, r * 1.5));
    }
    // Three steps up to the floor.
    var back = -34, top = 4.2;
    for (var s = 0; s < 3; ++s) box(V(0, 0.7 + s * 1.4, -27), V(82 - s * 6, 1.4, 50 - s * 6));
    // The front: six columns, their beam, and a gable that has lost a corner.
    var H = 27, R = 2.1;
    for (var c = 0; c < 6; ++c) column(-30 + c * 12, back, top, H, R, 0);
    var y = top + H;
    box(V(-9, y + 1.3, back), V(52, 2.6, 5.4));
    box(V(-9, y + 4.0, back), V(52, 2.8, 5.0), none, true);
    box(V(-9, y + 5.7, back), V(54, 0.7, 6.6));
    box(V(27, y + 1.0, back + 0.6), V(13, 2.6, 5.4), V(0, 0.06, -0.10));
    (function () {
        // The gable: a thick triangle cut short on the right.
        var y0 = y + 6.0, half = 33, rise = 10.5, cut = 12, zf = back + 2.4, zb = back - 2.4;
        var up = function (x) { return y0 + rise * (1 - Math.abs(x) / half); };
        var xs = [-half, -24, -16, -8, 0, 5, 9, cut], face = function (z, n) {
            for (var i = 0; i + 1 < xs.length; ++i) {
                var a = xs[i], b = xs[i + 1], f = pos.length, tear = function (x, k) { return k === xs.length - 1 ? up(x) - 3.4 : k === xs.length - 2 ? up(x) - 0.8 : up(x); };
                pos.push(V(a, y0, z), V(b, y0, z), V(b, tear(b, i + 1), z), V(a, tear(a, i), z));
                for (var k = 0; k < 4; ++k) { nor.push(V(0, 0, n)); uv.push(U(pos[f + k].x, 0)); }
                if (n > 0) idx.push(f, f + 1, f + 2, f, f + 2, f + 3); else idx.push(f, f + 2, f + 1, f, f + 3, f + 2);
            }
        };
        face(zf, 1); face(zb, -1);
        // The sloping mouldings.
        var len = Math.hypot(half, rise), a = Math.atan2(rise, half);
        box(V(-half / 2, y0 + rise / 2 + 0.6, back), V(len + 1, 1.5, 6.8), V(0, 0, a));
        box(V(3.6, up(3.6) + 0.6, back), V(8.2, 1.5, 6.8), V(0, 0, -a));
    })();
    // The rows on both sides, coming toward the eye: whole, broken, gone.
    column(-37, -14, 0, 31, 2.4, 0); column(37, -14, 0, 19, 2.4, 1.6);
    column(-40, 8, 0, 13, 2.5, 1.8); column(41, 6, 0, 31, 2.5, 0);
    column(-45, 30, 0, 30, 2.6, 0); column(46, 29, 0, 7.5, 2.6, 1.6);
    // What fell: a shaft in drums, blocks, and a corner of the gable.
    drum(V(24, 2.0, 10), 2.3, -8, 1.5, 0.05, V(0, 0.5, Math.PI / 2 - 0.05), 0);
    drum(V(13.5, 1.9, 15.5), 2.2, -3.0, 2.2, 0.03, V(0, 0.75, Math.PI / 2), 1.2);
    drum(V(-25, 1.8, 14), 2.2, -3.4, 3.6, 0.04, V(0, -0.6, Math.PI / 2 + 0.06), 1.4);
    box(V(-18, 1.2, 22), V(6.5, 3.4, 4.6), V(0, 0.7, 0.18), true);
    box(V(30, 1.6, 20), V(5, 3.8, 5), V(0, -0.5, -0.24));
    box(V(-31, 2.0, 2), V(5, 4.4, 4), V(0, 0.3, 0.5));
    for (var k = 0; k < 26; ++k) {
        var a = rnd() * 6.28, d = 18 + rnd() * 34, size = 0.8 + 2.2 * rnd() * rnd();
        var x = Math.cos(a) * d, z = -4 + Math.sin(a) * d * 0.8;
        if (Math.abs(x) < 11 || z > 34) continue;
        box(V(x, size * 0.3, z), V(size * (1 + rnd()), size, size * (0.7 + rnd())), V(0, rnd() * 3, (rnd() - 0.5) * 0.9));
    }
    // The stand of the relic.
    box(V(0, top + 0.8, -15), V(20, 1.6, 9)); box(V(0, top + 2.3, -15), V(17, 1.4, 7), none, true);
    return { positions: pos, normals: nor, uv0s: uv, indexes: idx, solid: solid };
}
// A ribbon of kelp, one unit tall.
function ribbon(steps) {
    var p = [], n = [], i = [];
    for (var k = 0; k <= steps; ++k) {
        for (var s = -1; s <= 1; s += 2) { p.push(Qt.vector3d(s, k / steps, 0)); n.push(Qt.vector3d(0, 0, 1)); }
        if (k < steps) { var a = k * 2; i.push(a, a + 1, a + 2, a + 1, a + 3, a + 2); }
    }
    return { positions: p, normals: n, indexes: i };
}
// A manta ray heading to +x, its wings two units from tip to tip.
function manta() {
    var V = Qt.vector3d, U = Qt.vector2d, pos = [], nor = [], uv = [], idx = [], W = 28, L = 12;
    var nose = function (w) { return 0.52 - 0.95 * Math.pow(w, 1.7) - 0.16 * Math.exp(-w * w * 60); };
    var rear = function (w) { return -0.46 + 0.42 * Math.pow(w, 0.75) - 0.42 * w * w; };
    [1, -1].forEach(function (up) {
        var first = pos.length;
        for (var s = 0; s <= W; ++s) for (var l = 0; l <= L; ++l) {
            var z = s / W * 2 - 1, w = Math.abs(z), t = l / L, a = nose(w), b = Math.min(a, rear(w));
            var thick = 0.115 * Math.pow(1 - w, 1.4) * Math.sqrt(Math.max(0, Math.sin(Math.PI * Math.pow(t, 0.7)))) + 0.004;
            pos.push(V(a + (b - a) * t, up * thick * (up > 0 ? 1.15 : 0.7), z));
            nor.push(V((0.5 - t) * 0.6, up, z * 0.35).normalized()); uv.push(U(t, 0));
            if (s < W && l < L) { var p = first + s * (L + 1) + l, q = p + L + 1; if (up > 0) idx.push(p, p + 1, q, p + 1, q + 1, q); else idx.push(p, q, p + 1, p + 1, q, q + 1); }
        }
    });
    // The horns beside its mouth, and the tail.
    [-1, 1].forEach(function (z) {
        var f = pos.length;
        [[0.38, 0.02, 0.17], [0.42, -0.03, 0.26], [0.72, -0.06, 0.17], [0.70, -0.02, 0.13]].forEach(function (c) { pos.push(V(c[0], c[1], c[2] * z)); nor.push(V(0, 0.6, z)); uv.push(U(0, 0)); });
        idx.push(f, f + 1, f + 2, f, f + 2, f + 3);
    });
    var f = pos.length;
    for (var k = 0; k <= 8; ++k) { var x = -0.42 - k * 0.11, r = 0.022 * (1 - k / 9); pos.push(V(x, r + 0.01, 0), V(x, -r + 0.01, r), V(x, -r + 0.01, -r)); for (var m = 0; m < 3; ++m) { nor.push(V(0, m ? -0.5 : 1, m === 1 ? 1 : m === 2 ? -1 : 0)); uv.push(U(1, 0)); }
        if (k < 8) { var q = f + k * 3; for (var e = 0; e < 3; ++e) { var g = (e + 1) % 3; idx.push(q + e, q + g, q + e + 3, q + g, q + g + 3, q + e + 3); } } }
    return { positions: pos, normals: nor, uv0s: uv, uv1s: uv, indexes: idx };
}
