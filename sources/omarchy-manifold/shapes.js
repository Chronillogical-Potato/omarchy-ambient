.pragma library
// Six ways to divide the sphere of four dimensions, as threads and panes on it.
//
// threads: position and uv0.x = where, in 4D; normal and uv0.y = which way it runs;
//          uv1 = (side, its number + how far along). Below zero: a joint, where the
//          normal has the corner of its square.
// panes:   position and uv0.x = where; uv0.y = its number; uv1 = place in it, -1..1
var NAMES = ["tesseract", "24-cell", "120-cell", "600-cell", "torus", "fibers"];

function dot(a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; }
function unit(a) { var l = Math.sqrt(dot(a, a)); return a.map(function (x) { return x / l; }); }
function mix(a, b, t) { return a.map(function (x, i) { return x + (b[i] - x) * t; }); }
function signs(v) {
    var all = [v];
    for (var i = 0; i < 4; ++i) if (v[i]) all = all.concat(all.map(function (w) { var u = w.slice(); u[i] = -u[i]; return u; }));
    return all;
}
function icosian() {
    var f = (1 + Math.sqrt(5)) / 2, all = signs([0.5, 0.5, 0.5, 0.5]), v = [f / 2, 0.5, 0.5 / f, 0];
    for (var i = 0; i < 4; ++i) { var e = [0, 0, 0, 0]; e[i] = 1; all = all.concat(signs(e)); }
    [[0, 1, 2, 3], [0, 2, 3, 1], [0, 3, 1, 2], [1, 0, 3, 2], [1, 2, 0, 3], [1, 3, 2, 0], [2, 0, 1, 3], [2, 1, 3, 0], [2, 3, 0, 1], [3, 0, 2, 1], [3, 1, 0, 2], [3, 2, 1, 0]]
        .forEach(function (p) { all = all.concat(signs(p.map(function (k) { return v[k]; }))); });
    return all;
}
// Who is next to whom: those nearest to each other.
function near(points) {
    var best = -1;
    for (var i = 1; i < points.length; ++i) best = Math.max(best, dot(points[0], points[i]));
    return points.map(function (p, a) { var l = []; points.forEach(function (q, b) { if (a !== b && dot(p, q) > best - 0.01) l.push(b); }); return l; });
}
function pairs(next) { var l = []; next.forEach(function (n, a) { n.forEach(function (b) { if (a < b) l.push([a, b]); }); }); return l; }
function triangles(next) {
    var l = [];
    next.forEach(function (n, a) { n.forEach(function (b) { if (b > a) next[b].forEach(function (c) { if (c > b && n.indexOf(c) >= 0) l.push([a, b, c]); }); }); });
    return l;
}
function squares(points, next) {
    var l = [];
    next.forEach(function (n, a) { n.forEach(function (b) { n.forEach(function (d) {
        if (b >= d || Math.abs(dot(points[b], points[d])) > 0.01) return;
        next[b].forEach(function (c) { if (c !== a && next[d].indexOf(c) >= 0 && a < Math.min(b, c, d)) l.push([a, b, c, d]); });
    }); }); });
    return l;
}

