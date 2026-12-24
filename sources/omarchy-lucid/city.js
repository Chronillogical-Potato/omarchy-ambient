.pragma library
.import "mark.js" as Mark
// One block of the city, the block whose plan is the Omarchy mark, a piece of street
// and a car. Units are meters, more or less.
//
// uv0 = (bays along the wall, height), uv1 = (part, which wall), where parts are
// 0 wall, 1 slate, 2 zinc, 3 dormer, 4 railing, 5 stone ledge, 6 chimney
var TILE = 64, STREET = 15, HALF = (TILE - STREET) / 2;
var EAVES = 20.2;

function blank() { return { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] }; }
function quad(m, a, b, c, d, n, uv, part, wall) {
    var V = Qt.vector3d, U = Qt.vector2d, k = m.positions.length;
    [a, b, c, d].forEach(function (p, i) {
        m.positions.push(V(p[0], p[1], p[2])); m.normals.push(V(n[0], n[1], n[2]));
        m.uv0s.push(U(uv[i][0], uv[i][1])); m.uv1s.push(U(part, wall));
    });
    m.indexes.push(k, k + 1, k + 2, k, k + 2, k + 3);
}

// height, how far in from the wall, part of what leads up to here
var FRONT = [[-14, 0, 0], [7.35, 0, 0], [7.35, -0.55, 5], [7.6, -0.55, 5], [7.6, 0, 5], [16.95, 0, 0], [16.95, -0.55, 5], [17.2, -0.55, 5], [17.2, 0, 5],
    [EAVES, 0, 0], [EAVES + 0.1, -0.9, 5], [EAVES + 0.7, -0.95, 5], [EAVES + 0.7, 0.25, 5], [EAVES + 5, 2.2, 1], [EAVES + 6.2, 5.4, 2]];
var YARD = [[-14, 0, 0], [EAVES, 0, 0], [EAVES + 0.1, -0.3, 5], [EAVES + 0.5, 0.2, 5], [EAVES + 5, 1.8, 1], [EAVES + 6.2, 5.4, 2]];

// A wall from p to q, whose insets go along mp and mq, with its profile. `n` looks out of it.
function wall(m, p, q, mp, mq, n, profile, bays, which, cuts) {
    function at(t, row) {
        var i = row[1], x0 = p[0] + mp[0] * i, z0 = p[1] + mp[1] * i, x1 = q[0] + mq[0] * i, z1 = q[1] + mq[1] * i;
        return [x0 + (x1 - x0) * t, row[0], z0 + (z1 - z0) * t];
    }
    for (var r = 1; r < profile.length; ++r) {
        var lo = profile[r - 1], hi = profile[r], up = hi[1] - lo[1], rise = hi[0] - lo[0], l = Math.sqrt(up * up + rise * rise);
        var nn = [n[0] * rise / l, up / l, n[1] * rise / l];
        for (var c = 0; c < cuts; ++c) {
            var a = c / cuts, b = (c + 1) / cuts;
            quad(m, at(a, lo), at(b, lo), at(b, hi), at(a, hi), nn, [[a * bays, lo[0]], [b * bays, lo[0]], [b * bays, hi[0]], [a * bays, hi[0]]], hi[2], which);
        }
    }
}
function rails(m, p, q, mp, mq, n, bays, which, cuts) {
    [7.6, 17.2].forEach(function (y) {
        for (var c = 0; c < cuts; ++c) {
            var P = [c / cuts, (c + 1) / cuts].map(function (t) { return [p[0] - mp[0] * 0.5 + (q[0] - mq[0] * 0.5 - p[0] + mp[0] * 0.5) * t, p[1] - mp[1] * 0.5 + (q[1] - mq[1] * 0.5 - p[1] + mp[1] * 0.5) * t]; });
            var a = c / cuts * bays, b = (c + 1) / cuts * bays;
            quad(m, [P[0][0], y, P[0][1]], [P[1][0], y, P[1][1]], [P[1][0], y + 1, P[1][1]], [P[0][0], y + 1, P[0][1]], [n[0], 0, n[1]], [[a, 0], [b, 0], [b, 1], [a, 1]], 4, which);
        }
    });
}
function box(m, c, s, along, part, which) {
    // `along` is the direction of its width; its front looks to the right of it.
    var w = [along[0] * s[0], along[1] * s[0]], d = [along[1] * s[2], -along[0] * s[2]], y0 = c[1], y1 = c[1] + s[1];
    function P(i, j, y) { return [c[0] + w[0] * i + d[0] * j, y, c[2] + w[1] * i + d[1] * j]; }
    var U = [[0, 0], [1, 0], [1, 1], [0, 1]], O = [[9, 0], [9, 0], [9, 1], [9, 1]], f = [along[1], 0, -along[0]], r = [along[0], 0, along[1]];
    quad(m, P(-0.5, 0.5, y0), P(0.5, 0.5, y0), P(0.5, 0.5, y1), P(-0.5, 0.5, y1), f, U, part, which);
    quad(m, P(0.5, 0.5, y0), P(0.5, -0.5, y0), P(0.5, -0.5, y1), P(0.5, 0.5, y1), r, O, part, which);
    quad(m, P(-0.5, -0.5, y0), P(-0.5, 0.5, y0), P(-0.5, 0.5, y1), P(-0.5, -0.5, y1), [-r[0], 0, -r[2]], O, part, which);
    quad(m, P(-0.5, 0.5, y1), P(0.5, 0.5, y1), P(0.5, -0.5, y1), P(-0.5, -0.5, y1), [0, 1, 0], O, part, which);
    if (part === 6) quad(m, P(0.5, -0.5, y0), P(-0.5, -0.5, y0), P(-0.5, -0.5, y1), P(0.5, -0.5, y1), [-f[0], 0, -f[2]], O, part, which);
}

