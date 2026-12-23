.pragma library
// A 60% board: name, legend, width in units. `tone` picks the cap's color:
// 0 letters, 1 modifiers, 2 Super, 3 Return, 4 Escape, 5 the space bar.
var PITCH = 19;
var ROWS = [
    [["Esc", "esc", 1, 4], "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "=", ["Backspace", "󰁮", 2, 1]],
    [["Tab", "tab", 1.5, 1], "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "[", "]", ["\\", "\\", 1.5, 1]],
    [["Caps", "caps", 1.75, 1], "A", "S", "D", "F", "G", "H", "J", "K", "L", ";", "'", ["Return", "󰌑", 2.25, 3]],
    [["Shift", "shift", 2.25, 1], "Z", "X", "C", "V", "B", "N", "M", ",", ".", "/", ["Shift R", "shift", 2.75, 1]],
    [["Ctrl", "ctrl", 1.25, 1], ["Super", "", 1.25, 2], ["Alt", "alt", 1.25, 1], ["Space", "", 6.25, 5],
     ["Alt R", "alt", 1.25, 1], ["Super R", "", 1.25, 1], ["Menu", "󰍜", 1.25, 1], ["Ctrl R", "ctrl", 1.25, 1]]
];

var ALL = (function () {
    var all = [];
    ROWS.forEach(function (row, r) {
        var x = -7.5;
        row.forEach(function (k) {
            if (typeof k === "string") k = [k, k, 1, 0];
            all.push({ name: k[0], label: k[1], w: k[2], tone: k[3], x: (x + k[2] / 2) * PITCH, z: (r - 2) * PITCH });
            x += k[2];
        });
    });
    return all;
})();

function find(name) {
    for (var i = 0; i < ALL.length; ++i) if (ALL[i].name === name) return i;
    return -1;
}

function under(x, z) {
    for (var i = 0; i < ALL.length; ++i) {
        if (Math.abs(ALL[i].x - x) < ALL[i].w * PITCH / 2 && Math.abs(ALL[i].z - z) < PITCH / 2) return i;
    }
    return -1;
}

function home(a, b) {
    var p = ALL[find(a)], q = ALL[find(b)];
    return Qt.vector4d(p.x, p.z, q.x, q.z);
}

// One key cap, a unit wide: rings of a rounded square from the skirt up over
// the edge into the dish. The shader pulls the halves apart for wide keys, so
// uv0 holds the side a corner belongs to and how far in it is.
function cap() {
    var V = Qt.vector3d, pos = [], nor = [], uv = [], idx = [], N = 32;
    // Half width, corner radius, height.
    var rings = [[8.7, 2.0, -2.0], [8.7, 2.0, 0.5], [7.1, 2.6, 8.4], [6.8, 2.6, 9.2], [6.2, 2.5, 9.6], [5.4, 2.3, 9.45], [3.4, 1.6, 9.1], [1.2, 0.6, 8.95], [0.01, 0.004, 8.93]];
    var at = function (r, k) {
        var a = (k + 0.5) / N * Math.PI * 2, c = Math.cos(a), s = Math.sin(a);
        var flat = r[0] - r[1];
        return V((c > 0 ? flat : -flat) + c * r[1], r[2], (s > 0 ? flat : -flat) + s * r[1]);
    };
    rings.forEach(function (r, i) {
        for (var k = 0; k < N; ++k) {
            var p = at(r, k), a = (k + 0.5) / N * Math.PI * 2;
            // The slope between the neighbouring rings, leaning along the corner's own direction.
            var lo = rings[Math.max(0, i - 1)], hi = rings[Math.min(rings.length - 1, i + 1)];
            var run = lo[0] - hi[0], rise = hi[2] - lo[2], len = Math.hypot(run, rise) || 1;
            pos.push(p);
            nor.push(V(Math.cos(a) * rise / len, run / len, Math.sin(a) * rise / len).normalized());
            uv.push(Qt.vector2d(Math.cos(a) > 0 ? 1 : -1, i / (rings.length - 1)));
        }
    });
    for (var i = 0; i + 1 < rings.length; ++i) for (var k = 0; k < N; ++k) {
        var a = i * N + k, b = i * N + (k + 1) % N, c = a + N, d = b + N;
        idx.push(a, c, b, b, c, d);
    }
    return { positions: pos, normals: nor, uv0s: uv, indexes: idx };
}
