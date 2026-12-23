.pragma library
// The house, its porch and tower, in meters, all in one mesh; villa.frag tells
// what a face is made of by its kind.
var V = Qt.vector3d, U = Qt.vector2d;
var WALL = 0, TILE = 1, BRICK = 2, WOOD = 3, GATE = 4, WINDOW = 5, POT = 6, STONE = 7, LANTERN = 8, IRON = 9, HEDGE = 10, TURF = 11, WATER = 12, SPRAY = 13;

function sheet() { return { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] }; }
function quad(m, a, b, c, d, kind, w, h) {
    var n = b.minus(a).crossProduct(d.minus(a)).normalized(), first = m.positions.length;
    [[a, 0, 0], [b, w, 0], [c, w, h], [d, 0, h]].forEach(function (q) {
        m.positions.push(q[0]); m.normals.push(n); m.uv0s.push(U(q[1], q[2])); m.uv1s.push(U(kind, h));
    });
    m.indexes.push(first, first + 1, first + 2, first, first + 2, first + 3);
}
function box(m, x0, y0, z0, x1, y1, z1, kind) {
    var X = x1 - x0, Y = y1 - y0, Z = z1 - z0;
    quad(m, V(x0, y0, z1), V(x1, y0, z1), V(x1, y1, z1), V(x0, y1, z1), kind, X, Y);
    quad(m, V(x1, y0, z0), V(x0, y0, z0), V(x0, y1, z0), V(x1, y1, z0), kind, X, Y);
    quad(m, V(x1, y0, z1), V(x1, y0, z0), V(x1, y1, z0), V(x1, y1, z1), kind, Z, Y);
    quad(m, V(x0, y0, z0), V(x0, y0, z1), V(x0, y1, z1), V(x0, y1, z0), kind, Z, Y);
    quad(m, V(x0, y1, z1), V(x1, y1, z1), V(x1, y1, z0), V(x0, y1, z0), kind, X, Z);
    quad(m, V(x0, y0, z0), V(x1, y0, z0), V(x1, y0, z1), V(x0, y0, z1), kind, X, Z);
}
// One slope of barrel tiles: from the eave a-b up along `up` (a vector as long
// as the slope). `left` and `right` say how far in the hips come at the top.
function slope(m, a, b, up, left, right) {
    var PITCH = 0.25, ROW = 0.36, ARC = 5;
    var along = b.minus(a), wide = along.length(), high = up.length(), n;
    along = along.times(1 / wide); up = up.times(1 / high);
    n = along.crossProduct(up);
    // The deck, dark between the tiles.
    var deck = n.times(-.012), l = a.plus(deck), r_ = b.plus(deck);
    quad(m, l, r_, r_.plus(up.times(high)).minus(along.times(right)), l.plus(up.times(high)).plus(along.times(left)), WOOD, wide, high);
    var columns = Math.round(wide / PITCH), pitch = wide / columns, seed = 5;
    var rnd = function () { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };
    for (var c = 0; c < columns; ++c) {
        var mid = (c + 0.5) * pitch, reach = high;
        if (left > 0) reach = Math.min(reach, mid / left * high);
        if (right > 0) reach = Math.min(reach, (wide - mid) / right * high);
        for (var r = 0; r * ROW < reach; ++r) {
            var t0 = r * ROW - 0.02, t1 = Math.min(reach, (r + 1) * ROW) + 0.02, first = m.positions.length, tone = rnd(), off = (rnd() - 0.5) * 0.016;
            for (var k = 0; k <= ARC; ++k) {
                // Covers and channels in turn: a wave with round tops.
                var g = k / ARC, s = Math.sin(g * Math.PI), h = 0.085 * Math.pow(s, 0.75), lean = Math.cos(g * Math.PI);
                [[t0, 0.034], [t1, 0]].forEach(function (e) {
                    m.positions.push(a.plus(along.times((c + g) * pitch + off)).plus(up.times(e[0])).plus(n.times(h * (1 + e[1] * 4) + e[1])));
                    m.normals.push(n.times(0.35 + s).minus(along.times(lean)).normalized());
                    m.uv0s.push(U(g, tone)); m.uv1s.push(U(TILE, r === 0 ? 1 : 0));
                });
                if (k < ARC) m.indexes.push(first + k * 2, first + k * 2 + 2, first + k * 2 + 1, first + k * 2 + 1, first + k * 2 + 2, first + k * 2 + 3);
            }
            // The lowest ones are stopped with mortar, or the sky shows under them.
            if (r === 0) {
                var stop = m.positions.length;
                for (k = 0; k <= ARC; ++k) {
                    var q = a.plus(along.times((c + k / ARC) * pitch + off)).plus(up.times(.03)), high_ = .085 * Math.pow(Math.sin(k / ARC * Math.PI), .75);
                    [high_ + .030, -.05].forEach(function (d) { m.positions.push(q.plus(n.times(d))); m.normals.push(up.times(-1)); m.uv0s.push(U(k / ARC, d)); m.uv1s.push(U(WOOD, 0)); });
                    if (k < ARC) m.indexes.push(stop + k * 2, stop + k * 2 + 1, stop + k * 2 + 2, stop + k * 2 + 1, stop + k * 2 + 3, stop + k * 2 + 2);
                }
            }
            // The open end of the lowest ones, and the step between rows.
            var rim = m.positions.length;
            for (k = 0; k <= ARC; ++k) {
                var p = m.positions[first + k * 2];
                [0, 1].forEach(function (z) {
                    m.positions.push(p.minus(n.times(z * 0.035))); m.normals.push(up.times(-1)); m.uv0s.push(U(k / ARC, tone)); m.uv1s.push(U(TILE, 1));
                });
                if (k < ARC) m.indexes.push(rim + k * 2, rim + k * 2 + 1, rim + k * 2 + 2, rim + k * 2 + 1, rim + k * 2 + 3, rim + k * 2 + 2);
            }
        }
    }
}
// A roof with three slopes, for nobody gets to see the back, over x0..x1, z0..z1, its ridge `run` long.
function hip(m, x0, x1, z0, z1, eave, top) {
    var w = x1 - x0, d = z1 - z0, rise = top - eave, in_ = Math.min(w, d) / 2, mid = (z0 + z1) / 2;
    slope(m, V(x0, eave, z1), V(x1, eave, z1), V(0, rise, -d / 2), in_, in_);
    slope(m, V(x1, eave, z1), V(x1, eave, z0), V(-in_, rise, 0), d / 2, d / 2);
    slope(m, V(x0, eave, z0), V(x0, eave, z1), V(in_, rise, 0), d / 2, d / 2);
    // Mortar under the first row, dark in its own shade.
    var g = .06, y1 = eave + .10;
    quad(m, V(x0 + g, eave - .06, z1 - g), V(x1 - g, eave - .06, z1 - g), V(x1 - g - .1, y1, z1 - g - .1), V(x0 + g + .1, y1, z1 - g - .1), WOOD, w, .2);
    // Caps along the hips and the ridge.
    var r0 = V(x0 + in_, top, mid), r1 = V(x1 - in_, top, mid);
    [[V(x0, eave, z1), r0], [V(x0, eave, z0), r0], [V(x1, eave, z1), r1], [V(x1, eave, z0), r1], [r0, r1]].forEach(function (e) { ridge(m, e[0], e[1]); });
    return [r0, r1];
}
function ridge(m, a, b) {
    var d = b.minus(a), l = d.length();
    if (l < 0.1) return;
    d = d.times(1 / l);
    var s = d.crossProduct(V(0, 1, 0)).normalized(), u = s.crossProduct(d), n = Math.ceil(l / 0.34);
    for (var i = 0; i < n; ++i) {
        var first = m.positions.length, tone = (i * 0.37 + l) % 1;
        for (var k = 0; k <= 6; ++k) {
            var g = k / 6 * Math.PI, out = s.times(Math.cos(g)).plus(u.times(Math.sin(g)));
            [[i, .125], [i + 1.06, .100]].forEach(function (e) {
                m.positions.push(a.plus(d.times(Math.min(l, e[0] * l / n))).plus(out.times(e[1])).plus(u.times(0.03)));
                m.normals.push(out); m.uv0s.push(U(0.2 + 0.6 * k / 6, tone)); m.uv1s.push(U(TILE, 0));
            });
            if (k < 6) m.indexes.push(first + k * 2, first + k * 2 + 1, first + k * 2 + 2, first + k * 2 + 1, first + k * 2 + 3, first + k * 2 + 2);
        }
    }
}
function lathe(m, at, profile, sides, kind) {
    var first = m.positions.length;
    profile.forEach(function (q, i) {
        var p = profile[Math.max(0, i - 1)], n = profile[Math.min(profile.length - 1, i + 1)], dr = n[0] - p[0], dh = n[1] - p[1], l = Math.hypot(dr, dh) || 1;
        for (var k = 0; k <= sides; ++k) {
            var g = k / sides * Math.PI * 2, c = Math.cos(g), s = Math.sin(g);
            m.positions.push(at.plus(V(c * q[0], q[1], s * q[0]))); m.normals.push(V(c * dh / l, -dr / l, s * dh / l));
            m.uv0s.push(U(g * q[0], q[1])); m.uv1s.push(U(kind, 0));
        }
    });
    for (var i = 0; i < profile.length - 1; ++i) for (var k = 0; k < sides; ++k) {
        var a = first + i * (sides + 1) + k, b = a + sides + 1;
        m.indexes.push(a, b, a + 1, a + 1, b, b + 1);
    }
}
function window(m, x, y, z, w, h) {
    quad(m, V(x - w / 2, y, z), V(x + w / 2, y, z), V(x + w / 2, y + h, z), V(x - w / 2, y + h, z), WINDOW, w, h);
    box(m, x - w / 2 - .10, y - .14, z - .02, x + w / 2 + .10, y, z + .16, STONE);
    // The little roof over it.
    quad(m, V(x - w / 2 - .22, y + h + .06, z + .30), V(x + w / 2 + .22, y + h + .06, z + .30), V(x + w / 2, y + h + .42, z), V(x - w / 2, y + h + .42, z), STONE, w, .4);
    box(m, x - w / 2 - .22, y + h, z, x + w / 2 + .22, y + h + .06, z + .30, WOOD);
}
var FACE = -8.4;
var POTS = [[-6.2, -7.5, .52], [-4.45, -7.6, .36], [2.35, -7.6, .34], [4.1, -7.35, .50], [-2.55, -7.2, .28], [13.1, 2.2, .42], [13.1, 9.8, .42], [-14.8, -6.9, .44]];
// Leafy balls: x, y, z, radius.
var BUSHES = [[-6.2, 1.12, -7.5, .74], [4.1, 1.10, -7.35, .72], [2.35, .72, -7.6, .42], [6.85, 1.02, -6.95, .80], [8.0, 1.2, -7.0, 1.05], [6.0, .72, -6.9, .50], [9.5, 1.4, -7.1, 1.2], [-8.6, 1.0, -7.3, .95], [13.1, .92, 2.2, .56], [13.1, .92, 9.8, .56], [-14.8, .98, -6.9, .60],
    [12.9, .42, -1.9, .62], [13.1, .36, -3.3, .52], [13.0, .40, 12.6, .60], [13.1, .34, 13.9, .50]];
