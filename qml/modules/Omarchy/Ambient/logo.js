.pragma library
// The Omarchy marks on their own pixel grid, top row first: the icon is 15x15
// and the wordmark 81x19 (logo.svg divided by its 15 px module).

var ICON = [
    "###############",
    "#......#......#",
    "#.######...##.#",
    "#.#.........#.#",
    "#.#.........#.#",
    "#.#.........#.#",
    "#.#.........#.#",
    "###.........#.#",
    "#.#.........#.#",
    "#.#.........#.#",
    "#.#.........#.#",
    "#.#.........#.#",
    "#.###########.#",
    "#......#......#",
    "########.######"
];

var WORDMARK = [
    ".................###.............................................................",
    "..#####......###########......#######....#######....#######....#...#......#...#..",
    ".#######....#############....########...########...########...##...##....##...##.",
    "###...###..###...###...###..###...###..###...###..###...###..###...###..###...###",
    "###...###..###...###...###..###...###..###...###..###...###..###...###..###...###",
    "###...###..###...###...###..###...###..###...###..###...##...###...###..###...###",
    "###...###..###...###...###..###...###..###...###..###...#....###...###..###...###",
    "###...###..###...###...###..###...###..###...###..###........###...###..###...###",
    "###...###..###...###...###.##########.#########...###.......###########.#########",
    "###...###..###...###...###.##########.########....###......###########..#########",
    "###...###..###...###...###..###...###..###........###........###...###........###",
    "###...###..###...###...###..###...###.##########..###...#....###...###...##...###",
    "###...###..###...###...###..###...###.##########..###...##...###...###..###...###",
    "###...###..###...###...###..###...###..###...###..###...###..###...###..###...###",
    "###...###..###...###...###..###...###..###...###..###...###..###...###..###...###",
    ".#######....##...###...##...###...##...###...###..########...###...##....#######.",
    "..#####......#...###...#....###...#....###...###..#######....###...#......#####..",
    ".......................................###...##..................................",
    ".......................................###...#..................................."
];

function rows(kind) { return kind === "wordmark" ? WORDMARK : ICON; }

function filled(g, x, y) {
    return y >= 0 && y < g.length && x >= 0 && x < g[0].length && g[y][x] === "#";
}

// Steps from a starting cell along the strokes, 0..1: what lets light run
// through the mark instead of across it. Islands start one after another.
function distances(g) {
    var w = g[0].length, h = g.length, d = [], far = 1, start = 0;
    for (var i = 0; i < w * h; ++i) d.push(-1);
    for (var sx = 0; sx < w; ++sx) for (var sy = 0; sy < h; ++sy) {
        if (!filled(g, sx, sy) || d[sy * w + sx] >= 0) continue;
        var queue = [[sx, sy]];
        d[sy * w + sx] = start;
        for (var q = 0; q < queue.length; ++q) {
            var c = queue[q], at = d[c[1] * w + c[0]];
            far = Math.max(far, at);
            [[1, 0], [-1, 0], [0, 1], [0, -1]].forEach(function (s) {
                var x = c[0] + s[0], y = c[1] + s[1];
                if (filled(g, x, y) && d[y * w + x] < 0) {
                    d[y * w + x] = at + 1;
                    queue.push([x, y]);
                }
            });
        }
        start = far * 0.5;
    }
    return d.map(function (v) { return v < 0 ? 0 : v / far; });
}

// The mark as solid geometry, one unit per cell, centered on the origin and
// facing +z. `split` closes every cell so the pieces can fly apart.
// uv0 = (distance along the stroke, 0 front .. 1 side), uv1 = cell center.
function build(kind, depth, bevel, split) {
    var g = rows(kind), w = g[0].length, h = g.length, dist = distances(g);
    var pos = [], nor = [], uv0 = [], uv1 = [], idx = [];
    var hz = depth / 2, b = bevel, V = Qt.vector3d;

    function tri(p, q, r, n, side, cell, d) {
        var base = pos.length;
        [p, q, r].forEach(function (v) {
            pos.push(v); nor.push(n);
            uv0.push(Qt.vector2d(d, side)); uv1.push(cell);
            idx.push(base++);
        });
    }
    function quad(p, q, r, s, side, cell, d) {
        // Two flat triangles, so a bevel meeting an inner corner stays crisp.
        [[p, q, r], [p, r, s]].forEach(function (t) {
            var n = t[1].minus(t[0]).crossProduct(t[2].minus(t[0]));
            if (n.length() > 1e-6) tri(t[0], t[1], t[2], n.normalized(), side, cell, d);
        });
    }

    for (var gy = 0; gy < h; ++gy) for (var gx = 0; gx < w; ++gx) {
        if (!filled(g, gx, gy)) continue;
        var open = function (dx, dy) { return split || !filled(g, gx + dx, gy + dy); };
        var x0 = gx - w / 2, y0 = h / 2 - gy - 1;
        var cell = Qt.vector2d(x0 + 0.5, y0 + 0.5), d = dist[gy * w + gx];
        var at = [0, b, 1 - b, 1];
        // Corners of the 4x4 patch that sit on the outline drop by the bevel.
        var low = function (i, j) {
            var dx = i === 0 ? -1 : i === 3 ? 1 : 0, dy = j === 0 ? 1 : j === 3 ? -1 : 0;
            return (dx && open(dx, 0)) || (dy && open(0, dy)) || (dx && dy && open(dx, dy));
        };
        [1, -1].forEach(function (f) {
            var p = function (i, j) { return V(x0 + at[i], y0 + at[j], f * (hz - (low(i, j) ? b : 0))); };
            for (var j = 0; j < 3; ++j) for (var i = 0; i < 3; ++i) {
                var a = p(i, j), c = p(i + 1, j), e = p(i + 1, j + 1), k = p(i, j + 1);
                var edge = low(i, j) || low(i + 1, j) || low(i + 1, j + 1) || low(i, j + 1) ? 0.5 : 0;
                if (f > 0) quad(a, c, e, k, edge, cell, d);
                else quad(c, a, k, e, edge, cell, d);
            }
        });
        var z = hz - b, x1 = x0 + 1, y1 = y0 + 1;
        if (open(1, 0)) quad(V(x1, y0, z), V(x1, y0, -z), V(x1, y1, -z), V(x1, y1, z), 1, cell, d);
        if (open(-1, 0)) quad(V(x0, y0, -z), V(x0, y0, z), V(x0, y1, z), V(x0, y1, -z), 1, cell, d);
        if (open(0, -1)) quad(V(x0, y1, z), V(x1, y1, z), V(x1, y1, -z), V(x0, y1, -z), 1, cell, d);
        if (open(0, 1)) quad(V(x0, y0, -z), V(x1, y0, -z), V(x1, y0, z), V(x0, y0, z), 1, cell, d);
    }
    return { positions: pos, normals: nor, uv0s: uv0, uv1s: uv1, indexes: idx };
}

