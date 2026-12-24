.pragma library
// Smooth balls, a ragged stone, and a sheet to be rolled into tubes or raised into land.
function blank() { return { positions: [], normals: [], indexes: [] }; }

// x from 0 to 1 around or across, y from 0 to 1 along.
function sheet(nx, ny) {
    var m = blank(), V = Qt.vector3d;
    for (var j = 0; j <= ny; ++j) for (var i = 0; i <= nx; ++i) {
        m.positions.push(V(i / nx, j / ny, 0)); m.normals.push(V(0, 0, 1));
        if (i && j) { var b = j * (nx + 1) + i, a = b - nx - 1; m.indexes.push(a - 1, a, b, a - 1, b, b - 1); }
    }
    return m;
}
function unit(a) { var l = Math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); return [a[0] / l, a[1] / l, a[2] / l]; }
// Corners are shared: every one is made once.
function ball(times) {
    var t = (1 + Math.sqrt(5)) / 2, m = blank();
    var p = [[-1, t, 0], [1, t, 0], [-1, -t, 0], [1, -t, 0], [0, -1, t], [0, 1, t], [0, -1, -t], [0, 1, -t], [t, 0, -1], [t, 0, 1], [-t, 0, -1], [-t, 0, 1]].map(unit);
    var f = [[0, 11, 5], [0, 5, 1], [0, 1, 7], [0, 7, 10], [0, 10, 11], [1, 5, 9], [5, 11, 4], [11, 10, 2], [10, 7, 6], [7, 1, 8], [3, 9, 4], [3, 4, 2], [3, 2, 6], [3, 6, 8], [3, 8, 9], [4, 9, 5], [2, 4, 11], [6, 2, 10], [8, 6, 7], [9, 8, 1]];
    for (var s = 0; s < times; ++s) {
        var made = {}, next = [];
        var mid = function (a, b) {
            var k = a < b ? a * 100000 + b : b * 100000 + a;
            if (made[k] === undefined) { made[k] = p.length; p.push(unit([p[a][0] + p[b][0], p[a][1] + p[b][1], p[a][2] + p[b][2]])); }
            return made[k];
        };
        f.forEach(function (q) { var a = mid(q[0], q[1]), b = mid(q[1], q[2]), c = mid(q[2], q[0]); next.push([q[0], a, c], [a, q[1], b], [c, b, q[2]], [a, b, c]); });
        f = next;
    }
    p.forEach(function (a) { var v = Qt.vector3d(a[0], a[1], a[2]); m.positions.push(v); m.normals.push(v); });
    f.forEach(function (q) { m.indexes.push(q[0], q[1], q[2]); });
    return m;
}
function build() { return { ball: ball(5), bead: ball(3), tube: sheet(16, 52), land: sheet(110, 120) }; }
