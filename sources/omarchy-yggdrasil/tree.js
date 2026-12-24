.pragma library
// The world tree as what it is made of: fibers. Each one runs from the end of a
// root through the trunk to the end of a branch, so a branch is as thick as the
// fibers in it. The same tree every time.
//
// fibers, threads: positions the middle of the ribbon, normals its direction,
//                  uv0 = (which side and half its width, how far along it is from the
//                  heart, negative down the roots), uv1 = (its own number, how thick
//                  the wood is there)
// wood:            what is behind the fibers; uv0 as above without a side
// leaves:          quads around their middle; uv0 = corner, uv1 = (number, how far)
var HEART = 7.5;

function maker(start) {
    var seed = start;
    var rnd = function () { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };
    return { rnd: rnd, span: function (a, b) { return a + (b - a) * rnd(); } };
}
function unit(a) { var l = Math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; }
function add(a, b, k) { return [a[0] + b[0] * k, a[1] + b[1] * k, a[2] + b[2] * k]; }
function cross(a, b) { return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]; }
function dot(a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// 1 at the heart, where the trunk opens around the mark, 0 away from it.
function hollow(far) { var t = Math.max(0, Math.min(1, (1 - Math.abs(far) / HEART) * 1.5)); return t * t * (3 - 2 * t); }

function skeleton(up, dice) {
    var nodes = [], tips = [], rnd = dice.rnd, span = dice.span;
    function node(p, d, parent, far, level) {
        nodes.push({ p: p, d: d, parent: parent, far: far, level: level, count: 0 });
        return nodes.length - 1;
    }
    var LEN = up ? [12, 11, 8.5, 6.6, 5.2, 4.0, 2.8] : [9, 9, 7.5, 6, 4.6, 3.4];
    var last = LEN.length - 1;
    function grow(from, d, level, len) {
        var steps = level === 0 ? 24 : Math.max(3, Math.round(len / 1.1)), at = from;
        // Gnarled: every stretch bends its own way.
        var bend = [span(-1, 1), span(-1, 1), span(-1, 1)], wild = level === 0 ? 0 : 0.10 + level * 0.022;
        for (var s = 1; s <= steps; ++s) {
            if (s % 4 === 0) bend = [span(-1, 1), span(-1, 1), span(-1, 1)];
            var n = nodes[at], out = unit([n.p[0], 0.001, n.p[2]]);
            d = add(d, bend, wild);
            if (up) {
                if (level === 1) d = add(d, [out[0], 0.35, out[2]], 0.05);
                else if (level > 1) d = add(d, [out[0] * 0.6, n.p[1] > 26 ? 0.1 : 0.5, out[2] * 0.6], 0.06);
            } else if (level > 0) {
                // Roots reach out, then curl.
                d = add(d, [out[0], n.p[1] < -15 ? 0.6 : -0.12, out[2]], 0.07);
            }
            d = unit(d);
            at = node(add(n.p, d, len / steps), d, at, n.far + len / steps, level);
        }
        if (level === last) { tips.push(at); return; }
        var kids = level === 0 ? (up ? 7 : 8) : level === 1 ? 3 : 2, turn = rnd() * 6.28;
        var a = unit(cross(d, Math.abs(d[1]) < 0.9 ? [0, 1, 0] : [1, 0, 0])), b = cross(d, a);
        for (var k = 0; k < kids; ++k) {
            var u = turn + k / kids * 6.283 + span(-0.35, 0.35), go;
            if (level === 0) {
                var tall = up ? [0.42, 1.25, 0.62, 2.2, 0.5, 0.95, 1.5][k] : [-0.30, -0.75, -0.22, -1.1, -0.35, -0.6, -0.28, -0.9][k];
                go = unit([Math.cos(u), tall, Math.sin(u)]);
            } else {
                var wide = span(0.42, 0.78) * (k === 0 && kids === 2 ? 0.7 : 1);
                go = unit(add(add(d, a, Math.cos(u) * wide), b, Math.sin(u) * wide));
            }
            grow(at, go, level + 1, LEN[level + 1] * span(0.78, 1.18));
        }
    }
    node([0, 0, 0], [0, up ? 1 : -1, 0], -1, 0, 0);
    grow(0, [0, up ? 1 : -1, 0], 0, LEN[0]);
    return { nodes: nodes, tips: tips };
}

function frames(tree) {
    tree.nodes.forEach(function (n) {
        // Carried along from the trunk, so that nothing spins on its way out.
        var before = n.parent < 0 ? [1, 0, 0] : tree.nodes[n.parent].a;
        n.a = unit(add(before, n.d, -dot(before, n.d)));
        n.b = cross(n.d, n.a);
        // Down the roots the direction turns over; keep the hand.
        n.r = 0.118 * Math.pow(n.count, 0.47) * (1 + 0.45 * hollow(n.far));
    });
}

function ribbon(mesh, pts, fars, thick, id, wide) {
    var V = Qt.vector3d, U = Qt.vector2d, first = mesh.positions.length, n = pts.length;
    for (var i = 0; i < n; ++i) {
        var d = unit(add(pts[Math.min(n - 1, i + 1)], pts[Math.max(0, i - 1)], -1));
        var p = V(pts[i][0], pts[i][1], pts[i][2]), t = V(d[0], d[1], d[2]), w = wide(i / (n - 1), fars[i], thick[i]);
        mesh.positions.push(p, p); mesh.normals.push(t, t);
        mesh.uv0s.push(U(-w, fars[i]), U(w, fars[i]));
        mesh.uv1s.push(U(id, thick[i]), U(id, thick[i]));
        if (i) { var k = first + i * 2; mesh.indexes.push(k - 2, k - 1, k, k - 1, k + 1, k); }
    }
}
function blank() { return { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] }; }