// The same solid in as few triangles as it takes, without bevels: for swarms of
// small copies. uv0.y is 0 on the faces and 1 on the sides, as in build().
function slab(kind, depth) {
    var g = rows(kind), w = g[0].length, h = g.length, z = depth / 2, V = Qt.vector3d;
    var pos = [], nor = [], uv0 = [], uv1 = [], idx = [];

    function quad(p, q, r, s, side) {
        var n = q.minus(p).crossProduct(r.minus(p)).normalized(), base = pos.length;
        [p, q, r, s].forEach(function (v) {
            pos.push(v); nor.push(n);
            uv0.push(Qt.vector2d(0, side)); uv1.push(Qt.vector2d(0, 0));
        });
        [0, 1, 2, 0, 2, 3].forEach(function (i) { idx.push(base + i); });
    }
    // Calls `each(from, to)` for every unbroken run where `test` holds.
    function runs(length, test, each) {
        for (var i = 0; i < length; ++i) {
            var from = i;
            while (i < length && test(i)) ++i;
            if (i > from) each(from, i);
        }
    }

    var X = function (x) { return x - w / 2; }, Y = function (y) { return h / 2 - y; };
    var done = {};
    for (var y = 0; y < h; ++y) for (var x = 0; x < w; ++x) {
        var fresh = function (cx, cy) { return filled(g, cx, cy) && !done[cy * w + cx]; };
        if (!fresh(x, y)) continue;
        var x2 = x, y2 = y;
        while (fresh(x2 + 1, y)) ++x2;
        if (x2 === x) while (fresh(x, y2 + 1)) ++y2;
        for (var cy = y; cy <= y2; ++cy) for (var cx = x; cx <= x2; ++cx) done[cy * w + cx] = true;
        var l = X(x), r = X(x2 + 1), t = Y(y), b = Y(y2 + 1);
        quad(V(l, b, z), V(r, b, z), V(r, t, z), V(l, t, z), 0);
        quad(V(r, b, -z), V(l, b, -z), V(l, t, -z), V(r, t, -z), 0);
    }
    for (var line = 0; line < h; ++line) {
        var ly = line;
        runs(w, function (i) { return filled(g, i, ly) && !filled(g, i, ly - 1); }, function (a, b) {
            quad(V(X(a), Y(ly), z), V(X(b), Y(ly), z), V(X(b), Y(ly), -z), V(X(a), Y(ly), -z), 1);
        });
        runs(w, function (i) { return filled(g, i, ly) && !filled(g, i, ly + 1); }, function (a, b) {
            quad(V(X(a), Y(ly + 1), -z), V(X(b), Y(ly + 1), -z), V(X(b), Y(ly + 1), z), V(X(a), Y(ly + 1), z), 1);
        });
    }
    for (var column = 0; column < w; ++column) {
        var lx = column;
        runs(h, function (i) { return filled(g, lx, i) && !filled(g, lx + 1, i); }, function (a, b) {
            quad(V(X(lx + 1), Y(b), z), V(X(lx + 1), Y(b), -z), V(X(lx + 1), Y(a), -z), V(X(lx + 1), Y(a), z), 1);
        });
        runs(h, function (i) { return filled(g, lx, i) && !filled(g, lx - 1, i); }, function (a, b) {
            quad(V(X(lx), Y(b), -z), V(X(lx), Y(b), z), V(X(lx), Y(a), z), V(X(lx), Y(a), -z), 1);
        });
    }
    return { positions: pos, normals: nor, uv0s: uv0, uv1s: uv1, indexes: idx };
}
