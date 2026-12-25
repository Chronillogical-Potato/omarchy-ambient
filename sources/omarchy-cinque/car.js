.pragma library
// The roadster, in meters: x to the nose, y up, z to its right. The body is one
// B-spline surface over the cage below, so light runs over it without a kink;
// the shader cuts the arches and the cockpit out of it and paints the rest.
var V = Qt.vector3d, U = Qt.vector2d;

// Kinds of matter, as car.frag knows them.
var PAINT = 0, CARBON = 1, TYRE = 2, RIM = 3, CABIN = 4, METAL = 5, LAMP = 6, TAIL = 7, RED = 8, PIPE = 9, BRAKE = 10, CHROME = 11, SEAT = 12, AMBER = 13, BADGE = 14, LENS = 15, MIRROR = 16, PANEL = 17, CLEAR = 18, SHELL = 19, DRUM = 20;

// Stations from under the nose to under the tail, taken off a photograph of the
// car: x on the middle line, then z and y of eleven points from the middle over
// the wing down to the sill. The three alike at 2.350 make the crease of the nose.
var CAGE = [
    [2.05, 0, .10, .26, .10, .47, .10, .56, .10, .68, .10, .80, .10, .90, .10, .945, .10, .955, .10, .955, .10, .93, .10],
    [2.225, 0, .115, .26, .115, .47, .115, .56, .115, .68, .115, .80, .115, .895, .115, .945, .115, .96, .115, .96, .11, .93, .10],
    [2.262, 0, .22, .26, .22, .47, .22, .56, .22, .68, .222, .80, .225, .895, .22, .945, .20, .965, .165, .965, .135, .935, .10],
    [2.350, 0, .300, .26, .306, .47, .312, .56, .315, .68, .322, .80, .328, .895, .318, .950, .280, .970, .215, .970, .16, .94, .10],
    [2.350, 0, .300, .26, .306, .47, .312, .56, .315, .68, .322, .80, .328, .895, .318, .950, .280, .970, .215, .970, .16, .94, .10],
    [2.350, 0, .300, .26, .306, .47, .312, .56, .315, .68, .322, .80, .328, .895, .318, .950, .280, .970, .215, .970, .16, .94, .10],
    [2.24, 0, .402, .26, .390, .47, .388, .56, .405, .68, .452, .80, .468, .895, .448, .965, .375, .988, .270, .988, .18, .95, .10],
    [2.08, 0, .518, .26, .505, .47, .492, .56, .520, .68, .590, .80, .612, .895, .590, .975, .490, 1.0, .340, 1.0, .20, .96, .10],
    [1.90, 0, .640, .26, .622, .47, .592, .56, .622, .68, .706, .80, .738, .895, .712, .982, .590, 1.01, .400, 1.01, .21, .965, .10],
    [1.68, 0, .745, .26, .725, .47, .680, .56, .696, .68, .782, .80, .816, .895, .790, .985, .665, 1.015, .450, 1.015, .22, .97, .10],
    [1.40, 0, .800, .26, .780, .47, .735, .56, .738, .68, .806, .80, .840, .895, .812, .985, .695, 1.015, .480, 1.01, .22, .97, .10],
    [1.12, 0, .800, .26, .790, .47, .765, .57, .760, .69, .797, .80, .820, .892, .790, .965, .670, .990, .460, .985, .22, .96, .10],
    [.82, 0, .800, .26, .800, .47, .800, .58, .785, .70, .776, .80, .778, .885, .750, .930, .620, .935, .430, .90, .24, .955, .11],
    [.42, 0, .800, .26, .810, .49, .855, .59, .820, .70, .785, .80, .772, .880, .752, .918, .620, .925, .430, .87, .25, .965, .11],
    [0, 0, .800, .26, .820, .49, .895, .59, .855, .70, .800, .80, .785, .884, .772, .930, .645, .938, .445, .86, .26, .970, .11],
    [-.36, 0, .860, .26, .860, .48, .905, .59, .862, .69, .822, .80, .862, .892, .862, .962, .710, .975, .490, .89, .28, .975, .11],
    [-.70, 0, .880, .26, .870, .47, .850, .58, .825, .69, .862, .80, .945, .900, .935, .992, .780, 1.010, .540, .96, .31, .985, .12],
    [-1.05, 0, .850, .26, .845, .47, .830, .57, .825, .69, .888, .80, .968, .905, .955, 1.010, .805, 1.028, .570, 1.01, .33, .990, .13],
    [-1.38, 0, .820, .26, .815, .47, .805, .57, .815, .69, .890, .80, .955, .905, .942, 1.015, .800, 1.032, .575, 1.02, .35, .995, .15],
    [-1.68, 0, .795, .26, .792, .47, .785, .57, .800, .69, .870, .80, .915, .900, .900, 1.008, .760, 1.025, .560, 1.012, .36, .985, .20],
    [-1.86, 0, .770, .26, .770, .47, .768, .57, .780, .69, .828, .80, .855, .895, .840, .988, .700, 1.0, .530, .985, .37, .960, .25],
    [-1.99, 0, .745, .26, .745, .47, .745, .57, .750, .69, .775, .80, .790, .885, .775, .960, .650, .968, .500, .950, .38, .930, .29],
    [-2.01, 0, .520, .26, .520, .47, .520, .57, .520, .69, .530, .80, .540, .870, .530, .930, .490, .940, .430, .925, .37, .910, .32],
    [-1.985, 0, .410, .26, .410, .47, .410, .57, .410, .69, .412, .80, .415, .860, .415, .900, .415, .910, .405, .900, .39, .890, .37],
    [-1.940, 0, .310, .26, .310, .47, .310, .57, .310, .69, .312, .80, .315, .850, .318, .880, .325, .890, .330, .885, .33, .880, .33],
    [-1.880, 0, .270, .26, .270, .47, .270, .57, .270, .69, .275, .80, .280, .840, .285, .870, .295, .880, .300, .875, .30, .870, .30]
];
var HALF = 10;

