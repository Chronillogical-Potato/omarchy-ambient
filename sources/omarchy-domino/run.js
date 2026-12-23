.pragma library
// The mark as a run of dominoes. Units: a cell of the mark is 10 wide, its
// middle is at 0,0 and rows go toward +z.
var CELL = 10, STEP = 0.5;

// The strokes between the places where they meet (7,0) (0,7) (2,7) (7,12) or end
// (9,14) (11,2), as cells; the last one before the gap at (8,14) stands back, for it
// falls into it. `side` says at which ends a stroke runs into the
// side of another one.
var strokes = [
    { path: [[7, 0], [0, 0], [0, 7]], side: [0, 0] },
    { path: [[7, 0], [14, 0], [14, 14], [10.3, 14]], side: [0, 0] },
    { path: [[7, 0], [7, 2], [2, 2], [2, 7]], side: [1, 0] },
    { path: [[0, 7], [0, 14], [7, 14], [7, 12]], side: [0, 1] },
    { path: [[0, 7], [2, 7]], side: [1, 1] },
    { path: [[2, 7], [2, 12], [7, 12]], side: [0, 0] },
    { path: [[7, 12], [12, 12], [12, 2], [11, 2]], side: [0, 0] }
];

// A point and its heading so far along a path whose corners are rounded.
function trace(path) {
    var out = [], R = 1;
    function put(x, y) { out.push([x, y]); }
    put(path[0][0], path[0][1]);
    for (var k = 1; k < path.length - 1; ++k) {
        var a = path[k - 1], b = path[k], c = path[k + 1];
        var u = [Math.sign(b[0] - a[0]), Math.sign(b[1] - a[1])], v = [Math.sign(c[0] - b[0]), Math.sign(c[1] - b[1])];
        for (var s = 0; s <= 12; ++s) {
            var t = s / 12 * Math.PI / 2;
            put(b[0] - u[0] * R + (u[0] * Math.sin(t) + v[0] * (1 - Math.cos(t))) * R, b[1] - u[1] * R + (u[1] * Math.sin(t) + v[1] * (1 - Math.cos(t))) * R);
        }
    }
    put(path[path.length - 1][0], path[path.length - 1][1]);
    return out;
}

// Every domino: where it stands, which way the stroke runs there, and who is next to it.
function lay() {
    var all = [], meet = {};
    function add(x, y, tx, ty) { all.push({ x: (x - 7) * CELL, z: (y - 7) * CELL, tx: tx, tz: ty, near: [] }); return all.length - 1; }
    function join(a, b) { all[a].near.push(b); all[b].near.push(a); }
    // Where strokes meet one stands across the stroke that goes on.
    [[7, 0, 1, 0], [0, 7, 0, 1], [2, 7, 0, 1], [7, 12, 1, 0]].forEach(function (m) { meet[m[0] + "," + m[1]] = add(m[0], m[1], m[2], m[3]); });
    strokes.forEach(function (stroke) {
        var line = trace(stroke.path), far = [0];
        for (var k = 1; k < line.length; ++k) far.push(far[k - 1] + Math.hypot(line[k][0] - line[k - 1][0], line[k][1] - line[k - 1][1]));
        var from = meet[stroke.path[0].join(",")], to = meet[stroke.path[stroke.path.length - 1].join(",")], long = far[far.length - 1];
        var a = stroke.side[0] ? 0.72 : STEP, b = to === undefined ? 0 : stroke.side[1] ? 0.72 : STEP;
        var many = Math.max(1, Math.round((long - a - b) / STEP)), last = from;
        for (var n = 0; n <= many; ++n) {
            var at = a + (long - a - b) * n / many, i = 1;
            while (i < far.length - 1 && far[i] < at) ++i;
            var p = line[i - 1], q = line[i], t = (at - far[i - 1]) / Math.max(1e-6, far[i] - far[i - 1]), l = Math.hypot(q[0] - p[0], q[1] - p[1]);
            var id = add(p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t, (q[0] - p[0]) / l, (q[1] - p[1]) / l);
            if (last !== undefined) join(last, id);
            last = id;
        }
        if (to !== undefined) join(last, to);
    });
    return all;
}

