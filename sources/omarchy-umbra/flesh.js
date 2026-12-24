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
// Balls from rough to smooth. The finest is off a circle by half a pixel at most where it is used, so more would not be seen.
function build(quality) {
    var low = quality < 1;
    return {
        balls: (low ? [2, 3, 4] : [3, 4, 5]).map(function (n) { return ordered(ball(n), 24); }), bead: ordered(ball(2), 24), stone: ordered(ball(low ? 2 : 3), 24),
        tube: ordered(low ? sheet(10, 40) : sheet(16, 52), 24), pillar: ordered(sheet(low ? 16 : 24, 52), 24), land: ordered(low ? sheet(74, 80) : sheet(110, 120), 24)
    };
}
// The same triangles in an order that reuses the card's last transformed corners:
// each one is then worked out about once instead of twice (Sander's "Tipsify").
function ordered(m, cache) {
    var idx = m.indexes, nv = m.positions.length, nt = idx.length / 3, live = new Array(nv), of = new Array(nv), out = [], done = new Array(nt), stamp = new Array(nv), dead = [], time = cache + 1, next = 0, f = 0;
    for (var v = 0; v < nv; ++v) { live[v] = 0; of[v] = []; stamp[v] = 0; }
    for (var i = 0; i < idx.length; ++i) { live[idx[i]]++; of[idx[i]].push(i / 3 | 0); }
    while (f >= 0) {
        var ring = [];
        for (var k = 0; k < of[f].length; ++k) {
            var t = of[f][k];
            if (done[t]) continue;
            for (var j = 0; j < 3; ++j) {
                var w = idx[3 * t + j];
                out.push(w); dead.push(w); ring.push(w); live[w]--;
                if (time - stamp[w] > cache) stamp[w] = time++;
            }
            done[t] = true;
        }
        f = -1;
        var best = -1;
        for (var r = 0; r < ring.length; ++r) {
            var c = ring[r];
            if (live[c] <= 0) continue;
            var p = time - stamp[c] + 2 * live[c] <= cache ? time - stamp[c] : 0;
            if (p > best) { best = p; f = c; }
        }
        while (f < 0 && dead.length) { var d = dead.pop(); if (live[d] > 0) f = d; }
        while (f < 0 && next < nv) { if (live[next] > 0) f = next; next++; }
    }
    m.indexes = out;
    return m;
}