function smooth(a, b, x) { var t = Math.max(0, Math.min(1, (x - a) / (b - a))); return t * t * (3 - 2 * t); }
function sheet() { return { positions: [], normals: [], uv0s: [], uv1s: [], indexes: [] }; }
function put(m, p, n, kind, a, b) {
    m.positions.push(p); m.normals.push(n); m.uv0s.push(U(a || 0, b || 0)); m.uv1s.push(U(kind, 0));
}
// Joins a grid of (rows + 1) x (cols + 1) points put one row after the other.
function weave(m, first, rows, cols) {
    for (var i = 0; i < rows; ++i) for (var j = 0; j < cols; ++j) {
        var a = first + i * (cols + 1) + j, b = a + cols + 1;
        m.indexes.push(a, b, a + 1, a + 1, b, b + 1);
    }
}
// A surface p(u, v) with normals off its own slope.
function patch(m, rows, cols, kind, at, flip) {
    var first = m.positions.length, e = 1e-3;
    for (var i = 0; i <= rows; ++i) for (var j = 0; j <= cols; ++j) {
        var u = i / rows, v = j / cols, p = at(u, v);
        var du = at(Math.min(1, u + e), v).minus(at(Math.max(0, u - e), v)), dv = at(u, Math.min(1, v + e)).minus(at(u, Math.max(0, v - e)));
        // At a pole, or where the surface folds, the slope is told by the next one in.
        var n = dv.times(1e3).crossProduct(du.times(1e3));
        if (n.length() < 1e-4) {
            var u2 = Math.min(.98, Math.max(.02, u)), v2 = Math.min(.98, Math.max(.02, v));
            n = at(u2, Math.min(1, v2 + .02)).minus(at(u2, v2 - .02)).crossProduct(at(Math.min(1, u2 + .02), v2).minus(at(u2 - .02, v2))).times(1e3);
        }
        n = n.length() > 0 ? n.normalized() : V(0, 1, 0);
        put(m, p, flip ? n.times(-1) : n, kind, u, v);
    }
    weave(m, first, rows, cols);
}
function basis(t) {
    var t2 = t * t, t3 = t2 * t;
    return [(1 - 3 * t + 3 * t2 - t3) / 6, (4 - 6 * t2 + 3 * t3) / 6, (1 + 3 * t + 3 * t2 - 3 * t3) / 6, t3 / 6];
}
// The cage with both sides, the sills held in place by repeating them.
function cage() {
    return CAGE.map(function (s) {
        var half = [], row = [];
        for (var k = 1; k < s.length; k += 2) half.push([s[k], s[k + 1]]);
        for (var a = HALF; a > 0; --a) row.push([-half[a][0], half[a][1]]);
        row = row.concat(half);
        row.unshift(row[0], row[0]); row.push(row[row.length - 1], row[row.length - 1]);
        // Seen from above the nose is an arrow and the tail is nearly square.
        var fore = Math.max(0, Math.min(1, (s[0] - 1.2) / .95)), aft = Math.max(0, (-1.5 - s[0]) / .50);
        return row.map(function (q) {
            var z = Math.abs(q[0]);
            return [s[0] - .30 * z * z * fore * fore + .12 * z * z * aft, q[1], q[0]];
        });
    });
}
function body() {
    var m = sheet(), net = cage(), rows = 126, cols = 112, first = 0;
    var spanI = net.length - 3, spanJ = net[0].length - 3, P = [];
    for (var i = 0; i <= rows; ++i) {
        var fi = Math.min(spanI - 1e-6, i / rows * spanI), i0 = Math.floor(fi), bi = basis(fi - i0), line = [];
        for (var j = 0; j <= cols; ++j) {
            var fj = Math.min(spanJ - 1e-6, j / cols * spanJ), j0 = Math.floor(fj), bj = basis(fj - j0), x = 0, y = 0, z = 0;
            for (var a = 0; a < 4; ++a) for (var b = 0; b < 4; ++b) {
                var w = bi[a] * bj[b], q = net[i0 + a][j0 + b];
                x += q[0] * w; y += q[1] * w; z += q[2] * w;
            }
            line.push(V(x, y, z));
        }
        P.push(line);
    }
    for (i = 0; i <= rows; ++i) for (j = 0; j <= cols; ++j) {
        var du = P[Math.min(rows, i + 1)][j].minus(P[Math.max(0, i - 1)][j]), dv = P[i][Math.min(cols, j + 1)].minus(P[i][Math.max(0, j - 1)]);
        put(m, P[i][j], du.crossProduct(dv).times(-1).normalized(), PAINT, i / rows, j / cols);
    }
    weave(m, first, rows, cols);
    return m;
}
// How high the car is over a place, for what lands on it: 0 beside it.
var LX = 48, LZ = 22;
function roofline(m) {
    var top = [];
    for (var k = 0; k < LX * LZ; ++k) top.push(0);
    m.positions.forEach(function (p) {
        var i = Math.floor((p.x + 2.4) / 4.8 * LX), j = Math.floor((p.z + 1.1) / 2.2 * LZ);
        if (i < 0 || j < 0 || i >= LX || j >= LZ) return;
        k = i * LZ + j;
        top[k] = Math.max(top[k], p.y);
    });
    return top;
}
function height(top, x, z) {
    var i = Math.floor((x + 2.4) / 4.8 * LX), j = Math.floor((z + 1.1) / 2.2 * LZ);
    if (i < 0 || j < 0 || i >= LX || j >= LZ) return 0;
    // Into the cockpit: on the seats, out of sight.
    if (x > -0.36 && x < 1.3 && Math.abs(z) < 0.54) return 0.55;
    return top[i * LZ + j];
}

