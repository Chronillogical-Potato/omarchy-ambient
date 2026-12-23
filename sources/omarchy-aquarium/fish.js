.pragma library
// A fish, nose at x = 1 and the root of its tail at x = -1. uv0.y tells the
// parts apart: 0 body, 1 tail, 2 back and belly fins, 3 side fins; uv1 is how
// far out in a fin a point is and across it. `o` gives it its figure:
//   deep     half its height          peak   where it is deepest, 0 tail .. 1 nose
//   thick    its width over its height
//   tail     length of the tail       fork   how far the tail is cut in
//   dorsal, anal  [from, to, height, how far the tip trails behind]
//   feelers  length of the belly fins  fine   steps along the body
function build(o) {
    var V = Qt.vector3d, U = Qt.vector2d;
    var pos = [], nor = [], uv = [], uw = [], idx = [];
    var M = o.fine || 18, N = o.fine > 16 ? 14 : 8;
    var bias = Math.log(0.5) / Math.log(o.peak);
    var tall = function (x) {
        var t = Math.max(0, Math.min(1, (x + 1) / 2));
        return 0.055 + 0.05 * (1 - t) * 0.6 + (o.deep - 0.055) * Math.pow(Math.max(0, Math.sin(Math.PI * Math.pow(t, bias))), 0.86);
    };
    for (var i = 0; i <= M; ++i) {
        // Closer together at the nose, which is round.
        var x = -1 + 2 * Math.sin(i / M * Math.PI / 2), h = i === M ? 0.01 : tall(x), w = h * o.thick * (0.55 + 0.45 * i / M);
        var slope = (tall(x + 0.05) - tall(x - 0.05)) / 0.1;
        for (var k = 0; k <= N; ++k) {
            var a = k / N * Math.PI * 2, s = Math.sin(a), c = Math.cos(a);
            pos.push(V(x, s * h * (s > 0 ? 1 : 0.94), c * w));
            nor.push(V(i > M - 2 ? 0.9 : -slope * 0.7, s * Math.min(1, o.thick * 1.3), c).normalized());
            uv.push(U(x, 0)); uw.push(U(0, a / 6.2832));
            if (i < M && k < N) { var p = i * (N + 1) + k, q = p + N + 1; idx.push(p, p + 1, q, p + 1, q + 1, q); }
        }
    }
    // Fins are sheets: root(s) runs along the body, tip(s) is where they end.
    function fin(part, steps, rows, root, tip, n) {
        var first = pos.length;
        for (var r = 0; r <= rows; ++r) for (var s = 0; s <= steps; ++s) {
            var a = root(s / steps), b = tip(s / steps), t = r / rows;
            pos.push(a.plus(b.minus(a).times(t))); nor.push(n);
            uv.push(U(pos[pos.length - 1].x, part)); uw.push(U(t, s / steps));
            if (r < rows && s < steps) { var p = first + r * (steps + 1) + s, q = p + steps + 1; idx.push(p, q, p + 1, p + 1, q, q + 1); }
        }
    }
    var fine = o.fine > 16 ? 10 : 6, span = 0.34 + o.deep * 0.75;
    fin(1, fine, 3, function (s) { return V(-0.95, (s - 0.5) * 0.15, 0); },
        function (s) { var u = (s - 0.5) * 2, e = Math.abs(u); return V(-1 - o.tail * (1 - o.fork + o.fork * Math.pow(e, 0.9)) * (1 - 0.10 * e * e), u * span, 0); }, V(0, 0, 1));
    [[o.dorsal, 1], [o.anal, -1]].forEach(function (f) {
        var d = f[0], up = f[1];
        if (!d) return;
        var at = function (s) { return d[0] + (d[1] - d[0]) * s; };
        fin(2, fine, 3, function (s) { var x = at(s); return V(x, up * tall(x) * 0.92, 0); },
            function (s) { var x = at(s), e = Math.sin(Math.PI * Math.min(1, 0.10 + s * 0.88)); return V(x - d[3] * (0.35 + 0.65 * e), up * (tall(x) * 0.96 + d[2] * Math.pow(e, 0.7)), 0); }, V(0, 0, 1));
    });
    [-1, 1].forEach(function (z) {
        var side = tall(0.35) * o.thick;
        fin(3, 4, 2, function (s) { return V(0.36 - s * 0.03, -0.05 - s * 0.12, z * side * 0.95); },
            function (s) { return V(0.02 - s * 0.10, 0.02 - s * 0.30, z * (side + 0.16)); }, V(0, 0.3, z));
        if (o.feelers) fin(2, 2, 3, function (s) { return V(0.30 - s * 0.07, -tall(0.3) * 0.9, z * side * 0.4); },
            function (s) { return V(0.02 - s * 0.12 - o.feelers * 0.3, -tall(0.3) - o.feelers * (1 - 0.15 * s), z * side * 0.7); }, V(0, 0, z));
    });
    return { positions: pos, normals: nor, uv0s: uv, uv1s: uw, indexes: idx };
}
