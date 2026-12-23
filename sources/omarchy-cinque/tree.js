.pragma library
// Grows the cherry tree: the wood as tapering tubes and the blossoms as cards
// for the shader to open. The same tree every time.
function grow(density, first) {
    var V = Qt.vector3d, U = Qt.vector2d, seed = first;
    var rnd = function () { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };
    var span = function (a, b) { return a + (b - a) * rnd(); };
    var wood = { positions: [], normals: [], uv0s: [], indexes: [] };
    var bloom = { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] };
    var hooks = [];

    function ring(p, d, r, flex, along) {
        var a = d.crossProduct(Math.abs(d.y) < 0.9 ? V(0, 1, 0) : V(1, 0, 0)).normalized(), b = d.crossProduct(a);
        var first = wood.positions.length, sides = r > 0.5 ? 10 : 5;
        for (var k = 0; k <= sides; ++k) {
            var t = k / sides * Math.PI * 2, n = a.times(Math.cos(t)).plus(b.times(Math.sin(t)));
            // Old wood is knotted.
            var knot = r > 0.9 ? 1 + 0.16 * Math.sin(t * 3 + along * 0.7) + 0.08 * Math.sin(t * 5 - along * 1.3) : 1;
            wood.positions.push(p.plus(n.times(r * knot)));
            wood.normals.push(n);
            wood.uv0s.push(U(flex, along));
        }
        return { first: first, sides: sides };
    }
    function flower(p, out_, flex) {
        var first = bloom.positions.length, id = rnd();
        [[-1, -1], [1, -1], [1, 1], [-1, 1]].forEach(function (c) {
            bloom.positions.push(p); bloom.normals.push(out_);
            bloom.uv0s.push(U(c[0], c[1])); bloom.uv1s.push(U(id, flex));
        });
        bloom.indexes.push(first, first + 1, first + 2, first, first + 2, first + 3);
    }
    function branch(p, d, len, r, depth, flex) {
        var steps = depth < 2 ? 9 : 6, last = null, thin = depth >= 4 ? 0.3 : 0.62;
        var twist = V(span(-1, 1), span(-0.6, 0.8), span(-1, 1)).times(depth < 2 ? 0.17 : 0.13);
        for (var s = 0; s <= steps; ++s) {
            var t = s / steps, own = r * (1 - t * (1 - thin)), f = flex + t * len * 0.012 * (depth + 0.4);
            var flare = depth === 0 ? 1 + 1.1 * Math.pow(1 - t, 5) : 1;
            var now = ring(p, d, own * flare, f, s * len / steps + depth * 7);
            if (last && last.sides === now.sides) {
                for (var k = 0; k < now.sides; ++k) {
                    var a = last.first + k, b = now.first + k;
                    wood.indexes.push(a, a + 1, b, a + 1, b + 1, b);
                }
            }
            last = now;
            if (depth >= 3 || (depth === 2 && t > 0.6)) {
                var many = (depth >= 4 ? 7 : 4) * density;
                for (var n = 0; n < many; ++n) {
                    if (rnd() > many - n) continue;
                    var off = V(span(-1, 1), span(-1, 1), span(-1, 1)).normalized();
                    flower(p.plus(off.times(span(0.3, 1.9))), off.plus(V(0, 0.25, 0.35)).normalized(), f);
                }
            }
            if (depth === 4 && s === steps && p.y < 27 && p.z > 0) hooks.push(p);
            if (s === steps) break;
            // Side shoots.
            if (depth > 0 && depth < 4 && s > 1 && rnd() < 0.42) shoot(p, d, len * span(0.45, 0.65), own * 0.5, depth + 1, f, 1.0);
            d = d.plus(twist).plus(V(span(-0.13, 0.13), depth > 2 ? -0.05 : 0.02, span(-0.13, 0.13))).normalized();
            p = p.plus(d.times(len / steps));
        }
        if (depth < 4) {
            var kids = depth === 0 ? 4 : depth === 1 ? 3 : 2, from = rnd() * 6.28;
            for (var c = 0; c < kids; ++c) {
                var u = from + c / kids * 6.28 + span(-0.4, 0.4);
                // Wider than tall, as cherry trees are.
                var spread = V(Math.cos(u) * 1.25, depth === 0 ? 0.62 : 0.34, Math.sin(u) * 0.95).normalized();
                branch(p, d.times(depth === 0 ? 0.35 : 0.8).plus(spread).normalized(), len * span(0.70, 0.88), r * thin * 0.80, depth + 1, flex + len * 0.012 * (depth + 0.4));
            }
        }
    }
    function shoot(p, d, len, r, depth, flex, lean) {
        var side = V(span(-1, 1), span(-0.1, 0.7), span(-1, 1)).normalized();
        branch(p, d.times(0.6).plus(side.times(lean)).normalized(), len, r, depth, flex);
    }
    branch(V(0, -1, 0), V(0.10, 1, 0.05).normalized(), 24, 2.2, 0, 0);
    return { wood: wood, bloom: bloom, hooks: hooks };
}