// Around a corner the insets of both walls have to meet.
function miters(pts) {
    return pts.map(function (p, i) {
        var a = pts[(i + pts.length - 1) % pts.length], b = pts[(i + 1) % pts.length];
        function inn(u, v) { var x = v[0] - u[0], z = v[1] - u[1], l = Math.sqrt(x * x + z * z); return [z / l, -x / l]; }
        var n = inn(a, p), k = inn(p, b), d = 1 + n[0] * k[0] + n[1] * k[1];
        return [(n[0] + k[0]) / d, (n[1] + k[1]) / d];
    });
}
function ring(half, cut) {
    var h = half, c = half - cut;
    // Seen from above with z down: the inside is on the right hand.
    return [[c, h], [h, c], [h, -c], [c, -h], [-c, -h], [-h, -c], [-h, c], [-c, h]];
}

function block() {
    var m = blank(), seed = 5, rnd = function () { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };
    var out = ring(HALF, 5.5), mo = miters(out), yard = ring(HALF - 10.8, 2.6), my = miters(yard);
    for (var i = 0; i < 8; ++i) {
        var j = (i + 1) % 8, p = out[i], q = out[j], x = q[0] - p[0], z = q[1] - p[1], l = Math.sqrt(x * x + z * z), n = [-z / l, x / l];
        var bays = Math.max(2, Math.round(l / 3.3)), cuts = Math.max(1, Math.round(l / 6));
        wall(m, p, q, mo[i], mo[j], n, FRONT, bays, i, cuts);
        rails(m, p, q, mo[i], mo[j], n, bays, i, cuts);
        for (var b = 0; b < bays; ++b) {
            if (l > 10 && b % 2 === 0 && rnd() < 0.9) {
                var t = (b + 0.5) / bays, d = 1.25;
                box(m, [p[0] + x * t - n[0] * d, EAVES + 1.1, p[1] + z * t - n[1] * d], [1.7, 2.7, 1.9], [x / l, z / l].map(function (v) { return -v; }), 3, i);
            }
        }
        if (l > 10) for (var k = 0; k < 3; ++k) {
            var u = (k + 0.5) / 3 + (rnd() - 0.5) * 0.1;
            box(m, [p[0] + x * u - n[0] * 5.4, EAVES + 4.6, p[1] + z * u - n[1] * 5.4], [0.7, 2.5 + rnd() * 0.8, 2.4 + rnd() * 1.6], [x / l, z / l], 6, i);
        }
        // The yard's walls look the other way.
        var a = yard[j], e = yard[i], yl = Math.sqrt((e[0] - a[0]) * (e[0] - a[0]) + (e[1] - a[1]) * (e[1] - a[1]));
        wall(m, a, e, [-my[j][0], -my[j][1]], [-my[i][0], -my[i][1]], [-n[0], -n[1]], YARD, Math.max(1, Math.round(yl / 3.3)), 8 + i, Math.max(1, Math.round(yl / 7)));
    }
    return m;
}

