.pragma library
// What the Omarchy mark leaves behind when it moves: its outline, `rings` times over from
// now (z = 0) to the oldest moment (z = 1), and its face at both ends. x and y run -1..1
// across the mark; the shader knows where it was at each moment.
var ICON = [
    "###############", "#......#......#", "#.######...##.#", "#.#.........#.#", "#.#.........#.#",
    "#.#.........#.#", "#.#.........#.#", "###.........#.#", "#.#.........#.#", "#.#.........#.#",
    "#.#.........#.#", "#.#.........#.#", "#.###########.#", "#......#......#", "########.######"
];
function lit(x, y) { return x >= 0 && y >= 0 && x < 15 && y < 15 && ICON[y][x] === "#"; }

function trail(rings) {
    var pos = [], nrm = [], idx = [], V = Qt.vector3d;
    function X(x) { return x / 7.5 - 1; }
    // A wall along everything it was, from corner to corner of its outline.
    function wall(ax, ay, bx, by, nx, ny) {
        var base = pos.length, n = V(nx, -ny, 0);
        for (var r = 0; r <= rings; ++r) {
            pos.push(V(X(ax), -X(ay), r / rings), V(X(bx), -X(by), r / rings)); nrm.push(n, n);
            if (r) { var b = base + r * 2; idx.push(b - 2, b - 1, b, b, b - 1, b + 1); }
        }
    }
    [-1, 1].forEach(function (s) {
        for (var a = 0; a < 15; ++a) for (var b = 0; b < 15; ++b) {
            var from = b;
            while (b < 15 && lit(b, a) && !lit(b, a + s)) ++b;
            if (b > from) wall(from, s > 0 ? a + 1 : a, b, s > 0 ? a + 1 : a, 0, s);
            from = b;
        }
        for (var c = 0; c < 15; ++c) for (var d = 0; d < 15; ++d) {
            var start = d;
            while (d < 15 && lit(c, d) && !lit(c + s, d)) ++d;
            if (d > start) wall(s > 0 ? c + 1 : c, start, s > 0 ? c + 1 : c, d, s, 0);
        }
    });
    for (var end = 0; end < 2; ++end) for (var y = 0; y < 15; ++y) for (var x = 0; x < 15; ++x) {
        if (!lit(x, y)) continue;
        var from2 = x, base2 = pos.length, n2 = V(0, 0, end ? -1 : 1);
        while (x < 14 && lit(x + 1, y)) ++x;
        pos.push(V(X(from2), -X(y + 1), end), V(X(x + 1), -X(y + 1), end), V(X(x + 1), -X(y), end), V(X(from2), -X(y), end));
        nrm.push(n2, n2, n2, n2); idx.push(base2, base2 + 1, base2 + 2, base2, base2 + 2, base2 + 3);
    }
    return { positions: pos, normals: nrm, indexes: idx };
}
