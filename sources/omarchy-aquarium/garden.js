.pragma library
// What grows and lies in the tank. ground() is the one in the shaders.
function smooth(a, b, x) { var t = Math.max(0, Math.min(1, (x - a) / (b - a))); return t * t * (3 - 2 * t); }
function ground(x, z) {
    var off = x - 3.2 * Math.sin(z * 0.16 + 0.9) - 1.5;
    var bank = smooth(1.6, 9.5, Math.abs(off)) * (off < 0 ? 1 : 0.72);
    return -10.4 - z * 0.075 + bank * (4.3 + 0.7 * Math.sin(x * 0.45 + z * 0.3) + 0.4 * Math.sin(z * 0.7 - x * 0.2));
}
// A sheet for the ground, one unit wide each way from the middle.
function sheet() {
    var p = [], n = [], i = [], W = 110, D = 60;
    for (var z = 0; z <= D; ++z) for (var x = 0; x <= W; ++x) {
        p.push(Qt.vector3d(x / W * 2 - 1, 0, -30 + 48 * z / D)); n.push(Qt.vector3d(0, 1, 0));
        if (z < D && x < W) { var a = z * (W + 1) + x, b = a + W + 1; i.push(a, b, a + 1, a + 1, b, b + 1); }
    }
    return { positions: p, normals: n, indexes: i };
}
// A few blades of grass, one unit tall.
function tuft() {
    var p = [], n = [], i = [];
    for (var b = 0; b < 7; ++b) {
        var a = b * 2.399, r = 0.10 + 0.055 * b, x = Math.cos(a) * r, z = Math.sin(a) * r, h = 0.62 + 0.38 * ((b * 5) % 7) / 6;
        var wx = -Math.sin(a) * 0.055, wz = Math.cos(a) * 0.055, f = p.length, lean = 0.28 + b * 0.05;
        [[1, 0, 0], [-1, 0, 0], [0.75, 0.55, 0.35], [-0.75, 0.55, 0.35], [0, 1, 1]].forEach(function (c) {
            p.push(Qt.vector3d(x + wx * c[0] + Math.cos(a) * lean * c[2], h * c[1], z + wz * c[0] + Math.sin(a) * lean * c[2]));
            n.push(Qt.vector3d(0, 1, 0));
        });
        i.push(f, f + 1, f + 2, f + 1, f + 3, f + 2, f + 2, f + 3, f + 4);
    }
    return { positions: p, normals: n, indexes: i };
}
// A ribbon, one unit tall.
function ribbon(steps) {
    var p = [], n = [], i = [];
    for (var k = 0; k <= steps; ++k) {
        for (var s = -1; s <= 1; s += 2) { p.push(Qt.vector3d(s, k / steps, 0)); n.push(Qt.vector3d(0, 0, 1)); }
        if (k < steps) { var a = k * 2; i.push(a, a + 1, a + 2, a + 1, a + 3, a + 2); }
    }
    return { positions: p, normals: n, indexes: i };
}
// A stem with whorls of leaves, one unit tall; its leaves reach out in units.
function stem() {
    var V = Qt.vector3d, U = Qt.vector2d, p = [], n = [], u = [], i = [], whorls = 17;
    for (var w = 0; w < whorls; ++w) {
        var h = 0.04 + 0.96 * w / (whorls - 1), long = 0.95 * (1 - 0.55 * Math.pow(w / (whorls - 1), 3)) * (0.55 + 0.45 * Math.min(1, w / 4));
        for (var l = 0; l < 5; ++l) {
            var a = l * 1.2566 + w * 0.7, c = Math.cos(a), s = Math.sin(a), f = p.length, rise = 0.012 + 0.03 * w / whorls;
            [[0, 0, 0], [0.45, 0.17, 0.6], [0.45, -0.17, 0.6], [1, 0, 1]].forEach(function (q) {
                p.push(V(c * long * q[0] - s * long * q[1], h + rise * q[2], s * long * q[0] + c * long * q[1]));
                n.push(V(0, 1, 0)); u.push(U(q[1], q[0]));
            });
            i.push(f, f + 1, f + 2, f + 1, f + 3, f + 2);
        }
    }
    return { positions: p, normals: n, uv0s: u, indexes: i };
}
// A ball fine enough to be knocked into a stone.
function ball() {
    var p = [], n = [], i = [], N = 40, M = 24;
    for (var m = 0; m <= M; ++m) for (var k = 0; k <= N; ++k) {
        var a = m / M * Math.PI, b = k / N * Math.PI * 2, v = Qt.vector3d(Math.sin(a) * Math.cos(b), Math.cos(a), Math.sin(a) * Math.sin(b));
        p.push(v); n.push(v);
        if (m < M && k < N) { var q = m * (N + 1) + k, r = q + N + 1; i.push(q, q + 1, r, q + 1, r + 1, r); }
    }
    return { positions: p, normals: n, indexes: i };
}
// A tree of bogwood with moss for leaves. Also says where its crowns are, for the
// fish to swim around.
function tree(density) {
    var V = Qt.vector3d, U = Qt.vector2d, seed = 23;
    var rnd = function () { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };
    var span = function (a, b) { return a + (b - a) * rnd(); };
    var wood = { positions: [], normals: [], uv0s: [], indexes: [] };
    var moss = { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] };
    var crowns = [];
    function ring(p, d, r, along) {
        var a = d.crossProduct(Math.abs(d.y) < 0.9 ? V(0, 1, 0) : V(1, 0, 0)).normalized(), b = d.crossProduct(a), first = wood.positions.length;
        for (var k = 0; k <= 10; ++k) {
            var t = k / 10 * Math.PI * 2, n = a.times(Math.cos(t)).plus(b.times(Math.sin(t)));
            var knot = 1 + 0.20 * Math.sin(t * 3 + along * 1.1) + 0.10 * Math.sin(t * 5 - along * 1.9);
            wood.positions.push(p.plus(n.times(r * knot))); wood.normals.push(n); wood.uv0s.push(U(k / 10, along));
        }
        return first;
    }
    function crown(c, r) {
        crowns.push(Qt.vector4d(c.x, c.y, c.z, r));
        for (var n = 0; n < 420 * density * r * r / 4; ++n) {
            // Flat underneath, like a cloud.
            var y = 1 - 2 * rnd(), a = rnd() * 6.2832, s = Math.sqrt(1 - y * y), out_ = V(s * Math.cos(a), y, s * Math.sin(a));
            var lump = 0.80 + 0.20 * Math.sin(out_.x * 5 + c.x) * Math.cos(out_.z * 4 + c.y);
            var at = c.plus(V(out_.x * r * 1.25, out_.y * r * (y > 0 ? 0.72 : 0.34), out_.z * r).times(lump * span(0.72, 1)));
            var side = out_.crossProduct(V(span(-1, 1), span(-1, 1), span(-1, 1))).normalized(), tip = out_.plus(V(0, 0.25, 0)).normalized();
            var long = span(0.30, 0.58), f = moss.positions.length, id = rnd(), high = Math.max(0, Math.min(1, 0.5 + 0.62 * out_.y));
            [[-1, 0], [1, 0], [0, 1]].forEach(function (q) {
                moss.positions.push(at.plus(side.times(q[0] * long * 0.30)).plus(tip.times(q[1] * long)));
                moss.normals.push(out_); moss.uv0s.push(U(q[0], q[1])); moss.uv1s.push(U(id, high));
            });
            moss.indexes.push(f, f + 1, f + 2);
        }
    }
    function branch(p, d, len, r, depth) {
        var steps = 9, last = -1, bend = V(span(-1, 1), span(-0.2, 0.5), span(-0.8, 0.8)).times(0.22);
        for (var s = 0; s <= steps; ++s) {
            var t = s / steps, flare = depth === 0 ? 1 + 1.3 * Math.pow(1 - t, 4) : 1;
            var now = ring(p, d, r * (1 - t * 0.55) * flare, s * len / steps + depth * 5);
            if (last >= 0) for (var k = 0; k < 10; ++k) { var a = last + k, b = now + k; wood.indexes.push(a, a + 1, b, a + 1, b + 1, b); }
            last = now;
            if (s === steps) break;
            if (depth < 2 && s > (depth ? 3 : 2) && (s % 2 === 1 || depth === 0) && rnd() < 0.8) {
                var ang = span(0, 6.28), to = V(Math.cos(ang), span(0.10, 0.55), Math.sin(ang) * 0.7).plus(d.times(0.5)).normalized();
                branch(p, to, len * span(0.38, 0.6), r * (1 - t * 0.55) * 0.55, depth + 1);
            }
            d = d.plus(bend.times(Math.cos(s * 1.1 + depth))).plus(V(span(-0.1, 0.1), 0.03, span(-0.1, 0.1))).normalized();
            p = p.plus(d.times(len / steps));
        }
        if (depth > 0) crown(p.plus(V(0, 0.4, 0)), span(1.25, 1.75) * (depth === 1 ? 1.25 : 0.95));
        else crown(p.plus(V(0, 0.5, 0)), 2.5);
    }
    branch(V(0, 0, 0), V(0.34, 1, 0.05).normalized(), 9.5, 0.95, 0);
    // Roots that grip the bank.
    for (var k = 0; k < 6; ++k) {
        var a = k * 1.05 + 0.3, q = V(Math.cos(a) * 0.3, 0.9, Math.sin(a) * 0.3), d = V(Math.cos(a), -0.15, Math.sin(a) * 0.8).normalized(), last = -1;
        for (var s = 0; s <= 6; ++s) {
            var now = ring(q, d, 0.55 * (1 - s / 7.5), s * 0.6 + k * 3);
            if (last >= 0) for (var m = 0; m < 10; ++m) wood.indexes.push(last + m, last + m + 1, now + m, last + m + 1, now + m + 1, now + m);
            last = now;
            d = d.plus(V(0, -0.13, 0)).normalized();
            q = q.plus(d.times(0.62));
        }
    }
    return { wood: wood, moss: moss, crowns: crowns };
}
