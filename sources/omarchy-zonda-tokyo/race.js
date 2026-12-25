.pragma library
// The race of the Tokyo road: seven rivals, one lap after another without end. Only sums,
// no graphics: distances in meters from where the race began, z from the middle of the road.
var LAP = 5000, CARS = 7, LONG = 4.5, WIDE = 2.05;
// Meters a second: the most any of them makes, the last of the line and what each ahead of it
// has more, what a win adds; and how little the leader waits.
var PACE = [108, 83, 1.9, 1.2, 600];
// And how those behind come back: from how far, the most they gain, and how soon.
var BACK = [-12, .26, 260];
var NAMES = ["REN", "YUKI", "KAITO", "HANA", "SORA", "RIKU", "MIKA", "HARU", "TORA", "NAMI", "KENJI", "AOI", "RAIDEN", "SUZU", "GORO", "EMI"];
var LANES = [-4.3, -1.5, 1.5, 4.3];

function clamp(v, a, b) { return Math.max(a, Math.min(b, v)); }
// How hard the next lap is: up with a win, down a little without one, more for who ends
// in the second half.
function level(now, place) { return Math.max(1, now + (place === 1 ? 1 : place > 4 ? -1 : -.5)); }
// The rivals of a lap, in a line ahead of `from`.
function grid(lap, hard, from, speed) {
    var out = [];
    for (var i = 0; i < CARS; ++i) out.push({
        name: NAMES[(i + (lap - 1) * 5) % NAMES.length], hue: i,
        d: from + 17 + i * 13, z: LANES[(i * 2 + 1 + lap) % 4], vz: 0, v: Math.max(30, speed * .9),
        // The last of the line is the one to beat.
        top: Math.min(PACE[0], PACE[1] + i * PACE[2] + (hard - 1) * PACE[3]), nerve: .25 + .1 * i,
        goal: LANES[(i * 2 + 1 + lap) % 4], think: Math.random() * 1.5, boost: 0, rest: 5 + Math.random() * 9, brake: 0, show: 0, ahead: true, bump: 0
    });
    return out;
}
// The next lap: who was passed is out, and as many new ones come out of the haze ahead.
function renew(cars, lap, hard, d, speed) {
    var fresh = grid(lap, hard, d, speed), used = cars.filter(function (r) { return r.d > d; }).map(function (r) { return r.name; }), n = 0, name = lap * 5;
    cars.forEach(function (r, i) {
        r.top = fresh[i].top;
        if (r.d > d) return;
        while (used.indexOf(NAMES[name % NAMES.length]) >= 0) ++name;
        fresh[i].name = NAMES[name++ % NAMES.length];
        fresh[i].d = d + 165 + 13 * n++;
        cars[i] = fresh[i];
    });
}
// One step of all of them. `me` is { d, z, v }; bend(x) the bend of the road x meters ahead.
function step(cars, me, dt, bend) {
    cars.forEach(function (r) {
        var x = r.d - me.d, want = r.top;
        // They wait a little for who falls behind, and do not let go of who leads.
        if (x > 50) want *= 1 - Math.min(.24, (x - 50) / PACE[4]);
        else if (x < BACK[0]) want *= 1 + Math.min(BACK[1], (BACK[0] - x) / BACK[2]);
        want -= Math.min(9, Math.abs(bend(x)) * 850);
        r.rest -= dt;
        if (r.rest < 0) { r.boost = 1; r.rest = 7 + Math.random() * 10 * (1.4 - r.nerve); }
        r.boost *= Math.exp(-dt * .8);
        if (r.boost < .01) r.boost = 0;
        want += 9 * r.boost;

        // Who is in the way, and how free each lane is.
        var others = cars.filter(function (o) { return o !== r; }).concat([me]), wall = 1e3, slow = 0;
        others.forEach(function (o) {
            var gap = o.d - r.d;
            if (gap > 0 && gap < wall && Math.abs(o.z - r.z) < WIDE + .15) { wall = gap; slow = o.v; }
        });
        var reach = LONG + 4 + Math.max(0, r.v - slow) * 1.1;
        r.think -= dt;
        if (wall < reach + 9 && r.think < 1.1 || r.think < 0) {
            var best = -1e9, pick = r.goal;
            LANES.forEach(function (z) {
                var s = -Math.abs(z - r.z) * .35 - (z === r.goal ? 0 : .3) + Math.random() * .5;
                others.forEach(function (o) {
                    var gap = o.d - r.d;
                    if (Math.abs(o.z - z) > WIDE + .5) return;
                    if (gap > -LONG - 2 && gap < LONG + 1) s -= 9;
                    else if (gap > 0 && gap < 45) s -= 3.5 * (1 - gap / 45) + (o.v < r.v ? 1 : 0);
                });
                // In front of the player and close, the bold ones close the door.
                if (x > LONG && x < 26) s += 1.6 * r.nerve * (1 - Math.min(1, Math.abs(z - me.z) / 3));
                if (s > best) { best = s; pick = z; }
            });
            r.goal = pick;
            r.think = 1.2 + Math.random() * 2.2;
        }
        if (wall < reach) want = Math.min(want, slow - (wall < LONG + 2 ? 4 : 0));
        var a = clamp((want - r.v) * 1.1, -24, 15);
        r.v = Math.max(8, r.v + a * dt);
        r.brake += ((a < -5 ? 1 : 0) - r.brake) * (1 - Math.exp(-dt * 9));
        r.vz += (clamp((r.goal - r.z) * 1.5, -4.6, 4.6) - r.vz) * (1 - Math.exp(-dt * 4));
        // Not into the side of the one beside it.
        others.forEach(function (o) {
            var gap = Math.abs(o.d - r.d), aside = o.z - r.z;
            if (gap < LONG + .6 && Math.abs(aside) < WIDE + .45 && aside * r.vz > 0) r.vz *= Math.exp(-dt * 14);
        });
        r.bump *= Math.exp(-dt * 5);
        r.z += (r.vz + r.bump) * dt;
        if (Math.abs(r.z) > 5.5) { r.z = 5.5 * Math.sign(r.z); r.vz = r.bump = 0; }
        r.d += r.v * dt;
        r.show = Math.min(1, r.show + dt * 1.4);
    });
    // Two of them never share a place.
    for (var i = 0; i < cars.length; ++i) for (var j = i + 1; j < cars.length; ++j) {
        var a = cars[i], b = cars[j], dx = b.d - a.d, dz = b.z - a.z, over = WIDE - Math.abs(dz);
        if (Math.abs(dx) >= LONG || over <= 0) continue;
        if (LONG - Math.abs(dx) < over * 1.2) { var back = dx > 0 ? a : b, front = dx > 0 ? b : a; back.d = front.d - LONG; back.v = Math.min(back.v, front.v - 1); }
        else { var s = Math.sign(dz) || 1; a.z = clamp(a.z - s * over / 2, -5.5, 5.5); b.z = clamp(b.z + s * over / 2, -5.5, 5.5); }
    }
}
// The player's own car in the race: the most it makes and how hard it pulls, with the
// nitro (0 to 1) and in a slipstream. The tank is filled by driving well.
function engine(v, gas, rev, wake) {
    var top = 95 + 24 * rev + 7 * wake;
    if (v > top) return (top - v) * .8;
    return ((gas ? 26 : 0) + 34 * rev + 9 * wake) * Math.max(0, 1 - v / top);
}
var SHOT = .25;
function refill(dt, wake, passed, marks) { return dt * (.008 + .085 * wake) + .07 * passed + .03 * marks; }
// What the player feels of the cars: the speed and the push aside that are left after a
// touch, how hard it was, on which side, and how much of a slipstream there is.
function touch(cars, me) {
    var out = { v: me.v, z: me.z, push: 0, hard: 0, side: 0, wake: 0 };
    cars.forEach(function (r) {
        if (r.show < .5) return;
        var dx = r.d - me.d, dz = r.z - out.z, over = WIDE - Math.abs(dz), long_ = LONG - Math.abs(dx);
        if (dx > LONG && dx < 32 && Math.abs(dz) < 1.5) out.wake = Math.max(out.wake, (1 - Math.abs(dz) / 1.5) * Math.min(1, (34 - dx) / 14));
        if (over <= 0 || long_ <= 0) return;
        var s = Math.sign(dz) || 1;
        if (long_ < over * 1.5) {
            // Nose to tail: who comes from behind loses, who is hit is thrown ahead.
            var hit = dx > 0 ? out.v - r.v : r.v - out.v;
            if (dx > 0) { out.v = Math.min(out.v, r.v - 5 - Math.max(0, hit) * .5); r.d = me.d + LONG + .02; r.v += 3 + Math.max(0, hit) * .4; }
            else { r.d = me.d - LONG - .02; r.v = Math.min(r.v, out.v - 3); out.v += Math.min(3, Math.max(0, hit) * .3); }
            out.hard = Math.max(out.hard, Math.min(1, .15 + Math.max(0, hit) * .05));
        } else {
            // Side to side they lean on each other.
            out.z = clamp(out.z - s * over * .5, -5.5, 5.5);
            r.z = clamp(r.z + s * over * .5, -5.5, 5.5);
            if (Math.abs(r.z - out.z) < WIDE - .01) out.z = r.z - s * WIDE;
            out.push -= s * 2.6;
            r.bump += s * 3.4;
            r.vz *= .2;
            out.v *= .994;
            out.hard = Math.max(out.hard, .35);
            out.side = s;
        }
    });
    return out;
}
function rank(cars, d) { return 1 + cars.filter(function (r) { return r.d > d; }).length; }
function nth(n) { return n + (n === 1 ? "ST" : n === 2 ? "ND" : n === 3 ? "RD" : "TH"); }