function grow() {
    var dice = maker(29), rnd = dice.rnd, span = dice.span;
    var crown = skeleton(true, dice), roots = skeleton(false, dice), fibers = blank(), wood = blank(), leaves = blank();
    var many = Math.max(crown.tips.length * 3, 1000), pairs = [];
    for (var f = 0; f < many; ++f) {
        var pair = [roots.tips[Math.floor(rnd() * roots.tips.length)], crown.tips[f % crown.tips.length]];
        pairs.push(pair);
        for (var at = pair[0]; at >= 0; at = roots.nodes[at].parent) roots.nodes[at].count++;
        for (at = pair[1]; at >= 0; at = crown.nodes[at].parent) crown.nodes[at].count++;
    }
    frames(crown); frames(roots);

    pairs.forEach(function (pair) {
        var id = rnd(), angle = rnd() * 6.2832, shell = 0.80 + 0.22 * rnd(), pts = [], fars = [], thick = [], over = [];
        function put(n, down) {
            var open = hollow(n.far), far = down ? -n.far : n.far, twist = Math.sign(far) * Math.max(0, n.far - HEART) * 0.085;
            // Angles from the front, which stays open around the heart.
            var u = angle - Math.PI, w = Math.sign(u) * (1.12 * open + Math.abs(u) * (1 - 1.12 * open / Math.PI)) + twist;
            var side = Math.sin(w), front = Math.cos(w), r = n.r * shell;
            // Both halves of the trunk face the same way: +x and +z.
            var b = down ? [-n.b[0], -n.b[1], -n.b[2]] : n.b;
            pts.push(add(add(n.p, n.a, side * r), b, -front * r));
            fars.push(far); thick.push(n.r); over.push(n);
        }
        for (var at = pair[0]; at > 0; at = roots.nodes[at].parent) put(roots.nodes[at], true);
        var up = [];
        for (at = pair[1]; at >= 0; at = crown.nodes[at].parent) up.push(at);
        up.reverse().forEach(function (k) { put(crown.nodes[k], false); });
        // Loose ends: they fray.
        [0, pts.length - 1].forEach(function (e) { pts[e] = add(pts[e], [span(-1, 1), span(-1, 1), span(-1, 1)], 0.9); });
        for (var pass = 0; pass < 7; ++pass) {
            var soft = pts.map(function (p, i) {
                if (!i || i === pts.length - 1) return p;
                var q = pts[i - 1], s = pts[i + 1];
                return [(q[0] + 2 * p[0] + s[0]) / 4, (q[1] + 2 * p[1] + s[1]) / 4, (q[2] + 2 * p[2] + s[2]) / 4];
            });
            pts = soft;
        }
        over.forEach(function (n, i) { n.sum = n.sum ? add(n.sum, pts[i], 1) : pts[i]; (n.held = n.held || []).push(pts[i]); });
        var own = span(0.75, 1.35);
        ribbon(fibers, pts, fars, thick, id, function (t, far, r) {
            return own * (0.035 + 0.062 * Math.min(1, r / 1.6)) * (0.25 + 0.75 * Math.min(1, Math.min(t, 1 - t) * 14));
        });
    });

    // The wood they lie on, open around the heart: where they ended up, not where they were sent.
    [crown, roots].forEach(function (tree, down) {
        var SIDES = 9;
        tree.nodes.forEach(function (n) {
            n.first = -1;
            if (n.far < HEART || n.count < 14 || !n.sum) return;
            var mid = [n.sum[0] / n.held.length, n.sum[1] / n.held.length, n.sum[2] / n.held.length], thin = 0;
            n.held.forEach(function (p) { var q = add(p, mid, -1), l = dot(q, n.d); thin += Math.sqrt(Math.max(0, dot(q, q) - l * l)); });
            thin = thin / n.held.length * 0.72 * Math.min(1, (n.count - 13) / 14);
            n.first = wood.positions.length;
            for (var k = 0; k <= SIDES; ++k) {
                var t = k / SIDES * 6.2832, out = add([0, 0, 0], n.a, Math.cos(t));
                out = add(out, n.b, Math.sin(t));
                var p = add(mid, out, thin);
                wood.positions.push(Qt.vector3d(p[0], p[1], p[2])); wood.normals.push(Qt.vector3d(out[0], out[1], out[2]));
                wood.uv0s.push(Qt.vector2d(0, down ? -n.far : n.far)); wood.uv1s.push(Qt.vector2d(0, n.r));
            }
            var from = n.parent < 0 ? -1 : tree.nodes[n.parent].first;
            if (from < 0) return;
            for (k = 0; k < SIDES; ++k) wood.indexes.push(from + k, from + k + 1, n.first + k, from + k + 1, n.first + k + 1, n.first + k);
        });
    });

    crown.nodes.forEach(function (n) {
        if (n.level < 4) return;
        for (var k = 0, all = n.level === 6 ? 4.4 : n.level === 5 ? 2.4 : 0.7; k < all; ++k) {
            if (rnd() > all - k) continue;
            var out = unit([span(-1, 1), span(-1, 1), span(-1, 1)]), p = add(n.p, out, span(0.2, 1.9)), first = leaves.positions.length, id = rnd();
            [[-1, -1], [1, -1], [1, 1], [-1, 1]].forEach(function (c) {
                leaves.positions.push(Qt.vector3d(p[0], p[1], p[2])); leaves.normals.push(Qt.vector3d(out[0], out[1], out[2]));
                leaves.uv0s.push(Qt.vector2d(c[0], c[1])); leaves.uv1s.push(Qt.vector2d(id, n.far));
            });
            leaves.indexes.push(first, first + 1, first + 2, first, first + 2, first + 3);
        }
    });
    return { fibers: fibers, wood: wood, leaves: leaves, threads: threads() };
}