// Turned around an axis: profile is [radius, along] pairs.
function lathe(m, at, axis, profile, sides, kind) {
    var a = axis.normalized(), s = a.crossProduct(Math.abs(a.y) < 0.9 ? V(0, 1, 0) : V(1, 0, 0)).normalized(), t = a.crossProduct(s), first = m.positions.length;
    profile.forEach(function (q, i) {
        var before = profile[Math.max(0, i - 1)], after = profile[Math.min(profile.length - 1, i + 1)];
        var dr = after[0] - before[0], dh = after[1] - before[1], l = Math.hypot(dr, dh) || 1;
        for (var k = 0; k <= sides; ++k) {
            var g = k / sides * Math.PI * 2, out = s.times(Math.cos(g)).plus(t.times(Math.sin(g)));
            put(m, at.plus(a.times(q[1])).plus(out.times(q[0])), out.times(dh / l).minus(a.times(dr / l)), kind, q[0], g);
        }
    });
    weave(m, first, profile.length - 1, sides);
}
function tube(m, path, r, sides, kind) {
    var first = m.positions.length;
    path.forEach(function (p, i) {
        var d = path[Math.min(path.length - 1, i + 1)].minus(path[Math.max(0, i - 1)]).normalized();
        var s = d.crossProduct(Math.abs(d.y) < 0.9 ? V(0, 1, 0) : V(1, 0, 0)).normalized(), t = d.crossProduct(s);
        for (var k = 0; k <= sides; ++k) {
            var g = k / sides * Math.PI * 2, out = s.times(Math.cos(g)).plus(t.times(Math.sin(g)));
            put(m, p.plus(out.times(r)), out, kind, k / sides, i);
        }
    });
    weave(m, first, path.length - 1, sides);
}
// A box whose corners follow at(x, y, z) with each of them -1..1.
function block(m, kind, at) {
    [[0, 1, 2], [1, 2, 0], [2, 0, 1]].forEach(function (ax) {
        [-1, 1].forEach(function (side) {
            var first = m.positions.length, c = [];
            [[-1, -1], [1, -1], [-1, 1], [1, 1]].forEach(function (q) {
                var w = [0, 0, 0];
                w[ax[0]] = side; w[ax[1]] = q[0]; w[ax[2]] = q[1];
                c.push(at(w[0], w[1], w[2]));
            });
            var n = c[1].minus(c[0]).times(100).crossProduct(c[2].minus(c[0]).times(100)).normalized().times(side);
            c.forEach(function (p, k) { put(m, p, n, kind, k & 1, k >> 1); });
            m.indexes.push(first, first + 1, first + 2, first + 1, first + 3, first + 2);
        });
    });
}
function egg(m, at, r, kind, turn) {
    patch(m, 14, 20, kind, function (u, v) {
        var a = u * Math.PI, b = v * Math.PI * 2, s = Math.sin(a), q = V(Math.cos(a) * r.x, s * Math.cos(b) * r.y, s * Math.sin(b) * r.z);
        return at.plus(turn ? V(q.x * Math.cos(turn) + q.y * Math.sin(turn), q.y * Math.cos(turn) - q.x * Math.sin(turn), q.z) : q);
    }, true);
}