// The order they fall in when `first` is pushed. Returns the texture the shaders
// read, two rows of RGBA32F: [x, z, heading, turn in the order] and
// [how many fall after it, the angle the last one ends at, 0, 0], how long it all is, and
// the way to the last of them for the camera.
function push(all, first) {
    var N = all.length, order = [], parent = [], kids = [], after = [], end = [], heading = [], open = [first];
    for (var k = 0; k < N; ++k) { order.push(1e9); parent.push(-1); kids.push([]); after.push(0); end.push(1.5); heading.push(0); }
    order[first] = 0;
    var seen = [];
    while (open.length) {
        open.sort(function (a, b) { return order[b] - order[a]; });
        var a = open.pop();
        if (seen.indexOf(a) >= 0) continue;
        seen.push(a);
        all[a].near.forEach(function (b) {
            var d = order[a] + Math.max(0.8, Math.hypot(all[a].x - all[b].x, all[a].z - all[b].z) / (CELL * STEP));
            if (d < order[b] - 1e-6) { order[b] = d; parent[b] = a; open.push(b); }
        });
    }
    for (var n = 0; n < N; ++n) if (parent[n] >= 0) kids[parent[n]].push(n);
    // Away from the one that hit it.
    for (var m = 0; m < N; ++m) {
        var from = parent[m] >= 0 ? all[parent[m]] : null, me = all[m], to = kids[m].length ? all[kids[m][0]] : null, way = 1;
        if (from) way = Math.sign((me.x - from.x) * me.tx + (me.z - from.z) * me.tz);
        if ((!from || Math.abs((me.x - from.x) * me.tx + (me.z - from.z) * me.tz) < 1) && to) way = Math.sign((to.x - me.x) * me.tx + (to.z - me.z) * me.tz);
        heading[m] = Math.atan2(me.tz * (way || 1), me.tx * (way || 1));
    }
    for (var s = seen.length - 1; s >= 0; --s) {
        var id = seen[s];
        if (!kids[id].length) {
            // The last of its line falls flat, unless another line comes the other way.
            after[id] = 0;
            end[id] = all[id].near.length > 1 ? 1.2 : 1.5;
        } else {
            // It leans on the one it hits, which is the next in its own stroke.
            var next = kids[id].reduce(function (best, k) {
                var turn = Math.abs(Math.cos(heading[k] - heading[id])), b = Math.abs(Math.cos(heading[best] - heading[id]));
                return turn > b ? k : best;
            }, kids[id][0]);
            after[id] = after[next] + order[next] - order[id];
            end[id] = end[next];
        }
    }
    var data = new Float32Array(N * 8), last = first;
    for (var i = 0; i < N; ++i) {
        data.set([all[i].x, all[i].z, heading[i], order[i]], i * 4);
        data.set([after[i], end[i], 0, 0], (N + i) * 4);
        if (order[i] > order[last]) last = i;
    }
    var way_ = [];
    for (var w = last; w >= 0; w = parent[w]) way_.unshift([order[w], all[w].x, all[w].z]);
    return { data: data.buffer, long: order[last], way: way_ };
}

// A block with rounded edges, half its size on every side of the middle.
function block(w, h, t, round) {
    var p = [], n = [], i = [], S = 5, half = [t / 2, h / 2, w / 2];
    // Rows close to the edges, where the rounding is.
    var at = [-1, -0.94, -0.5, 0.5, 0.94, 1];
    for (var f = 0; f < 6; ++f) {
        var axis = f >> 1, sign = f & 1 ? -1 : 1, a = (axis + 1) % 3, b = (axis + 2) % 3, first = p.length;
        for (var u = 0; u <= S; ++u) for (var v = 0; v <= S; ++v) {
            var c = [0, 0, 0], core = [0, 0, 0];
            c[axis] = sign * half[axis]; c[a] = ease(u, half[a]); c[b] = ease(v, half[b]);
            for (var k = 0; k < 3; ++k) core[k] = Math.max(-half[k] + round, Math.min(half[k] - round, c[k]));
            var d = Qt.vector3d(c[0] - core[0], c[1] - core[1], c[2] - core[2]).normalized();
            p.push(Qt.vector3d(core[0], core[1], core[2]).plus(d.times(round))); n.push(d);
            if (u < S && v < S) { var q = first + u * (S + 1) + v, r = q + S + 1; if (sign > 0) i.push(q, r, q + 1, q + 1, r, r + 1); else i.push(q, q + 1, r, q + 1, r + 1, r); }
        }
    }
    function ease(k, half_) { return k === 0 ? -half_ : k === S ? half_ : k === 1 ? -half_ + round * 0.45 : k === S - 1 ? half_ - round * 0.45 : k === 2 ? -half_ + round : half_ - round; }
    return { positions: p, normals: n, indexes: i };
}