// Cypresses outside the wall: x, half the height, z, radius.
var SPIRES = [[16.5, 2.5, 1.0, .62], [16.7, 2.9, -2.4, .70], [16.4, 2.3, -5.6, .60], [16.6, 2.8, 11.2, .68], [16.4, 2.4, 14.4, .62], [16.9, 3.0, 17.8, .72], [21.5, 2.6, 2.6, .64], [21.5, 2.7, 9.4, .66],
    [-17.9, 2.7, -5.2, .68], [-17.7, 2.3, 1.8, .60], [-18.0, 2.9, 11.6, .72], [-10.5, 2.6, 21.0, .66], [-1.0, 2.9, 21.2, .70], [8.0, 2.5, 20.9, .64]];
// The wall around the court: from, to, and which way is in.
var COURT = { west: -16, east: 14.5, south: 19 };
function yard(m, x0, z0, x1, z1, ix, iz, first, last) {
    var a = V(x0, 0, z0), b = V(x1, 0, z1), in_ = V(ix, 0, iz), l = b.minus(a).length(), d = b.minus(a).times(1 / l);
    var slab = function (w, y0, y1, kind) { box(m, Math.min(x0, x1) - w * Math.abs(ix), y0, Math.min(z0, z1) - w * Math.abs(iz), Math.max(x0, x1) + w * Math.abs(ix), y1, Math.max(z0, z1) + w * Math.abs(iz), kind); };
    slab(.17, 0, .24, BRICK); slab(.13, .24, .94, WALL);
    // Tiles over it, both ways.
    [1, -1].forEach(function (s) {
        var off = in_.times(.25 * s).plus(V(0, .90, 0)), up = in_.times(-.25 * s).plus(V(0, .15, 0)), turn = (d.x * iz - d.z * ix) * s > 0;
        slope(m, (turn ? a : b).plus(off), (turn ? b : a).plus(off), up, 0, 0);
    });
    ridge(m, a.plus(V(0, 1.06, 0)), b.plus(V(0, 1.06, 0)));
    // Piers, a lantern on every other one.
    var n = Math.max(1, Math.round(l / 4.3));
    for (var k = first ? 0 : 1; k <= (last ? n : n - 1); ++k) {
        var p = a.plus(d.times(l * k / n)), x = p.x, z = p.z;
        box(m, x - .27, 0, z - .27, x + .27, .42, z + .27, BRICK); box(m, x - .23, .42, z - .23, x + .23, 1.28, z + .23, WALL); box(m, x - .31, 1.28, z - .31, x + .31, 1.36, z + .31, STONE);
        if (k % 2) {
            box(m, x - .11, 1.36, z - .11, x + .11, 1.40, z + .11, IRON); box(m, x - .085, 1.40, z - .085, x + .085, 1.68, z + .085, LANTERN);
            box(m, x - .13, 1.68, z - .13, x + .13, 1.72, z + .13, IRON); box(m, x - .06, 1.72, z - .06, x + .06, 1.80, z + .06, IRON);
        } else lathe(m, V(x, 1.36, z), [[.10, 0], [.07, .05], [.15, .14], [.19, .25], [.15, .37], [.07, .43], [.001, .45]], 14, STONE);
    }
}
function court(m) {
    var W = COURT.west, E = COURT.east, S = COURT.south;
    // Each corner has one pier.
    yard(m, W, -8.4, W, S, 1, 0, true, true); yard(m, W, S, E, S, 0, -1, false, true); yard(m, E, S, E, 9.1, -1, 0, false, false); yard(m, E, 2.9, E, -8.2, -1, 0, false, true);
    yard(m, W, -8.4, -11.6, -8.4, 0, 1); yard(m, 12.1, -8.2, E, -8.2, 0, 1);
    // The way in: two pillars, a beam, a roof, and iron leaves left open.
    [3.35, 8.65].forEach(function (z) {
        box(m, E - .46, 0, z - .46, E + .46, .80, z + .46, BRICK); box(m, E - .38, .80, z - .38, E + .38, 3.02, z + .38, WALL); box(m, E - .46, 3.02, z - .46, E + .46, 3.14, z + .46, STONE);
        var s = z < 6 ? 1 : -1;
        box(m, E - .13, 2.90, Math.min(z, z + s * 1.0), E + .13, 3.14, Math.max(z, z + s * 1.0), WOOD);
        box(m, E - .60, 1.80, z - .085, E - .43, 2.10, z + .085, LANTERN); box(m, E - .63, 2.10, z - .11, E - .40, 2.14, z + .11, IRON); box(m, E - .62, 1.76, z - .10, E - .41, 1.80, z + .10, IRON);
        var hinge = z + s * .42;
        for (var k = 0; k <= 12; ++k) box(m, E + .45 + k * .155, .10, hinge - .012, E + .474 + k * .155, 2.0 + .30 * Math.sin(k / 12 * 1.57), hinge + .012, IRON);
        [.16, 1.0, 1.9].forEach(function (y) { box(m, E + .45, y, hinge - .02, E + 2.33, y + .05, hinge + .02, IRON); });
    });
    box(m, E - .24, 3.14, 2.75, E + .24, 3.44, 9.25, WOOD); box(m, E - .30, 3.44, 2.85, E + .30, 3.74, 9.15, WALL);
    slope(m, V(E - .80, 3.62, 2.45), V(E - .80, 3.62, 9.55), V(.80, .52, 0), 0, 0);
    slope(m, V(E + .80, 3.62, 9.55), V(E + .80, 3.62, 2.45), V(-.80, .52, 0), 0, 0);
    ridge(m, V(E, 4.18, 2.40), V(E, 4.18, 9.60));
    [2.55, 9.45].forEach(function (z) { quad(m, V(E - .74, 3.62, z), V(E + .74, 3.62, z), V(E + .01, 4.10, z), V(E - .01, 4.10, z), WALL, 1.5, .5); });
    // The fountain.
    var f = V(10.2, 0, .7);
    lathe(m, f, [[1.42, 0], [1.42, .10], [1.26, .12], [1.22, .42], [1.34, .48], [1.34, .56], [1.12, .56], [1.10, .18], [.001, .18]], 40, STONE);
    lathe(m, f, [[.30, .18], [.28, .34], [.15, .48], [.12, .86], [.20, 1.00], [.56, 1.14], [.62, 1.22], [.57, 1.22], [.40, 1.15], [.09, 1.12], [.07, 1.42], [.14, 1.48], [.10, 1.56], [.001, 1.57]], 28, STONE);
    lathe(m, f, [[1.11, .49], [.001, .491]], 40, WATER); lathe(m, f, [[.575, 1.20], [.08, 1.201]], 28, WATER);
}