// The body's own height at a place on its upper side.
var NET = null;
function skin(x, z) {
    if (!NET) NET = body();
    var best = [1e9, 1e9, 1e9, 1e9], y = [0, 0, 0, 0];
    NET.positions.forEach(function (p) {
        if (p.y < .3) return;
        var d = (p.x - x) * (p.x - x) + (p.z - z) * (p.z - z);
        for (var k = 0; k < 4; ++k) if (d < best[k]) { best.splice(k, 0, d); y.splice(k, 0, p.y); best.length = y.length = 4; break; }
    });
    var w = 0, sum = 0;
    for (var k = 0; k < 4; ++k) { var g = 1 / (best[k] + 1e-6); w += g; sum += g * y[k]; }
    return sum / w;
}
// The way the skin faces at a place on its upper side.
function facing(x, z) {
    var e = .035, dx = (skin(x + e, z) - skin(x - e, z)) / (2 * e), dz = (skin(x, z + e) - skin(x, z - e)) / (2 * e);
    return V(-dx, 1, -dz).normalized();
}
// The lamps: where each stands on the right wing, and how wide its tube is.
var PODS = [[1.935, .592, .797, .070], [1.980, .567, .625, .070], [2.075, .488, .709, .043]];
// The wing's height around them, out of a few points only.
var CLOSE = null;
function near(x, z) {
    if (!CLOSE) { if (!NET) NET = body(); CLOSE = NET.positions.filter(function (p) { return p.y > .28 && p.x > 1.65 && p.z > .45; }).map(function (p) { return [p.x, p.z, p.y]; }); }
    var w = 0, sum = 0;
    for (var k = 0; k < CLOSE.length; ++k) { var q = CLOSE[k], d = (q[0] - x) * (q[0] - x) + (q[1] - z) * (q[1] - z); if (d < .0036) { var g = 1 / (d * d + 1e-9); w += g; sum += g * q[2]; } }
    return w > 0 ? sum / w : 0;
}
// The tail's own face: it leans, bows a little and turns in at its ends.
function stern(y, z) {
    var a = Math.abs(z);
    var x = -1.950 - .072 * smooth(.76, .52, y) + .035 * a * a + .05 * smooth(.46, .34, y);
    return x + (-1.926 + .022 * smooth(.60, .75, y) - x) * smooth(.745, .858, a);
}
// Everything that is bolted to the body.
function parts() {
    var m = sheet();
    [-1, 1].forEach(function (s) {
        var on = function (x, y, z) { return V(x, y, s * z); };
        // Each lamp sits down a tube of carbon that lies along the car: its upper
        // half comes out of the wing as a hood, its lower half is the bowl ahead of
        // the lamp. The shader opens the wing where the tubes pass (PODS there too).
        PODS.forEach(function (l, k) {
            var c = on(l[0], l[1], l[2]), d = V(.971, -.198, -s * .132).normalized(), side = d.crossProduct(V(0, 1, 0)).normalized(), up = side.crossProduct(d), R = l[3];
            var lay = function (g, t, r) { return c.plus(d.times(t)).plus(side.times(Math.cos(g) * r)).plus(up.times(Math.sin(g) * r)); };
            // How far ahead the tube comes out of the wing at each turn.
            var ends = [], N = 28;
            for (var q = 0; q <= N; ++q) {
                var g = q / N * Math.PI * 2, t = .012;
                while (t < .26) { var e = lay(g, t, R); if (e.y > near(e.x, Math.abs(e.z)) + .001) break; t += .008; }
                ends.push(t);
            }
            var tube_ = function (r, kind, flip) {
                patch(m, 10, N, kind, function (u, v) {
                    var f = v * N, i = Math.min(N - 1, Math.floor(f)), t1 = ends[i] + (ends[i + 1] - ends[i]) * (f - i);
                    return lay(v * Math.PI * 2, -.21 + u * (t1 + .21), r);
                }, flip);
            };
            tube_(R, SHELL, false); tube_(R - .004, SHELL, true);
            var b = R * (k === 2 ? .70 : .57), o = c.minus(d.times(.020)); d = V(.985, .100, -s * .130).normalized();
            lathe(m, o, d, [[b + .007, -.030], [b + .007, .004], [b + .003, .008], [b, .003]], 30, CHROME);
            lathe(m, o, d, [[R - .003, -.026], [b, -.034]], 30, CABIN);
            if (k === 0) { lathe(m, o, d, [[b, .003], [b * .92, -.010], [b * .70, -.024], [b * .50, -.030]], 30, LAMP); lathe(m, o, d, [[b * .50, -.030], [b * .50, -.010], [b * .40, .000], [b * .22, .005], [.001, .007]], 24, LENS); }
            if (k === 1) lathe(m, o, d, [[b, .003], [b * .92, -.012], [b * .72, -.026], [b * .40, -.034], [b * .26, -.034], [b * .24, -.016], [.001, -.012]], 30, LAMP);
            if (k === 2) lathe(m, o, d, [[b, .003], [b * .80, -.012], [b * .45, -.020], [b * .30, -.010], [.001, -.006]], 26, AMBER);
        });
        lathe(m, on(2.10, .191, .716), V(1, 0, s * .20).normalized(), [[.027, -.05], [.028, .028], [.022, .031]], 20, METAL);
        lathe(m, on(2.10, .191, .716), V(1, 0, s * .20).normalized(), [[.022, .026], [.013, .034], [.001, .037]], 20, LENS);
        // Mirrors: a carbon drop out on a thin bright stalk.
        tube(m, [on(1.330, .800, .845), on(1.310, .840, .885), on(1.225, .930, 1.000)], .0085, 10, METAL);
        lathe(m, on(1.205, .952, 1.032), V(-.22, .10, s), [[.001, -.090], [.026, -.074], [.043, -.040], [.050, 0], [.044, .040], [.029, .074], [.012, .096], [.001, .102]], 26, MIRROR);
        // The dive plane on the wing's flank.
        patch(m, 16, 2, CARBON, function (u, v) {
            var x = 1.785 + .365 * u, y = .475 - .125 * (1 - Math.pow(1 - u, 1.9));
            return on(x, y - .012 * v, .965 + .020 * Math.sin(u * 3) - .075 * u * u + (v - .4) * .060 * Math.sin(Math.PI * Math.min(1, .05 + u * .95)));
        });
        // The ear on the rear wing that feeds the engine.
        patch(m, 14, 18, CARBON, function (u, v) {
            var a = v * Math.PI, w = .062 * Math.pow(Math.cos(u * 1.5), .55), h = .125 * Math.pow(Math.cos(u * 1.5), .8);
            return on(-.625 - .27 * u - .05 * Math.sin(a) * (1 - u), .915 + .02 * u + Math.sin(a) * h, .815 - s * Math.cos(a) * w * s);
        });
        patch(m, 2, 18, CABIN, function (u, v) { var a = v * Math.PI; return on(-.640 - .05 * Math.sin(a), .915 + Math.sin(a) * .112 * (1 - u), .815 - Math.cos(a) * .052 * (1 - u)); });
        // The column of the lamps at each side of the tail, set apart by a groove.
        patch(m, 24, 24, PANEL, function (u, v) {
            var a = .634 + v * .224, y = .757 - .046 * Math.pow(Math.max(0, (a - .808) / .050), 2.4) - (.757 - .295 - .125 * smooth(.690, .735, a) - .03 * smooth(.78, .858, a)) * u, edge = v < .02 ? .03 : 0;
            return on(stern(y, a) - .010 + edge, y, a);
        });
        // Three round lamps in it, flush: a clear one, the white one in its ring, red around white.
        [[.703, .706, .031], [.604, .724, .047], [.490, .742, .050]].forEach(function (l, k) {
            var r = l[2], X = function (y, z) { return stern(y, z); }, ny = (X(l[0] + r, l[1]) - X(l[0] - r, l[1])) / (2 * r), nz = (X(l[0], l[1] + r) - X(l[0], l[1] - r)) / (2 * r);
            var out = V(-1, ny, s * nz).normalized(), at = on(Math.min(X(l[0], l[1]), (X(l[0] + r, l[1]) + X(l[0] - r, l[1])) / 2, (X(l[0], l[1] + r) + X(l[0], l[1] - r)) / 2) - .017, l[0], l[1]);
            lathe(m, at, out, [[r + .008, -.010], [r + .007, .003], [r + .001, .004], [r, -.004]], 28, METAL);
            if (k < 2) lathe(m, at, out, [[r, -.004], [r * .78, .001], [r * .74, -.004], [r * .40, .001], [.001, .004]], 28, k ? CLEAR : AMBER);
            else { lathe(m, at, out, [[r, -.004], [r * .80, .003], [r * .56, .003]], 28, TAIL); lathe(m, at, out, [[r * .56, .003], [r * .50, .000], [.001, .006]], 24, CLEAR); }
        });
        // The wing's feet and ends.
        [[-1.860, .985, -1.655, .845], [-1.955, .980, -1.870, .835]].forEach(function (f) {
            block(m, CARBON, function (x, y, z) { var t = (1 - y) / 2; return on(f[0] + (f[2] - f[0]) * t + x * .016, f[1] + (f[3] - f[1]) * t, .170 + z * .006); });
        });
        patch(m, 6, 8, MIRROR, function (u, v) { return on(-1.68 - .25 * v, .985 + .075 * (u - .35) + .02 * v, .875 + .018 * Math.sin(u * Math.PI) + .012 * u); });
        // Skirt under the doors, and the pipes in their round.
        block(m, CARBON, function (x, y, z) { return on(-.02 + x * .94, .100 + y * .016, .945 + z * .055); });
        [-1, 1].forEach(function (t) {
            lathe(m, V(-2.095, .608 + t * .040, s * .040), V(-1, 0, 0), [[.0365, -.05], [.0365, .012], [.0350, .015], [.0335, .012], [.0325, -.05]], 28, PIPE);
        });
        // The diffuser: a thin blade, two fins hanging under it, its inner end folded
        // down towards the middle, and a wing that droops outside.
        var blade = function (z, u) { return 0.292 - .016 * (z - .125) - .030 * u; };
        [0, .005].forEach(function (d) {
            patch(m, 3, 12, CARBON, function (u, v) { var z = .150 + v * .560; return on(-2.075 + .36 * u, blade(z, u) - d, z); }, d > 0);
            patch(m, 3, 6, CARBON, function (u, v) { return on(-2.075 + .012 * v + .36 * u, blade(.150, u) - v * (.150 - .060 * u), .150 - .055 * v + d); }, d > 0);
        });
        [.335, .525].forEach(function (z) {
            [-.003, .003].forEach(function (d) {
                patch(m, 8, 8, CARBON, function (u, v) { var h = .105 * Math.pow(1 - Math.pow(1 - Math.min(1, u * 3), 2.6), .4) * (1 - .55 * u); return on(-2.060 + .30 * u, blade(z, u) - .006 - h * v, z + d); }, d < 0);
            });
        });
        [0, .006].forEach(function (d) {
            patch(m, 12, 12, CARBON, function (u, v) {
                var out = Math.sin(v * 1.35);
                return on(-2.055 + .17 * v * v + u * (.40 - .22 * v), .282 - .115 * (1 - Math.cos(v * 1.7)) + .030 * u * v - d, .705 + .255 * out);
            }, d > 0);
        });
        // The strake over it, at the foot of the column.
        patch(m, 8, 3, CARBON, function (u, v) { return on(-1.985 + .20 * u, .372 - .022 * u + .012 * v, .705 + .215 * Math.pow(u, .6) * (1 - .35 * v)); });
        // Dark behind it, and the springs' red ends are the shader's.
        block(m, CABIN, function (x, y, z) { return on(-1.80 + x * .08, .335 + y * .085, .42 + z * .42); });
        // The shoulder of bare carbon that climbs from the sill to the hoop.
        patch(m, 28, 14, CARBON, function (u, v) {
            var x = .60 - 1.24 * u, KNOT = [[.60, .770], [.34, .800], [.11, .840], [-.12, .885], [-.27, .940], [-.41, .905], [-.54, .810], [-.64, .740]], k = 0;
            while (k < KNOT.length - 2 && x < KNOT[k + 1][0]) ++k;
            var t = Math.max(0, Math.min(1, (KNOT[k][0] - x) / (KNOT[k][0] - KNOT[k + 1][0]))), top = KNOT[k][1] + (KNOT[k + 1][1] - KNOT[k][1]) * t * t * (3 - 2 * t);
            top = KNOT[k][1] + (KNOT[k + 1][1] - KNOT[k][1]) * (.6 * t + .4 * t * t * (3 - 2 * t));
            var low = .715, turn = Math.min(1, v / .72), in_ = Math.max(0, (v - .72) / .28);
            return on(x, low + (top - low) * Math.sin(turn * 1.5708) - in_ * .16, (.870 - .16 * smooth(.15, -.55, x)) - (.310 - .13 * smooth(.15, -.55, x)) * (1 - Math.cos(turn * 1.5708)) - .035 * in_);
        });
        // Seats and the padded hoops behind them.
        patch(m, 18, 12, SEAT, function (u, v) {
            var w = (v - .5) * 2, y = u < .35 ? .42 + .05 * w * w : .42 + (u - .35) / .65 * .37, x = u < .35 ? .48 - u / .35 * .50 : -.02 - (u - .35) / .65 * .20;
            return on(x + .08 * w * w * (u > .35 ? 1 : 0), y, .325 + w * (.250 - .055 * Math.max(0, u - .8) / .2));
        });
        tube(m, [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10].map(function (k) { var a = (k / 10 * 1.3 - .15) * Math.PI; return on(-.200 - .03 * Math.sin(a), .800 + .090 * Math.sin(a), .325 - Math.cos(a) * .108); }), .054, 14, SEAT);
        block(m, RED, function (x, y, z) { return on(-.180 + x * .004 - y * .003, .908 + y * .007, .325 + z * .024); });
        tube(m, [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12].map(function (k) { var a = k / 12 * Math.PI; return on(-.33 - .03 * Math.sin(a), .80 + .230 * Math.sin(a), .30 - Math.cos(a) * .160); }), .036, 12, CARBON);
    });
    // The wing: a cambered blade.
    patch(m, 20, 24, CARBON, function (u, v) {
        var a = u * Math.PI * 2, c = Math.cos(a), t = Math.sin(a), z = (v - .5) * 1.76;
        return V(-1.80 - c * .135, 1.000 + t * .014 * (1.15 - c) - .022 * (1 - c * c) + (1 - c) * .016, z);
    });
    // Splitter, wrapped around the nose and lifted at its ends.
    var edge = function (z, r) { return 2.368 - .28 * z * z - r; }, lift = function (z) { return .108 + .012 * Math.pow(Math.abs(z), 6); };
    patch(m, 2, 48, CARBON, function (u, v) { var z = (v - .5) * 1.93; return V(edge(z, .36 - .36 * u), lift(z), z); });
    patch(m, 1, 48, CARBON, function (u, v) { var z = (v - .5) * 1.93; return V(edge(z, .006 * u), lift(z) - .028 * u, z); });
    // Its ends run back along the wings to the wheels.
    [-1, 1].forEach(function (s) {
        block(m, CARBON, function (x, y, z) { var b = (1 - x) / 2; return V(2.115 - .43 * b, .112 + y * .016 + .012 * b, s * (.915 + .055 * b + z * (.030 + .012 * b))); });
        block(m, CARBON, function (x, y, z) { var b = (1 - x) / 2; return V(2.105 - .42 * b, .128 + .012 * b + y * .014, s * (.948 + .055 * b + z * .005)); });
    });
    // The face of the tail between the columns, and the drum that stands out of it.
    patch(m, 16, 32, PANEL, function (u, v) { var y = .757 - .357 * u, z = (v - .5) * 1.260; return V(stern(y, z) + (y < .402 ? .03 : 0), y, z); });
    lathe(m, V(-2.015, .608, 0), V(-1, 0, 0), [[.147, -.03], [.147, .036], [.142, .060], [.132, .077], [.120, .083], [.111, .080], [.107, .070], [.105, .036], [.001, .034]], 52, DRUM);
    block(m, CARBON, function (x, y, z) { return V(-1.935 + x * .045 + .03 * z * z, .797 + y * .010 - x * .008, z * .550); });
    block(m, TAIL, function (x, y, z) { return V(-1.965 + x * .006, .742 + y * .006, z * .130); });
    patch(m, 6, 12, CARBON, function (u, v) { var w = (v - .5) * 2; return V(-1.950 + .06 * w * w, .400 - .215 * u, w * .130 * (1 - .85 * u)); });
    // The badge under the lid.
    patch(m, 4, 28, CHROME, function (u, v) { var a = v * Math.PI * 2; return V(-1.992 - .004 * (1 - u * u), .775 + Math.sin(a) * u * .011, Math.cos(a) * u * .046); });
    // The snorkel behind the seats: a mouth under a flat lip, and the hump it
    // runs into over the engine.
    patch(m, 24, 24, CARBON, function (u, v) {
        var a = v * Math.PI, x = -.24 - u * 1.28, w = .15 + .30 * Math.sin(Math.min(1, u * 1.7) * 1.57) - .12 * u, top = 1.165 - .345 * Math.pow(u, 1.25), low = .80;
        return V(x, low + (top - low) * Math.pow(Math.sin(a), .42), -Math.cos(a) * w * (1.25 - .25 * Math.sin(a)));
    });
    [0, 1].forEach(function (under) {
        patch(m, 22, 16, CARBON, function (u, v) {
            var w = (v - .5) * 2, x = .195 - .90 * u, half = .205 * Math.pow(Math.sin(Math.PI * Math.min(.5, .04 + u * 1.1)), .55) * (1 - .25 * smooth(.6, 1, u));
            return V(x, 1.172 + .030 * Math.sin(Math.min(1, u * 2) * 1.57) - .185 * smooth(.35, 1, u) - .050 * w * w - under * .014 * (1 - w * w), w * half);
        });
    });
    patch(m, 4, 24, CABIN, function (u, v) { var w = (v - .5) * 2, y = .90 + u * .265; return V(-.228 + .012 * w * w, y, w * (.135 + .03 * u)); });
    // Dark under the tail.
    block(m, CABIN, function (x, y, z) { return V(-1.60 + x * .30, .290 + y * .060, z * .80); });
    // The tub and the dash. The steering wheel is apart: it turns.
    block(m, CABIN, function (x, y, z) { return V(.45 + x * .82, .30 + y * .06, z * .62); });
    block(m, CABIN, function (x, y, z) { return V(-.36 + x * .02, .60 + y * .26, z * .54); });
    patch(m, 14, 20, CABIN, function (u, v) { var w = (v - .5) * 2; return V(1.480 - .47 * Math.pow(Math.abs(w), 2.83) - u * (.78 - .25 * w * w), .748 + .045 * Math.abs(w) + .035 * Math.sin(u * 2.4) - (u > .85 ? (u - .85) * 1.6 : 0), w * .640); });
    [-1, 1].forEach(function (s) { block(m, CABIN, function (x, y, z) { return V(.40 + x * .78, .55 + y * .22, s * .560 + z * .012); }); });
    // The frame of the windscreen: thick pillars, a thin foot.
    [0, 1].forEach(function (v) { tube(m, [0, .2, .4, .6, .8, 1].map(function (u) { return pane(u, v).plus(V(-.022, -.004, v ? .012 : -.012)); }), .040, 14, CARBON); });
    tube(m, Array.from({ length: 21 }, function (_, k) { return pane(1, k / 20).plus(V(-.018, -.004, 0)); }), .028, 12, CARBON);
    // One wiper, parked across.
    tube(m, [pane(-.01, .53), pane(.05, .60).plus(V(.02, .020, 0)), pane(.22, .78).plus(V(.02, .022, 0))], .010, 8, CABIN);
    tube(m, [pane(.03, .60).plus(V(.010, .010, 0)), pane(.22, .78).plus(V(.010, .012, 0)), pane(.42, .95).plus(V(.010, .010, 0))], .009, 6, CABIN);
    // The badge in its drop at the foot of the screen, and the washer over it.
    var tilt = V(.62, .78, 0);
    var foot = [1.47, 1.60, 1.73, 1.88].map(function (x) { return skin(x, 0); });
    var ride = function (x) { var k = Math.max(0, Math.min(2.999, (x - 1.47) / .1367)), i = Math.floor(k); return foot[i] + (foot[i + 1] - foot[i]) * (k - i); };
    patch(m, 14, 12, CARBON, function (u, v) {
        var w = (v - .5) * 2, x = 1.470 + .405 * u, half = .078 * Math.pow(Math.max(0, 1 - Math.pow(u, 4.5)), .6);
        return V(x, ride(x) + .016 * (1 - w * w * w * w) - .006, w * half);
    });
    egg(m, V(1.795, .702, 0), V(.030, .012, .056), BADGE, .67);
    return m;
}
// The windscreen: u from the cowl to the header, v across.
function pane(u, v) {
    var w = (v - .5) * 2, a = Math.abs(w), low = V(1.501 - .484 * Math.pow(a, 2.83), .761 + .025 * Math.pow(a, 1.5), w * .648), high = V(.496, 1.142 - .022 * a * a, w * .453);
    return low.plus(high.minus(low).times(u)).plus(V(.012, .016, 0).times(Math.sin(u * Math.PI)));
}
function glass() {
    var m = sheet();
    patch(m, 14, 28, 0, pane, true);
    return m;
}
// The steering wheel around the origin, its column along +x: three spokes, and a mark at the top that tells how far it is turned.
function helm() {
    var m = sheet(), at = function (a, r) { return V(0, Math.sin(a) * r, Math.cos(a) * r); };
    tube(m, Array.from({ length: 41 }, function (_, k) { return at(k / 40 * Math.PI * 2, .160); }), .0150, 10, METAL);
    tube(m, [-2, -1, 0, 1, 2].map(function (k) { return at(Math.PI / 2 + k * .045, .160); }), .0165, 10, RED);
    [0, Math.PI, Math.PI * 1.5].forEach(function (a) {
        var out = at(a, 1), wide = at(a + Math.PI / 2, 1);
        block(m, CHROME, function (x, y, z) { var u = (y + 1) / 2; return V(.022 * (1 - u) + x * .003, 0, 0).plus(out.times(.026 + u * (.160 - .026))).plus(wide.times(z * (.017 - .006 * u))); });
    });
    lathe(m, V(.022, 0, 0), V(-1, 0, 0), [[.020, -.115], [.020, -.012], [.036, -.010], [.036, .008], [.030, .013]], 24, CABIN);
    lathe(m, V(.022, 0, 0), V(-1, 0, 0), [[.030, .013], [.024, .016], [.001, .017]], 24, CHROME);
    return m;
}
// One wheel around the origin, its face to +z, dished as deep as `dish`. The
// shader opens the spokes.
function wheel(r, wide, dish) {
    var m = sheet(), out = V(0, 0, 1), h = wide / 2, rim = r - .052;
    lathe(m, V(0, 0, 0), out, [[rim, -h], [r - .02, -h], [r, -h + .03], [r, h - .030], [r - .006, h - .012], [r - .022, h + .003], [rim + .006, h - .002], [rim, h - .010]].reverse(), 64, TYRE);
    lathe(m, V(0, 0, 0), out, [[rim, -h], [rim - .012, h - .07], [rim - .002, h - .008]].reverse(), 64, CABIN);
    // The face of the rim: a lip, the barrel, and the spokes down in it.
    lathe(m, V(0, 0, 0), out, [[rim + .002, h - .004], [rim - .006, h + .001], [rim - .014, h - .004], [rim - .022, h - .020 - dish * .55], [rim * .78, h - .024 - dish * .80], [rim * .45, h - .030 - dish], [.062, h - .034 - dish], [.056, h - .012 - dish], [.034, h - .004 - dish], [.030, h - .016 - dish], [.001, h - .018 - dish]].reverse(), 98, RIM);
    lathe(m, V(0, 0, 0), out, [[rim * .80, h - .13 - dish], [rim * .40, h - .13 - dish], [.001, h - .13 - dish]].reverse(), 48, BRAKE);
    block(m, RED, function (x, y, z) { var a = -.5 + y * .42, q = rim * (.70 + x * .13); return V(Math.cos(a) * q, Math.sin(a) * q, h - .125 - dish + z * .035); });
    return m;
}
