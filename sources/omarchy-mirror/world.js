.pragma library
// A sheet to be raised into land, and a rock. Flat shading, so every face has its own corners.
function blank() { return { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] }; }

// x from -1 to 1 and y from 0 to 1.
function sheet(nx, ny) {
    var m = blank(), V = Qt.vector3d;
    for (var j = 0; j <= ny; ++j) for (var i = 0; i <= nx; ++i) {
        m.positions.push(V(i / nx * 2 - 1, j / ny, 0)); m.normals.push(V(0, 0, 1));
        if (i && j) { var b = j * (nx + 1) + i, a = b - nx - 1; m.indexes.push(a - 1, a, b, a - 1, b, b - 1); }
    }
    return m;
}
function rock() {
    var t = (1 + Math.sqrt(5)) / 2, m = blank(), seed = 3;
    var p = [[-1, t, 0], [1, t, 0], [-1, -t, 0], [1, -t, 0], [0, -1, t], [0, 1, t], [0, -1, -t], [0, 1, -t], [t, 0, -1], [t, 0, 1], [-t, 0, -1], [-t, 0, 1]];
    var f = [[0, 11, 5], [0, 5, 1], [0, 1, 7], [0, 7, 10], [0, 10, 11], [1, 5, 9], [5, 11, 4], [11, 10, 2], [10, 7, 6], [7, 1, 8], [3, 9, 4], [3, 4, 2], [3, 2, 6], [3, 6, 8], [3, 8, 9], [4, 9, 5], [2, 4, 11], [6, 2, 10], [8, 6, 7], [9, 8, 1]];
    function unit(a) { var l = Math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); return [a[0] / l, a[1] / l, a[2] / l]; }
    function mid(a, b) { return unit([a[0] + b[0], a[1] + b[1], a[2] + b[2]]); }
    var tris = f.map(function (k) { return k.map(function (i) { return unit(p[i]); }); });
    for (var s = 0; s < 3; ++s) {
        var next = [];
        tris.forEach(function (q) { var a = mid(q[0], q[1]), b = mid(q[1], q[2]), c = mid(q[2], q[0]); next.push([q[0], a, c], [a, q[1], b], [c, b, q[2]], [a, b, c]); });
        tris = next;
    }
    function lump(a) {
        // Broken along planes, flat on top, hanging in points below.
        var r = 1 + 0.20 * Math.sin(a[0] * 3.1 + 1) * Math.sin(a[2] * 2.7) + 0.12 * Math.sin(a[0] * 7.3 + a[1] * 5.1) + 0.08 * Math.sin(a[2] * 11 + a[1] * 9 + a[0] * 4);
        r = Math.round(r * 9) / 9 * 0.6 + r * 0.4;
        var y = a[1] > 0 ? a[1] * 0.42 : a[1] * (1.0 + 0.7 * Math.pow(Math.abs(Math.sin(a[0] * 4 + 1) * Math.cos(a[2] * 4)), 0.7));
        return [a[0] * r, y * r, a[2] * r];
    }
    tris.forEach(function (q) {
        var v = q.map(lump), u = [0, 1, 2].map(function (i) { return v[1][i] - v[0][i]; }), w = [0, 1, 2].map(function (i) { return v[2][i] - v[0][i]; });
        var n = unit([u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]]), k = m.positions.length;
        v.forEach(function (c) { m.positions.push(Qt.vector3d(c[0], c[1], c[2])); m.normals.push(Qt.vector3d(n[0], n[1], n[2])); });
        m.indexes.push(k, k + 1, k + 2);
    });
    return m;
}
function build() { return { sheet: sheet(90, 130), rock: rock() }; }
