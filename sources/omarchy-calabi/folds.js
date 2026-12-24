.pragma library
// The Omarchy mark as a sheet that can be bent: every lit cell of its 15 x 15 is cut in
// k x k, with a front, a back and walls where the mark ends, and between them there is a
// pane. x and y run -1..1 across the mark and z is -1 or 1, which side of the sheet, or
// 0 in the pane; the shader gives it its thickness.
var ICON = [
    "###############", "#......#......#", "#.######...##.#", "#.#.........#.#", "#.#.........#.#",
    "#.#.........#.#", "#.#.........#.#", "###.........#.#", "#.#.........#.#", "#.#.........#.#",
    "#.#.........#.#", "#.#.........#.#", "#.###########.#", "#......#......#", "########.######"
];
function lit(x, y) { return x >= 0 && y >= 0 && x < 15 && y < 15 && ICON[y][x] === "#"; }

function sheet(k) {
    var pos = [], nrm = [], idx = [], V = Qt.vector3d;
    function at(c, i) { return (c + i / k) / 7.5 - 1; }
    for (var y = 0; y < 15; ++y) for (var x = 0; x < 15; ++x) {
        var solid = lit(x, y);
        for (var f = 1; f > -2; f -= 2) {
            if (!solid && f < 0) break;
            var base = pos.length;
            for (var j = 0; j <= k; ++j) for (var i = 0; i <= k; ++i) {
                pos.push(V(at(x, i), -at(y, j), solid ? f : 0)); nrm.push(V(0, 0, f));
                if (i && j) { var b = base + j * (k + 1) + i, a = b - k - 1; idx.push(a - 1, b - 1, b, a - 1, b, a); }
            }
        }
        if (solid) [[1, 0], [-1, 0], [0, 1], [0, -1]].forEach(function (s) {
            if (lit(x + s[0], y + s[1])) return;
            var base = pos.length;
            for (var i = 0; i <= k; ++i) {
                var px = s[0] ? at(x, s[0] > 0 ? k : 0) : at(x, i), py = s[1] ? at(y, s[1] > 0 ? k : 0) : at(y, i);
                pos.push(V(px, -py, 1), V(px, -py, -1)); nrm.push(V(s[0], -s[1], 0), V(s[0], -s[1], 0));
                if (i) { var b = base + i * 2; idx.push(b - 2, b - 1, b, b, b - 1, b + 1); }
            }
        });
    }
    return { positions: pos, normals: nrm, indexes: idx };
}