function spray() {
    var m = sheet(), f = V(10.2, 0, .7);
    lathe(m, f, [[.60, 1.235], [.67, 1.21], [.72, 1.08], [.755, .85], [.775, .49]], 40, SPRAY);
    lathe(m, f, [[.02, 1.56], [.035, 1.78], [.08, 1.86], [.15, 1.80], [.20, 1.58], [.225, 1.21]], 20, SPRAY);
    return m;
}

function build() {
    var m = sheet(), z = FACE;
    // The long house and its taller wing.
    box(m, -11.5, 0, z - 6, 3.4, 3.05, z, WALL);
    box(m, 3.4, 0, z - 6, 12.0, 3.15, z + .25, WALL);
    // Their gables.
    quad(m, V(-11.5, 3.05, z - 5.6), V(-11.5, 3.05, z), V(-11.5, 4.16, z - 2.78), V(-11.5, 4.16, z - 2.79), WALL, 5, 1);
    quad(m, V(12.0, 3.15, z + .25), V(12.0, 3.15, z - 6), V(12.0, 5.06, z - 3.41), V(12.0, 5.06, z - 3.4), WALL, 6, 2);
    // The plinth stops at the gate's posts.
    box(m, -11.53, 0, z - 6, -2.35, .28, z + .03, STONE);
    box(m, .95, 0, z - .1, 3.4, .28, z + .03, STONE);
    box(m, 3.4, 0, z - 6, 12.03, .28, z + .28, STONE);
    // Not where the porch covers it.
    slope(m, V(-11.7, 3.0, z + .42), V(-3.1, 3.0, z + .42), V(0, 1.25, -3.2), 0, 0);
    slope(m, V(1.7, 3.0, z + .42), V(3.6, 3.0, z + .42), V(0, 1.25, -3.2), 0, 0);
    slope(m, V(3.2, 3.12, z + .70), V(12.2, 3.12, z + .70), V(0, 2.05, -4.1), 1.6, 0);
    box(m, -11.65, 2.93, z - .1, 3.4, 3.03, z + .30, WOOD);
    box(m, 3.4, 3.02, z + .1, 12.15, 3.12, z + .58, WOOD);
    ridge(m, V(-11.7, 4.28, z - 2.78), V(3, 4.28, z - 2.78));
    ridge(m, V(4.8, 5.2, z - 3.4), V(12.2, 5.2, z - 3.4));
    ridge(m, V(3.2, 3.14, z + .7), V(4.8, 5.2, z - 3.4));
    // The tower behind the porch.
    box(m, -2.85, 3, z - 4.6, 1.65, 4.75, z - .9, WALL);
    box(m, -2.95, 4.62, z - 4.7, 1.75, 4.74, z - .8, BRICK);
    hip(m, -3.25, 2.05, z - 5.0, z - .5, 4.72, 6.05);
    // Chimneys.
    [[-4.2, z - 2.6], [2.35, z - 2.7]].forEach(function (c) {
        box(m, c[0] - .24, 3.6, c[1] - .24, c[0] + .24, 4.55, c[1] + .24, WALL);
        box(m, c[0] - .30, 4.55, c[1] - .30, c[0] + .30, 4.62, c[1] + .30, BRICK);
        hip(m, c[0] - .42, c[0] + .42, c[1] - .42, c[1] + .42, 4.68, 4.98);
    });
    // The porch: four pillars, beams, a roof.
    var px0 = -2.95, px1 = 1.55, front = -5.9;
    [[px0, front], [px1, front]].forEach(function (p) {
        box(m, p[0] - .30, 0, p[1] - .30, p[0] + .30, .78, p[1] + .30, BRICK);
        box(m, p[0] - .24, .78, p[1] - .24, p[0] + .24, 2.45, p[1] + .24, WALL);
        box(m, p[0] - .27, 2.45, p[1] - .27, p[0] + .27, 2.92, p[1] + .27, BRICK);
        // A corbel under the beam.
        var s = p[0] < 0 ? 1 : -1;
        box(m, Math.min(p[0], p[0] + s * .85), 2.74, p[1] - .13, Math.max(p[0], p[0] + s * .85), 2.92, p[1] + .13, WOOD);
        box(m, Math.min(p[0], p[0] + s * .52), 2.56, p[1] - .13, Math.max(p[0], p[0] + s * .52), 2.74, p[1] + .13, WOOD);
    });
    box(m, px0 - .42, 2.92, front - .20, px1 + .42, 3.24, front + .20, WOOD);
    box(m, px0 - .2, 2.92, z, px0 + .2, 3.24, front, WOOD);
    box(m, px1 - .2, 2.92, z, px1 + .2, 3.24, front, WOOD);
    quad(m, V(px0, 3.22, z), V(px1, 3.22, z), V(px1, 3.22, front), V(px0, 3.22, front), WOOD, 6, 3);
    hip(m, px0 - .95, px1 + .95, z - .3, front + .85, 3.26, 4.72);
    lathe(m, V((px0 + px1) / 2, 4.72, (z - .3 + front + .85) / 2), [[.12, 0], [.07, .10], [.13, .20], [.15, .30], [.09, .42], [.001, .50]], 16, STONE);
    // The undersides of the eaves.
    quad(m, V(px0 - .95, 3.245, z - .2), V(px1 + .95, 3.245, z - .2), V(px1 + .95, 3.245, front + .84), V(px0 - .95, 3.245, front + .84), WOOD, 6, 3);
    quad(m, V(-11.7, 2.99, z), V(3.4, 2.99, z), V(3.4, 2.99, z + .41), V(-11.7, 2.99, z + .41), WOOD, 15, .4);
    quad(m, V(3.3, 3.11, z), V(12.2, 3.11, z), V(12.2, 3.11, z + .69), V(3.3, 3.11, z + .69), WOOD, 9, .7);
    // The gate, with the court behind it.
    box(m, -2.35, 0, z - .02, -2.10, 2.62, z + .10, WOOD);
    box(m, 0.70, 0, z - .02, 0.95, 2.62, z + .10, WOOD);
    box(m, -2.35, 2.62, z - .02, .95, 2.80, z + .10, WOOD);
    quad(m, V(-2.10, 0, z + .03), V(.70, 0, z + .03), V(.70, 2.62, z + .03), V(-2.10, 2.62, z + .03), GATE, 2.80, 2.62);
    // Windows.
    window(m, -4.55, .95, z + .02, .95, 1.25);
    window(m, -8.4, .95, z + .02, .95, 1.25);
    window(m, 3.0, .95, z + .02, .80, 1.20);
    window(m, 5.6, .95, z + .27, 1.05, 1.25);
    window(m, 9.6, .95, z + .27, 1.05, 1.25);
    // Lanterns by the gate.
    [-2.75, 1.35].forEach(function (x) {
        box(m, x - .015, 2.32, z, x + .015, 2.36, z + .22, IRON);
        box(m, x - .085, 1.86, z + .13, x + .085, 2.16, z + .30, LANTERN);
        box(m, x - .11, 2.16, z + .10, x + .11, 2.20, z + .33, IRON);
        box(m, x - .06, 2.20, z + .15, x + .06, 2.28, z + .28, IRON);
        box(m, x - .10, 1.82, z + .11, x + .10, 1.86, z + .32, IRON);
    });
    POTS.forEach(function (p) {
        var r = p[2];
        lathe(m, V(p[0], 0, p[1]), [[.001, 0], [r * .62, 0], [r * .78, r * .5], [r * .92, r * 1.1], [r * 1.02, r * 1.12], [r * 1.02, r * 1.28], [r * .90, r * 1.28], [r * .86, r * 1.1], [.001, r * 1.1]], 26, POT);
    });
    court(m);
    // What is dark inside the bushes.
    SPIRES.forEach(function (b) {
        var ring = [];
        for (var k = 0; k <= 10; ++k) { var t = k / 10; ring.push([Math.max(.001, spire(t) * b[3] * .80), t * b[1] * 1.94]); }
        lathe(m, V(b[0], .05, b[2]), ring, 10, HEDGE);
    });
    BUSHES.forEach(function (b) {
        var ring = [];
        for (var k = 0; k <= 8; ++k) { var a = k / 8 * Math.PI; ring.push([Math.max(.001, Math.sin(a) * b[3] * .80), -Math.cos(a) * b[3] * .74]); }
        lathe(m, V(b[0], b[1], b[2]), ring, 14, HEDGE);
    });
    // The planter on the right and the low wall around the lawn.
    lathe(m, V(8.1, 0, -7.6), [[2.75, 0], [2.75, .40], [2.80, .44], [2.62, .44], [.001, .42]], 48, WALL);
var ring = [[.22, 0], [.22, .34], [.26, .35], [.26, .43], [-.26, .43], [-.26, .10]], steps = 79, at = function (q, k) { var a = -1.34 + 1.46 * k / steps; return V(LAWN.x + Math.cos(a) * (LAWN.r + q[0]), q[1], LAWN.y + Math.sin(a) * (LAWN.r + q[0])); };
    for (var i = 0; i < ring.length - 1; ++i) for (var k = 0; k < steps; ++k) {
        var a = at(ring[i], k + 1), b = at(ring[i], k), across = Math.abs(ring[i][0] - ring[i + 1][0]) > .3, w = b.minus(a).length(), first = m.uv0s.length;
        quad(m, a, b, at(ring[i + 1], k), at(ring[i + 1], k + 1), BRICK, w, across ? .52 : ring[i + 1][1] - ring[i][1]);
        // On top the bricks lie across.
        for (var c = 0; c < 4; ++c) { var u = m.uv0s[first + c]; m.uv0s[first + c] = across ? U(u.y * .46, (steps - k) * w / 3.2 - u.x / 3.2) : U(u.x + (steps - k) * w, u.y + ring[i][1]); }
    }
    // Earth under the grass.
    for (k = 0; k < steps; ++k) quad(m, at([-.26, 0], k).plus(V(0, .10, 0)), at([-23, 0], k).plus(V(0, .10, 0)), at([-23, 0], k + 1).plus(V(0, .10, 0)), at([-.26, 0], k + 1).plus(V(0, .10, 0)), TURF, 1, 1);
    return m;
}
// A wide bend of wall along the drive, of which a stretch is in the picture.
var LAWN = { x: -21.5, y: 16.1, r: 24 };