function build(shape) {
    var V = Qt.vector3d, W = Qt.vector2d;
    var threads = { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] }, panes = { positions: [], uv0s: [], uv1s: [], indexes: [] };
    var count = 0, faces = 0;
    function run(at, n, closed) {
        var own = count++, first = threads.positions.length;
        for (var i = 0; i <= n; ++i) {
            var t = i / n, p = at(t), a = at(closed || i ? t - 0.01 : t), b = at(closed || i < n ? t + 0.01 : t), d = unit(b.map(function (x, k) { return x - a[k]; }));
            for (var s = -1; s < 2; s += 2) {
                threads.positions.push(V(p[0], p[1], p[2])); threads.normals.push(V(d[0], d[1], d[2])); threads.uv0s.push(W(p[3], d[3])); threads.uv1s.push(W(s, own + t * 0.96 + 0.02));
            }
            if (i) { var q = first + i * 2; threads.indexes.push(q - 2, q - 1, q, q - 1, q + 1, q); }
        }
    }
    function joint(p) {
        var own = count++, first = threads.positions.length;
        [[-1, -1], [1, -1], [1, 1], [-1, 1]].forEach(function (c) { threads.positions.push(V(p[0], p[1], p[2])); threads.normals.push(V(c[0], c[1], 0)); threads.uv0s.push(W(p[3], 0)); threads.uv1s.push(W(0, -own - 1)); });
        threads.indexes.push(first, first + 1, first + 2, first, first + 2, first + 3);
    }
    function pane(at, n) {
        var own = faces++, first = panes.positions.length;
        for (var j = 0; j <= n; ++j) for (var i = 0; i <= n; ++i) {
            var u = i / n * 2 - 1, v = j / n * 2 - 1, p = at(u, v);
            panes.positions.push(V(p[0], p[1], p[2])); panes.uv0s.push(W(p[3], own)); panes.uv1s.push(W(u, v));
            if (i && j) { var q = first + j * (n + 1) + i; panes.indexes.push(q - n - 2, q - n - 1, q, q - n - 2, q, q - 1); }
        }
    }
    function arc(a, b) { return function (t) { return unit(mix(a, b, t)); }; }

    var points = [], next, k;
    if (shape === 0) {
        points = signs([0.5, 0.5, 0.5, 0.5]); next = near(points);
        pairs(next).forEach(function (e) { run(arc(points[e[0]], points[e[1]]), 28); });
        squares(points, next).forEach(function (f) { pane(function (u, v) { return unit(mix(mix(points[f[0]], points[f[1]], (u + 1) / 2), mix(points[f[3]], points[f[2]], (u + 1) / 2), (v + 1) / 2)); }, 18); });
    } else if (shape === 1) {
        points = signs([0.5, 0.5, 0.5, 0.5]);
        for (k = 0; k < 4; ++k) { var e = [0, 0, 0, 0]; e[k] = 1; points = points.concat(signs(e)); }
        next = near(points);
        pairs(next).forEach(function (e) { run(arc(points[e[0]], points[e[1]]), 24); });
        triangles(next).forEach(function (f) { pane(function (u, v) { var h = (v + 1) / 2; return unit(mix(mix(points[f[0]], points[f[1]], (u + 1) / 2), points[f[2]], h)); }, 10); });
    } else if (shape === 2 || shape === 3) {
        points = icosian(); next = near(points);
        if (shape === 2) {
            // Its corners are the middles of the cells of the other.
            var tri = triangles(next), cells = {}, corners = [], share = {};
            tri.forEach(function (t) { next[t[0]].forEach(function (d) { if (next[t[1]].indexOf(d) >= 0 && next[t[2]].indexOf(d) >= 0) {
                var c = t.concat(d).sort(function (a, b) { return a - b; }), name = c.join();
                if (cells[name] === undefined) { cells[name] = corners.length; corners.push(unit([0, 1, 2, 3].map(function (i) { return c.reduce(function (s, p) { return s + points[p][i]; }, 0); }))); }
                var own = t.join(); (share[own] = share[own] || []).push(cells[name]);
            } }); });
            points = corners;
            Object.keys(share).forEach(function (t) { var c = share[t]; run(arc(points[c[0]], points[c[1]]), 8); });
        } else pairs(next).forEach(function (e) { run(arc(points[e[0]], points[e[1]]), 10); });
    } else if (shape === 4) {
        // Two circles at right angles in 4D, both ways round.
        var n = 16, on = function (a, b) { return [Math.cos(a) * Math.SQRT1_2, Math.sin(a) * Math.SQRT1_2, Math.cos(b) * Math.SQRT1_2, Math.sin(b) * Math.SQRT1_2]; }, step = 2 * Math.PI / n;
        for (k = 0; k < n; ++k) { (function (k) {
            run(function (t) { return on(t * 2 * Math.PI, k * step); }, 128, true); run(function (t) { return on(k * step, t * 2 * Math.PI); }, 128, true);
            for (var j = 0; j < n; ++j) { points.push(on(j * step, k * step)); (function (j) { pane(function (u, v) { return on((j + 0.5 + u * 0.5) * step, (k + 0.5 + v * 0.5) * step); }, 5); })(j); }
        })(k); }
    } else {
        // Circles that are all linked with each other, on five shells.
        [[0.02, 1], [0.38, 12], [0.7854, 20], [1.19, 12], [1.55, 1]].forEach(function (shell) { for (var i = 0; i < shell[1]; ++i) (function (off) {
            var c = Math.cos(shell[0]), s = Math.sin(shell[0]);
            run(function (t) { var a = t * 2 * Math.PI; return [c * Math.cos(a), c * Math.sin(a), s * Math.cos(a + off), s * Math.sin(a + off)]; }, 160, true);
        })(i / shell[1] * 2 * Math.PI); });
    }
    points.forEach(joint);
    return { threads: threads, panes: panes };
}