// Before there is a tree: ropes of thread pulled tight from the mark to everywhere.
function threads() {
    var dice = maker(7), rnd = dice.rnd, span = dice.span, mesh = blank();
    for (var rope = 0; rope < 46; ++rope) {
        var u = rope * 2.39996 + span(-0.2, 0.2), lean = span(-0.55, 0.85), go = unit([Math.cos(u) * 1.25, Math.sin(u) * 0.8, lean]);
        var a = unit(cross(go, [0.1, 0.2, 1])), b = cross(go, a), from = [Math.cos(u) * 2.0 / Math.max(Math.abs(Math.cos(u)), Math.abs(Math.sin(u))), Math.sin(u) * 2.0 / Math.max(Math.abs(Math.cos(u)), Math.abs(Math.sin(u))), 1.6], sag = span(-1.5, 3.5);
        for (var f = 0, all = Math.floor(span(4, 13)); f < all; ++f) {
            var t = rnd() * 6.28, r = 0.1 + 0.45 * rnd(), pts = [], fars = [], thick = [], way = span(0.3, 1.4), id = rnd();
            for (var i = 0; i <= 30; ++i) {
                var s = i / 30, far = s * s * 75, wide = r * (0.25 + far * 0.055), w = t + far * 0.05 * way;
                var p = add(add(add(from, go, far), a, Math.cos(w) * wide), b, Math.sin(w) * wide);
                p[1] -= Math.sin(Math.min(1, far / 60) * 3.14) * sag;
                pts.push(p); fars.push(far); thick.push(1);
            }
            ribbon(mesh, pts, fars, thick, id, function (s) { return 0.018 + 0.05 * Math.sqrt(s); });
        }
    }
    return mesh;
}