// Leaves for the bushes and blades for the lawn.
// How wide a cypress is at t of its height.
function spire(t) { return Math.pow(Math.sin(Math.PI * Math.pow(t, .62)), .75) * (1 - .25 * t); }
function leaves(density) {
    var m = sheet(), seed = 23, rnd = function () { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };
    BUSHES.forEach(function (b, i) {
        var n = Math.round(520 * b[3] * density);
        for (var k = 0; k < n; ++k) {
            var y = 1 - 2 * (k + .5) / n, r = Math.sqrt(1 - y * y), a = k * 2.39996, o = V(Math.cos(a) * r, y, Math.sin(a) * r);
            var d = b[3] * (.80 + .24 * rnd()), p = V(b[0] + o.x * d, b[1] + o.y * d * .92, b[2] + o.z * d), first = m.positions.length, id = rnd() * .98 + i % 2;
            [[-1, -1], [1, -1], [1, 1], [-1, 1]].forEach(function (c) { m.positions.push(p); m.normals.push(o); m.uv0s.push(U(c[0], c[1])); m.uv1s.push(U(id, .85 + .3 * b[3])); });
            m.indexes.push(first, first + 1, first + 2, first, first + 2, first + 3);
        }
    });
    SPIRES.forEach(function (b, i) {
        var n = Math.round(640 * b[3] * density);
        for (var k = 0; k < n; ++k) {
            var t = (k + .5) / n, a = k * 2.39996, r = spire(t) * b[3] * (.82 + .26 * rnd()), o = V(Math.cos(a), .25 + .5 * t, Math.sin(a)), p = V(b[0] + o.x * r, .05 + t * b[1] * 2, b[2] + o.z * r), first = m.positions.length, id = rnd() * .5;
            [[-1, -1], [1, -1], [1, 1], [-1, 1]].forEach(function (c) { m.positions.push(p); m.normals.push(o.normalized()); m.uv0s.push(U(c[0], c[1])); m.uv1s.push(U(id, 2.0)); });
            m.indexes.push(first, first + 1, first + 2, first, first + 2, first + 3);
        }
    });
    return m;
}
function lawn(density) {
    var m = sheet(), seed = 31, rnd = function () { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };
    for (var k = 0; k < 9500 * density; ++k) {
        var a = -1.30 + rnd() * 1.40, r = LAWN.r - .28 - 6.5 * Math.pow(rnd(), 1.7), p = V(LAWN.x + Math.cos(a) * r, .10, LAWN.y + Math.sin(a) * r);
        var t = rnd() * 6.2832, h = .07 + .09 * rnd(), w = V(Math.cos(t), 0, Math.sin(t)).times(.007), first = m.positions.length, lean = V(rnd() - .5, 0, rnd() - .5).times(.09), id = rnd();
        [[p.minus(w), 0], [p.plus(w), 0], [p.plus(lean).plus(V(0, h, 0)), 1]].forEach(function (q) { m.positions.push(q[0]); m.normals.push(V(lean.x * 5, 1, lean.z * 5).normalized()); m.uv0s.push(U(id, q[1])); m.uv1s.push(U(0, 0)); });
        m.indexes.push(first, first + 1, first + 2);
    }
    return m;
}