// Three blocks by three, and the streets between them, taken by one building.
function markBlock() {
    var m = blank(), g = Mark.ICON, size = (TILE * 3 - STREET) / 15, o = -7.5 * size, seed = 9;
    var on = function (x, y) { return y >= 0 && y < 15 && x >= 0 && x < 15 && g[y][x] === "#"; };
    for (var y = 0; y < 15; ++y) for (var x = 0; x < 15; ++x) {
        if (!on(x, y)) continue;
        var inset = function (sx, sy) {
            var a = on(x + sx, y), b = on(x, y + sy), c = on(x + sx, y + sy);
            if (!a && !b) return [-sx, -sy];
            if (!a) return c ? [-sx, sy] : [-sx, 0];
            if (!b) return c ? [sx, -sy] : [0, -sy];
            return c ? [0, 0] : [-sx, -sy];
        };
        var at = function (sx, sy) { return [o + (x + (sx + 1) / 2) * size, o + (y + (sy + 1) / 2) * size]; };
        // Corners in the order that has the inside on the right hand.
        [[[-1, -1], [-1, 1], [-1, 0]], [[-1, 1], [1, 1], [0, 1]], [[1, 1], [1, -1], [1, 0]], [[1, -1], [-1, -1], [0, -1]]].forEach(function (s, i) {
            if (on(x + s[2][0], y + s[2][1])) return;
            var p = at(s[0][0], s[0][1]), q = at(s[1][0], s[1][1]), mp = inset(s[0][0], s[0][1]), mq = inset(s[1][0], s[1][1]);
            wall(m, p, q, mp, mq, s[2], FRONT, 4, 20 + i, 2);
            rails(m, p, q, mp, mq, s[2], 4, 20 + i, 2);
            var dx = (q[0] - p[0]) / size, dz = (q[1] - p[1]) / size;
            [0.25, 0.75].forEach(function (t) {
                box(m, [p[0] + (q[0] - p[0]) * t - s[2][0] * 1.25, EAVES + 1.1, p[1] + (q[1] - p[1]) * t - s[2][1] * 1.25], [1.7, 2.7, 1.9], [-dx, -dz], 3, 20 + i);
            });
        });
        var c = [[-1, 1], [1, 1], [1, -1], [-1, -1]].map(function (s) { var p = at(s[0], s[1]), i = inset(s[0], s[1]); return [p[0] + i[0] * 5.4, EAVES + 6.2, p[1] + i[1] * 5.4]; });
        quad(m, c[0], c[1], c[2], c[3], [0, 1, 0], [[0, 0], [1, 0], [1, 1], [0, 1]], 2, 24);
    }
    return m;
}

function ground() {
    var m = blank(), n = 10, s = TILE / n;
    for (var j = 0; j < n; ++j) for (var i = 0; i < n; ++i) {
        var x = -TILE / 2 + i * s, z = -TILE / 2 + j * s;
        quad(m, [x, 0, z + s], [x + s, 0, z + s], [x + s, 0, z], [x, 0, z], [0, 1, 0], [[x, z + s], [x + s, z + s], [x + s, z], [x, z]], 0, 0);
    }
    return m;
}

// A small car, nose to -z: parts 0 paint, 1 glass, 2 rubber, 3 front lamps, 4 rear lamps
function car() {
    var m = blank(), W = 0.88, side = [[-2.05, 0.35], [-2.1, 0.75], [-1.95, 0.92], [-0.95, 1.05], [-0.3, 1.52], [0.95, 1.55], [1.7, 1.08], [2.05, 0.98], [2.1, 0.4]];
    for (var i = 1; i < side.length; ++i) {
        var a = side[i - 1], b = side[i], dz = b[0] - a[0], dy = b[1] - a[1], l = Math.sqrt(dz * dz + dy * dy), part = i === 4 || i === 6 ? 1 : i === 1 ? 3 : i === 8 ? 4 : 0;
        var wa = a[1] > 1.3 ? W * 0.8 : W, wb = b[1] > 1.3 ? W * 0.8 : W;
        quad(m, [wa, a[1], a[0]], [-wa, a[1], a[0]], [-wb, b[1], b[0]], [wb, b[1], b[0]], [0, dz / l, -dy / l], [[1, 0], [-1, 0], [-1, 1], [1, 1]], part, 0);
        [1, -1].forEach(function (s) {
            // Sides, down to the sill; the cabin is glass.
            var glass = i >= 4 && i <= 6;
            quad(m, [s * wa, glass ? 1.03 : 0.35, a[0]], [s * wb, glass ? 1.03 : 0.35, b[0]], [s * wb, b[1], b[0]], [s * wa, a[1], a[0]], [s, 0.1, 0], [[0, 0], [1, 0], [1, 1], [0, 1]], glass ? 1 : 0, 1);
            if (glass) quad(m, [s * W, 0.35, a[0]], [s * W, 0.35, b[0]], [s * W, 1.04, b[0]], [s * W, 1.04, a[0]], [s, 0, 0], [[0, 0], [1, 0], [1, 1], [0, 1]], 0, 1);
        });
    }
    [[-1.3], [1.3]].forEach(function (z) { [1, -1].forEach(function (s) {
        for (var k = 0; k < 8; ++k) {
            var t = k / 8 * 6.283, u = (k + 1) / 8 * 6.283, x = s * (W + 0.03);
            quad(m, [x, 0.33, z[0]], [x, 0.33 + Math.sin(t) * 0.33, z[0] + Math.cos(t) * 0.33], [x, 0.33 + Math.sin(u) * 0.33, z[0] + Math.cos(u) * 0.33], [x, 0.33, z[0]], [s, 0, 0], [[0, 0], [1, 0], [1, 0], [0, 0]], 2, 1);
        }
    }); });
    return m;
}
function build() { return { block: block(), mark: markBlock(), ground: ground(), car: car() }; }
