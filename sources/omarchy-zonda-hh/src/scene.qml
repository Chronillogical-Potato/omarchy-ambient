import QtCore
import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "car.js" as Car
import "track.js" as Track
/*V*/import "norse.js" as Norse
/*v*//*T*/import "race.js" as Race
import "tokyo.js" as Tokyo
/*t*/
/*R*/// A blue racing car on a wet circuit over the sea, at night, all neon. The car
// stands at the origin with its nose to +x and the road runs under it, through giant
// Omarchy marks that turn about it: they and the strips of light on the walls wake as
// it comes near, stay hot behind it and slide over its paint. The pointer or left
// stick picks the lane, the wheel or the triggers are the throttle and the brakes, a
// click or A is a shot of nitro that sends a ring of light down the track, a right
// click, LB or RB changes the camera. The music turns the marks and fills their
// strokes, builds the city on the horizon, lights the walls and rocks the car.
/*r*//*V*/// The car of Zonda HH on another road: the bridge that trembles, which in the old songs is
// the way from here to where the gods live, as the north would build it today. Its floor is
// the northern lights, three strands of them plaited, with runes along both sides and
// curtains of light on its edges. It hangs by stays of light from blades of metal, slabs of
// black glass float beside it, and a city stands on the shore of the fjord. The car stands
// at the origin with its nose to +x and the road runs under it. The music goes through the
// strands, the runes, the rail, the stays and the curtains.
// The pointer, the clicks and the wheel do what they do on the circuit.
/*v*//*T*/// The car of Zonda HH in a race through Tokyo, some years from now: an expressway on
// stilts between houses with signs from top to bottom, under the gates of a shrine and the
// green signs of the exits, with the tower beside it, a train on its own track, and the
// mountain with its snow under the moon. The car stands at the origin with its nose to +x
// and the road runs under it. The music climbs the screens on the houses and the tower.
// The pointer, the clicks and the wheel do what they do on the circuit.
/*t*///
// With the desktop in focus, holding W A S D or the arrows makes a game of it: seen
// from behind, with a speedometer, the distance, a bar that sets it against the longest
// drive before, and Omarchy marks on the road that fly to their counter when picked up. Space is the nitro, the right button turns the camera around the car, and ten
// seconds with nobody at the wheel, or Escape, give the background back.
/*T*/// Only then are there others on the road: seven of them, and a race of five kilometers after
// another. Driving behind one of them, passing them and the marks fill the nitro.
/*t*/Item {
    id: scene

    property real time: 0
    property real age: 0
    property real wind: 0.3
    property real rev: 0
    property int shot: 0
    property real stay: 0

    // The drive: meters along the lap, meters per second, meters off the middle.
    property real along: 900
    property real speed: 38
    property real lane: 0
    property real drift: 0
    property real push: 0
    property real brake: 0
    property real steer: 0
    property real held: 0
    property real spin: 0
    // The beat and the nitro as light: up in a few frames and not in one, or the
    // whole screen would flash with every drum.
    property real beat: 0
    property real surge: 0
    // How far the two rings of light have come and how strong each is.
    property vector4d rings: Qt.vector4d(1e4, 0, 1e4, 0)
    property real roll: 0
    property real pitch: 0
    property real yaw: 0
    property var swing: Track.swing(along)
    property var climb: Track.climb(along)
    // For the shaders: see `here` and `rise` in them.
    property vector4d here
    property vector4d rise
    property vector4d waves: Qt.vector4d(1e4, 0, 1e4, 0)
    property vector2d gone: Qt.vector2d(3000, 0)
    property real passed: 0
    // How far the marks over the road have turned.
    property real turn: 0
    property matrix4x4 past
    // The marks near the car, for its paint: see lamp() and pose() in part.frag.
    property var lamps: [Qt.matrix4x4(), Qt.matrix4x4(), Qt.matrix4x4()]
    property var poses: [Qt.matrix4x4(), Qt.matrix4x4(), Qt.matrix4x4()]
    property var laneBefore: []
/*T*/
    // The race: the others, the lap it is on and where it ends, how hard they are to beat,
    // the laps won, the place, how much nitro there is and how good the slipstream.
    property var cars: []
    property int lap: 1
    property real finish: Race.LAP
    property real hard: 1
    property int wins: 0
    property int position: Race.CARS + 1
    property real tank: 0.5
    property real wake: 0
    property int counted: 0
    property real told: 0
    // For the shaders, a column for each: where it is, how far aside, its heading and its
    // color; its brakes, its nitro, how it leans and how much of it there is.
    property var cast: [Qt.matrix4x4(), Qt.matrix4x4(), Qt.matrix4x4(), Qt.matrix4x4()]
    // How far ahead the middle of the train is, and how long until the next one.
    property real rail: 1e4
    property real due: 4
/*t*/    property vector3d sun: Qt.vector3d(0.34, 0.62, -0.62).normalized()

    // The game. `game` eases between the background (0) and it (1).
    property bool playing: false
    property real game: 0
    property real holding: 0
    property real unattended: 0
    property real driven: 0
    property int marks: 0
    // The longest drive before this one, in meters: what the bar measures it against.
    property real best: 0
    property real kept: 0
    // The same for the marks.
    property int mostMarks: 0
    property int keptMarks: 0
    property real wheel: 0
    property real jolt: 0
    // The places along the lap whose mark is gone, and those picked that are on their way to
    // the counter: how long ago, how far aside, how they stood, 1. `taken` is a bit for each place around the car.
    property var emptied: ({})
    property var picked: []
    property real taken: 0
    property matrix4x4 picks
    property matrix4x4 picks2
    readonly property real flight: 0.75
    // Where the counter is in the scene, and the size of the mark on it.
    property vector4d purse
    // How far the right button has turned the camera, and where it is going.
    property var around: [0, 0]
    property var turned: [0, 0]
    property var grabbed: null
    property real rested: 9
    readonly property var chase: [Qt.vector3d(-6.5, 2.05, 0), Qt.vector3d(5.0, 0.95, 0), 52]

    function down(...names) { const held = ambient.keys?.held ?? []; return names.some(n => held.includes(n)) ? 1 : 0; }
    function start() {
        playing = true;
        unattended = driven = marks = wheel = 0;
        // Read again: another screen may have gone further.
        records.sync();
        best = kept = Math.max(0, Number(records.value("distance", 0)) || 0);
        mostMarks = keptMarks = Math.max(0, Math.floor(Number(records.value("marks", 0)) || 0));
        emptied = {};
        picked = [];
        around = [0, 0];
        turned = [0, 0];
        rested = 9;
        if (records.value("nitro", "") === "") reminder.restart();
/*T*/        lap = hard = 1;
        wins = counted = wake = 0;
        tank = 0.5;
        finish = Race.LAP;
        cars = Race.grid(1, 1, 0, speed);
        position = cars.length + 1;
        board.say("OVERTAKE THEM ALL", "\u30ec\u30fc\u30b9\u958b\u59cb");
/*t*/    }
    // Only the longest drive is kept, and the most marks, those on their way included.
    function keep() {
        const all = marks + picked.length;
        if (driven <= kept && all <= keptMarks) return;
        if (driven > kept) { kept = driven; records.setValue("distance", Math.round(driven * 10) / 10); }
        if (all > keptMarks) { keptMarks = all; records.setValue("marks", all); }
        records.sync();
    }
    function leave() {
        if (!playing) return;
        playing = false;
        keep();
        holding = 0;
        grabbed = null;
        stay = 0;
        // The way back is a short one, too.
        around = [Math.atan2(Math.sin(around[0]), Math.cos(around[0])), around[1]];
        turned = [0, 0];
        reminder.stop();
    }
    function play(dt) {
        const any = down("w", "a", "s", "d", "up", "left", "down", "right");
        if (!playing) {
            // Held, not brushed.
            holding = any ? holding + dt : 0;
            if (holding > 0.25) start();
        } else {
            const drag = (ambient.pointer.buttons & Qt.RightButton) !== 0;
            unattended = any || drag || down("space") ? 0 : unattended + dt;
            if (unattended > 10) leave();
            if (drag && playing) {
                const p = [ambient.pointer.x, ambient.pointer.y];
                if (grabbed) turned = [turned[0] - (p[0] - grabbed[0]) * 3.0, Math.max(-0.30, Math.min(1.1, turned[1] - (p[1] - grabbed[1]) * 1.3))];
                grabbed = p;
                rested = 0;
            } else {
                grabbed = null;
                rested += dt;
                // Let go of, it looks ahead again once the car goes on.
                if (rested > 1.4 && speed > 4) {
                    const full = Math.PI * 2 * Math.round(turned[0] / (Math.PI * 2)), k = Math.exp(-dt * 1.8);
                    turned = [full + (turned[0] - full) * k, turned[1] * k];
                }
            }
        }
        const k = 1 - Math.exp(-dt * (playing ? 14 : 2.5));
        around = [around[0] + (turned[0] - around[0]) * k, around[1] + (turned[1] - around[1]) * k];
        game += ((playing ? 1 : 0) - game) * (1 - Math.exp(-dt * 3.2));
        if (!playing && game < 0.004) game = 0;
        jolt *= Math.exp(-dt * 7);
        for (const p of picked) p[0] += dt;
        while (picked.length && picked[0][0] >= flight) bank();
    }
    // One has reached the counter.
    function bank() {
        picked.shift();
        marks += 1;
        hud.picked();
    }
    // Picks up what the nose has just come by, from `from` to where it is now.
    function gather(from, step) {
        const places = Track.LAP / Track.COIN, nose = 1.6;
        for (let k = Math.ceil((from + nose) / Track.COIN); k * Track.COIN <= from + step + nose; ++k) {
            const at = k % places, z = Track.coin(k);
            if (z > 90 || emptied[at] || Math.abs(z - lane) > 1.75) continue;
            emptied[at] = true;
            picked.push([0, z - lane, (time * 2.3 + k * 0.45) % (Math.PI * 2), 1]);
            if (picked.length > 8) bank();
        }
        // They are back when the lap comes round again.
        delete emptied[(Math.floor(from / Track.COIN) - 5 + places) % places];
    }

    // The cameras: where each stands, what it looks at, and its field of view.
    readonly property var shots: [
        [Qt.vector3d(5.6, 0.68, -2.9), Qt.vector3d(-0.4, 0.92, 0.3), 36],
        [Qt.vector3d(-6.6, 1.75, 0.9), Qt.vector3d(5.0, 0.95, 0), 44],
        [Qt.vector3d(9.4, 1.10, 0), Qt.vector3d(0, 0.95, 0), 19],
        [Qt.vector3d(2.5, 0.72, 4.9), Qt.vector3d(-0.3, 0.80, -0.3), 40],
        [Qt.vector3d(-4.2, 0.62, -2.2), Qt.vector3d(0.6, 0.72, 0), 46],
        [Qt.vector3d(-6.4, 4.3, -2.5), Qt.vector3d(2.0, 0.95, 0.15), 44]
    ]
    property vector3d eye: shots[0][0]
    property vector3d target: shots[0][1]
    property real field: 33

    // The camera goes around the car, never over its roof at arm's length nor
    // through it, and stays between the walls: where it stands is an angle, a
    // distance and a height, and those are what change between two places.
    readonly property real nearest: 3.2
    property var stand: [Math.atan2(5.6, -2.9), Math.hypot(5.6, 2.9), 0.68, -0.4, 0.92, 0.3, 36]
    property var pace: [0, 0, 0, 0, 0, 0, 0]
    property real lean: 0
    property real lift: 0
    property real close: 1
    // Where the middle of the road is x meters ahead, seen from the car.
    function middle(x) {
        return [Track.swing(along + x)[0] - swing[0] - swing[1] * x, Track.climb(along + x)[0] - climb[0] - climb[1] * x];
    }
    function walk(dt) {
        const s = playing ? chase : shots[shot], goal = [Math.atan2(s[0].x, s[0].z), Math.hypot(s[0].x, s[0].z), s[0].y, s[1].x, s[1].y, s[1].z, s[2]];
        // The short way around.
        goal[0] = stand[0] + Math.atan2(Math.sin(goal[0] - stand[0]), Math.cos(goal[0] - stand[0]));
        // Sets off and arrives gently; a new place on the way only bends the walk.
        const w = 1.7 + 1.1 * game, e = Math.exp(-w * dt);
        for (let i = 0; i < 7; ++i) {
            const d = stand[i] - goal[i], c = pace[i] + w * d;
            stand[i] = goal[i] + (d + c * dt) * e;
            pace[i] = (pace[i] - w * c * dt) * e;
        }
        // On top of it the hand, a slow sway, and what the speed does to a camera:
        // it falls behind when the car leaps, it trembles, it sees wider.
        const k = 1 - Math.exp(-dt * 1.3), fast = Math.max(0, speed / 40 - 0.6);
        const calm = 1 - 0.9 * game;
        lean += ((pilot.steerX * 6 + Math.sin(time * 0.17) * 7 + pilot.orbitX * 0.35) * calm * Math.PI / 180 - lean) * k;
        lift += ((pilot.steerY * 0.22 + Math.sin(time * 0.23) * 0.10 + pilot.orbitY * 0.02) * calm - lift) * k;
        close += (1 + Math.max(-0.10, Math.min(0.16, push * 0.011)) * Math.sign(-Math.sin(stand[0])) - close) * (1 - Math.exp(-dt * 2.2));
        const angle = stand[0] + lean + around[0];
        let high = Math.max(0.32, stand[2] + lift + Math.sin(around[1]) * stand[1]);
        const clear = nearest * Math.max(0, Math.min(1, (4.2 - high) / 1.6));
        let far = Math.max(clear, stand[1] * close * Math.cos(around[1]));
        // Not into a wall, wherever the car is between them.
        const side = Math.cos(angle), room = 6.3 - Math.sign(side) * lane;
        if (Math.abs(side) * far > room) {
            far = room / Math.abs(side);
            // With no room left beside the car it passes over it.
            high = Math.max(high, 0.55 + Math.sqrt(Math.max(0, nearest * nearest - far * far)));
        }
        const x = Math.sin(angle) * far, m = middle(x), shake = 0.0035 * Math.min(1.6, fast * fast) + 0.012 * surge + 0.05 * jolt;
        const near = Math.min(1, Math.abs(x) / 4);
        eye = Qt.vector3d(x, high + m[1] + Math.sin(time * 41) * shake + Math.sin(time * 67) * shake * 0.6, side * far + m[0] * near + Math.sin(time * 53 + 1) * shake);
        const t = middle(stand[3]);
        // On the way from one place to another, or turned around the car, it keeps its eye on it.
        const busy = Math.min(1, Math.hypot(pace[0], pace[1] * 0.3, pace[2] * 0.3) * 1.3 + (1 - Math.cos(around[0])) * 2.5 + Math.abs(around[1]) * 1.2);
        target = Qt.vector3d(stand[3] * (1 - busy) + 0.15 * busy, (stand[4] + t[1]) * (1 - busy) + 0.55 * busy, (stand[5] + t[0]) * (1 - busy));
        field = Math.max(stand[6] + Math.min(9, 5 * fast * fast + 5 * surge), Math.min(74, whole()));
    }

    // The field of view that holds the whole car, on a narrow screen too.
    function whole() {
        const f = target.minus(eye).normalized(), r = f.crossProduct(Qt.vector3d(0, 1, 0)).normalized(), u = r.crossProduct(f), wide = width / Math.max(1, height);
        let need = 0;
        for (let i = 0; i < 8; ++i) {
            const v = Qt.vector3d(i & 1 ? 2.35 : -2.15, i & 2 ? 1.12 : 0, i & 4 ? 1 : -1).minus(eye), d = Math.max(0.5, v.dotProduct(f));
            need = Math.max(need, Math.abs(v.dotProduct(u)) / d, Math.abs(v.dotProduct(r)) / d / wide);
        }
        return Math.atan(need * 1.05) * 360 / Math.PI;
    }

    function drive(dt) {
        // Faster with the music and the machine's work, slower into a bend.
        const throttle = pilot.boost;
        const want = 38 + ambient.audio.energy * 12 + ambient.load.cpu * 7 + (throttle > 0 ? throttle * 26 : throttle * 28) + rev * 26 - Math.min(15, Math.max(0, Math.abs(Track.swing(along + 45)[2]) - 0.002) * 2600);
        // Off the throttle it coasts; it brakes for a bend, or when it is told to.
        let a = Math.max(throttle < -0.05 ? -26 : rev > 0.02 ? -6 : -15, Math.min(20, (want - speed) * 1.5));
        if (playing) {
            // Hard off the line, harder with the nitro, until the air holds it: 350 km/h
            // on the throttle, some 400 with both.
            const gas = down("w", "up"), stop = down("s", "down")/*Q*/, top = 97 + 16 * rev/*q*/;
/*Q*/            a = (gas ? 26 : 0) + 22 * rev;
            a *= Math.max(0, 1 - speed / top);
            if (speed > top) a = (top - speed) * 0.8;
/*q*//*T*/            a = Race.engine(speed, gas, rev, wake);
/*t*/            if (!gas && rev < 0.05) a = -1.5 - speed * 0.07;
            if (stop) a = -34;
        }
        speed = playing ? Math.max(0, speed + a * dt) : Math.max(Math.min(6, speed + 12 * dt), speed + a * dt);
        push += (a - push) * (1 - Math.exp(-dt * 5));
        brake += (Math.max(0, Math.min(1, (-push - 8) / 7)) - brake) * (1 - Math.exp(-dt * 9));
        const step = speed * dt;
        if (playing) {
            driven += step;
            // Now and then on the way, too: nobody says goodbye to a background.
            if (driven > best && driven > kept + 400 || marks > mostMarks && marks >= keptMarks + 20) keep();
            gather(along, step);
        }
        along = (along + step) % Track.LAP;
        passed = (passed + step) % 140;
        // Too fast for the eye, a wheel seems to turn slowly.
        spin = (spin + Math.min(speed / 0.345, 6.5) * dt * 180 / Math.PI) % 360;
        swing = Track.swing(along);
        climb = Track.climb(along);
        turn = (turn + dt * (0.32 + ambient.audio.energy * 0.5 + beat * 1.3 + surge * 1.8)) % (Math.PI * 2);
        gone = Qt.vector2d((gone.x + step) % 60000, swing[0]);

        // The lane is where the hand points on the road, whichever way the camera
        // looks; left alone the car cuts the bends.
        const aside = camera.right.z, over = Math.max(0, Math.min(1, (eye.y - 3) / 2));
        const hand = pilot.steerX * aside * 1.3 / (0.3 + Math.abs(aside)) + pilot.steerY * camera.up.z * over;
        const line = Math.max(-2.3, Math.min(2.3, swing[2] * 330));
        const goal = Math.max(-3.6, Math.min(3.6, line * (1 - pilot.manual) + hand * (0.8 + 2.9 * pilot.manual)));
        let pull = Math.max(-9, Math.min(9, (goal - lane) * 3.2 - drift * 3.4));
        wheel += ((playing ? down("d", "right") - down("a", "left") : 0) - wheel) * (1 - Math.exp(-dt * 7));
        if (playing) {
            // The tyres follow the wheel, and a bend taken fast carries it outward.
            pull = (wheel * Math.min(1, speed / 9) * (6 + speed * 0.055) - Math.max(-3.5, Math.min(3.5, swing[2] * speed * speed * 0.035)) - drift) * 5;
        }
        drift += pull * dt;
        lane += drift * dt;
        // Against the wall it scrapes along and loses speed.
        if (playing && Math.abs(lane) > 5.5) {
            const hit = Math.abs(drift);
            if (hit > 1) jolt = Math.min(1, jolt + hit * 0.12);
            speed = Math.max(Math.min(speed, 14), speed * Math.exp(-dt * 0.9) - hit * 0.35);
            lane = 5.5 * Math.sign(lane);
            drift *= -0.25;
        }
        if (!laneBefore.length || laneBefore[0][0] > 1) laneBefore.unshift([0, lane]);
        for (const p of laneBefore) p[0] += step;
        while (laneBefore.length > 2 && laneBefore[laneBefore.length - 2][0] > 48) laneBefore.pop();
        const was = [];
        for (let i = 0, k = 0; i < 16; ++i) {
            while (k < laneBefore.length - 1 && laneBefore[k][0] < i * 3) ++k;
            const q = laneBefore[k], p = k ? laneBefore[k - 1] : [0, lane], t = Math.max(0, Math.min(1, (i * 3 - p[0]) / Math.max(0.01, q[0] - p[0])));
            was.push(p[1] + (q[1] - p[1]) * t);
        }
        // Columns of four, as GLSL counts them.
        past = Qt.matrix4x4(was[0], was[4], was[8], was[12], was[1], was[5], was[9], was[13], was[2], was[6], was[10], was[14], was[3], was[7], was[11], was[15]);

        // What the body does: it rolls out of a bend, dives and squats.
        const side = swing[2] * speed * speed + pull, ease = 1 - Math.exp(-dt * 6);
        roll += (Math.max(-2.4, Math.min(2.4, side * -0.12)) - roll) * ease;
        pitch += (Math.max(-1.0, Math.min(0.9, push * 0.045)) + Math.sin(time * 23) * 0.03 - pitch) * ease;
        yaw += (-(drift / Math.max(12, speed)) * (1.5 - 0.3 * game) * 180 / Math.PI - yaw) * ease;
        steer += (Math.max(-24, Math.min(24, Math.max(-16, Math.min(16, -side * 0.75)) - wheel * 20 / (1 + speed / 30))) - steer) * ease;
        // The steering wheel goes five times as far, as fast as hands turn it.
        held += (steer * -5 - held) * (1 - Math.exp(-dt * 8));

        here = Qt.vector4d(along, swing[0], swing[1], lane);
        rise = Qt.vector4d(climb[0], climb[1], speed / 40, brake);
        rings = Qt.vector4d(rings.x + dt * 95, rings.y * Math.exp(-dt * 0.9), rings.z + dt * 60, rings.w * Math.exp(-dt * 1.4));
        waves = Qt.vector4d(rings.x, rings.y * Math.min(1, rings.x / 18), rings.z, rings.w * Math.min(1, rings.z / 14));
        // The road turns, so the moon goes around.
        const c = Math.atan(swing[1]);
        sun = Qt.vector3d(0.34 * Math.cos(c) - 0.62 * Math.sin(c), 0.62, -0.62 * Math.cos(c) - 0.34 * Math.sin(c)).normalized();
    }
/*T*/    // The others drive, and the car feels them.
    function race(dt) {
        rail += (76 - speed) * dt;
        if (Math.abs(rail) > 450) {
            due -= dt;
            // From behind while the car is slower than it, or else from ahead.
            if (due < 0) { due = 7 + Math.random() * 9; rail = speed < 72 ? -450 : 450; }
        }
        if (game === 0) { if (cars.length) cars = []; return; }
        const me = { d: driven, z: lane, v: speed };
        Race.step(cars, me, dt, x => Track.swing(along + x)[2]);
        if (!playing) { wake = 0; return; }
        const t = Race.touch(cars, me), now = Race.rank(cars, driven);
        speed = t.v;
        lane = t.z;
        drift += t.push;
        jolt = Math.max(jolt, t.hard);
        wake += (t.wake * Math.min(1, speed / 40) - wake) * (1 - Math.exp(-dt * 5));
        tank = Math.min(1, tank + Race.refill(dt, wake, Math.max(0, position - now), marks - counted));
        counted = marks;
        position = now;
        if (driven >= finish) {
            if (now === 1) {
                wins += 1;
                if (wins > (Number(records.value("wins", 0)) || 0)) records.setValue("wins", wins);
            }
            hard = Race.level(hard, now);
            lap += 1;
            finish += Race.LAP;
            Race.renew(cars, lap, hard, driven, speed);
            position = Race.rank(cars, driven);
            rings = Qt.vector4d(0, 1.2, rings.z, rings.w);
            board.say(now === 1 ? "LAP WON" : Race.nth(now) + " PLACE", now === 1 ? "\u512a\u52dd" : "\u65b0\u3057\u3044\u6311\u6226\u8005", now === 1);
        }
        // The list is read, not watched: a few times a second is enough.
        told -= dt;
        if (told < 0) { told = 0.2; board.tell(cars, driven); }
    }
/*t*/    // What burning(), wheel() and middle() give in the shaders for the twelve marks
    // around the car, once a frame and not for every point of its paint.
    function light() {
        // As the shaders know the place, or they would not agree on the mark by the car.
        const s = Math.fround(along), hues = Track.gases(themed), first = Math.floor(s / Track.GATE) - 5, l = [], p = [], a = ambient.audio;
        for (let i = 0; i < 12; ++i) {
            const k = first + i, x = k * Track.GATE - s;
            if (Track.stands(k)) {
                const band = Track.mod(k, 8) / 7 * 15, b = Math.floor(band), low = a.band(b), loud = low + (a.band(Math.min(b + 1, 15)) - low) * (band - b);
                const d1 = (Math.abs(x) - waves.x) / 5, d2 = (Math.abs(x) - waves.z) / 7, ring = waves.y * Math.exp(-d1 * d1) + waves.w * Math.exp(-d2 * d2);
                const hot = 0.42 + (x > 0 ? 0.75 * Math.exp(-x / 26) : 1.05 * Math.exp(x / 42)) + 0.55 * loud + 0.9 * ring + 0.25 * surge + 0.30 * beat;
                const c = Track.tint(k, hues);
                l.push(c[0] * hot, c[1] * hot, c[2] * hot, x);
            } else l.push(0, 0, 0, x);
            const t = turn + k * 0.16362462 - 1.1 * x / (Math.abs(x) + 18), m = middle(x);
            p.push(Math.cos(t), Math.sin(t), m[0] - lane, m[1]);
        }
        // A column for each mark.
        const pack = (v, o) => Qt.matrix4x4(v[o], v[o + 4], v[o + 8], v[o + 12], v[o + 1], v[o + 5], v[o + 9], v[o + 13], v[o + 2], v[o + 6], v[o + 10], v[o + 14], v[o + 3], v[o + 7], v[o + 11], v[o + 15]);
/*T*/        if (game > 0) {
            const a = [], b = [];
            for (const r of cars) {
                a.push(r.d - driven, r.z, Math.atan2(r.vz + r.bump, Math.max(14, r.v)) * 1.6, r.hue);
                b.push(r.brake, r.boost, r.vz * 0.007, r.show);
            }
            while (a.length < 32) { a.push(0, 0, 0, 0); b.push(0, 0, 0, 0); }
            cast = [pack(a, 0), pack(a, 16), pack(b, 0), pack(b, 16)];
        }
/*t*/        if (game > 0) {
            const from = Math.floor(s / Track.COIN) - 2, places = Track.LAP / Track.COIN, q = [];
            let bits = 0;
            for (let i = 0; i < 24; ++i) if (emptied[(from + i + places) % places]) bits += 2 ** i;
            taken = bits;
            for (let i = 0; i < 8; ++i) {
                const p = picked[i];
                q.push(...(p ? [Math.min(1, p[0] / flight), p[1], p[2], 1] : [0, 0, 0, 0]));
            }
            picks = pack(q, 0);
            picks2 = pack(q, 16);
            // The place on the screen of the mark drawn on the counter, five meters away.
            const at = hud.mark(), far = 5, half = Math.tan(field * Math.PI / 360) * far;
            const f = target.minus(eye).normalized(), r = f.crossProduct(Qt.vector3d(0, 1, 0)).normalized(), u = r.crossProduct(f);
            const w = eye.plus(f.times(far)).plus(r.times((at.x - width / 2) * 2 * half / height)).plus(u.times((height / 2 - at.y) * 2 * half / height));
            purse = Qt.vector4d(w.x, w.y, w.z, at.z * 2 * half / height / 15);
        }
        lamps = [pack(l, 0), pack(l, 16), pack(l, 32)];
        poses = [pack(p, 0), pack(p, 16), pack(p, 32)];
    }
    // At the wheel there is only so much of it: no shot before the last is spent.
    function nitro() {
        if (!playing) return roar();
        if (rev >= 0.35) return;
/*T*/        if (tank < Race.SHOT) return board.empty();
        tank -= Race.SHOT;
/*t*/        roar();
        reminder.stop();
        if (records.value("nitro", "") === "") { records.setValue("nitro", 1); records.sync(); }
    }
    function roar() {
        rev = 1;
        rings = Qt.vector4d(0, 1.2, rings.z, rings.w);
    }

    ThemeColors { id: themed }
    Rectangle { anchors.fill: parent; color: themed.background }

    Pilot {
        id: pilot
        autoFire: scene.game > 0 ? 0 : 21
        patience: 7
        onFire: scene.nitro()
        onCycle: step => { if (scene.playing) return; scene.shot = (scene.shot + step + scene.shots.length) % scene.shots.length; scene.stay = 0; }
        onButton: scene.nitro()
    }
    // Only for who has never found the nitro, and not for long.
    Timer { id: reminder; interval: 8000 }
    Settings { id: records; location: StandardPaths.writableLocation(StandardPaths.GenericStateLocation) + "/omarchy-ambient/zonda-/*Q*/hh/*q*//*T*/tokyo/*t*/.conf" }
    Component.onDestruction: if (playing) keep()
    Connections {
        target: ambient.keys ?? null
        function onPressed(key) {
            if (key === "escape") scene.leave();
            else if (key === "space") scene.nitro();
        }
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) { scene.rings = Qt.vector4d(scene.rings.x, scene.rings.y, 0, 0.25 + strength * 0.5); }
    }
    Connections {
        target: ambient
        function onResumed(pause) { scene.unattended += pause; }
        function onTick(dt) {
            // Counted for days, a number for the shaders would come in steps.
            scene.time = (scene.time + dt) % 16384;
            scene.age = Math.min(9, scene.age + dt);
            scene.rev *= Math.exp(-dt * 0.9);
            if (scene.rev < 0.004) scene.rev = 0;
            scene.surge += (scene.rev - scene.surge) * (1 - Math.exp(-dt * 9));
            scene.beat += (ambient.audio.kick - scene.beat) * (1 - Math.exp(-dt * 14));
            // Left alone it changes the camera by itself.
            scene.stay = pilot.manual > 0.4 || scene.game > 0 ? 0 : scene.stay + dt;
            if (scene.stay > 16) { scene.stay = 0; scene.shot = (scene.shot + 1) % scene.shots.length; }
            scene.play(dt);
/*T*/            scene.race(dt);
/*t*/            scene.drive(dt);
            scene.walk(dt);
            scene.light();
            camera.position = scene.eye;
            camera.lookAt(scene.target);
        }
    }

/*V*/    // The bow: six colors of the theme without their grey, four and four of them, so that
    // each has the next one after it.
    readonly property var bows: Norse.bows([themed.red, themed.yellow, themed.green, themed.cyan, themed.accent, themed.magenta], themed.light)
    readonly property matrix4x4 bowA: Norse.columns(Qt.matrix4x4(), bows, 0)
    readonly property matrix4x4 bowB: Norse.columns(Qt.matrix4x4(), bows, 3)
/*v*/    component Lit: CustomMaterial {
/*D*/        property TextureInput dice: TextureInput { texture: thrown }
/*d*//*V*/        property matrix4x4 bowA: scene.bowA
        property matrix4x4 bowB: scene.bowB
/*v*/        shadingMode: CustomMaterial.Shaded
        property real time: scene.time
        property real light: themed.light
        property real wind: scene.wind
        property real rev: scene.rev
        property real kick: scene.beat
        property real bass: ambient.audio.bass
        property real mid: ambient.audio.mid
        property real treble: ambient.audio.treble
        property real nitro: scene.surge
        property vector4d here: scene.here
        property vector4d rise: scene.rise
        property vector4d waves: scene.waves
        property real turn: scene.turn
        // -1 for what is drawn upside down, as the wet road shows it.
        property real flip: 1
        property matrix4x4 spectrum: ambient.audio.spectrum
        property vector3d sun: scene.sun
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.accent
        property color hueB: themed.magenta
        property color hueC: themed.cyan
        property color hueD: themed.yellow
        property color hueE: themed.green
        property color hueF: themed.red
        vertexShader: "solid.vert"
    }
    component Shape: ProceduralMesh {
        property var shape
        positions: shape.positions
        normals: shape.normals
        uv0s: shape.uv0s ?? []
        uv1s: shape.uv1s ?? []
        indexes: shape.indexes
    }
    // Only the skin around its holes has a shader that can cut them: it makes the
    // GPU paint what lies behind, so the rest of the car has one that cannot.
    component Painted: Lit {
        property real rim: 0.26
        property matrix4x4 lamp0: scene.lamps[0]
        property matrix4x4 lamp1: scene.lamps[1]
        property matrix4x4 lamp2: scene.lamps[2]
        property matrix4x4 pose0: scene.poses[0]
        property matrix4x4 pose1: scene.poses[1]
        property matrix4x4 pose2: scene.poses[2]
        property TextureInput marks: TextureInput { texture: lettering }
        // Upside down in the wet it has no shadow to look for.
        shadingMode: flip < 0 ? CustomMaterial.Unshaded : CustomMaterial.Shaded
        fragmentShader: flip < 0 ? "part-wet.frag" : "part.frag"
        cullMode: Material.NoCulling
    }
    component Glow: Lit {
        shadingMode: CustomMaterial.Unshaded
        sourceBlend: CustomMaterial.One
        destinationBlend: CustomMaterial.OneMinusSrcAlpha
        depthDrawMode: Material.NeverDepthDraw
        cullMode: Material.NoCulling
    }
/*V*/    // What stands beside the bridge.
    component Norse_: Lit {
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling
        property TextureInput runes: TextureInput { texture: carving }
        property TextureInput outline: TextureInput { texture: sdf }
    }
/*v*//*T*/    // What stands by the road, and who drives on it.
    component Town: Lit {
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling
        property TextureInput words: TextureInput { texture: writing }
        property TextureInput exits: TextureInput { texture: ways }
        property TextureInput outline: TextureInput { texture: sdf }
        property TextureInput title: TextureInput { texture: name }
        property real rail: scene.rail
        property real beyond: 0
        sourceBlend: beyond ? CustomMaterial.One : CustomMaterial.NoBlend
        destinationBlend: beyond ? CustomMaterial.OneMinusSrcAlpha : CustomMaterial.NoBlend
        depthDrawMode: beyond ? Material.AlwaysDepthDraw : Material.OpaqueOnlyDepthDraw
    }
    component Racer: Lit {
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling
        property real game: scene.game
        property matrix4x4 castA: scene.cast[0]
        property matrix4x4 castA2: scene.cast[1]
        property matrix4x4 castB: scene.cast[2]
        property matrix4x4 castB2: scene.cast[3]
    }
/*t*/    component Asphalt: Lit {
/*T*/        property TextureInput words: TextureInput { texture: writing }
/*t*//*V*/        property TextureInput runes: TextureInput { texture: carving }
/*v*/        sourceBlend: CustomMaterial.SrcAlpha
        destinationBlend: CustomMaterial.OneMinusSrcAlpha
        depthDrawMode: Material.AlwaysDepthDraw
        cullMode: Material.NoCulling
        vertexShader: "road.vert"
        fragmentShader: "road.frag"
    }
    // The car but for its glass. The body moves on its springs, the wheels stay on the road.
    component Roadster: Node {
        id: car
        property real flip: 1
        eulerRotation.y: scene.yaw
        Node {
            y: Math.sin(scene.time * 71) * 0.0030 * (scene.rev + 0.35) + scene.beat * 0.014
            eulerRotation: Qt.vector3d(scene.roll, 0, scene.pitch)
            Model { geometry: hull; castsShadows: car.flip > 0; materials: Painted { flip: car.flip; vertexShader: "body.vert"; fragmentShader: car.flip < 0 ? "skin-wet.frag" : "skin.frag" } }
            Model { geometry: edges; castsShadows: car.flip > 0; materials: Painted { flip: car.flip; vertexShader: "body.vert"; fragmentShader: car.flip < 0 ? "body-wet.frag" : "body.frag" } }
            Model { geometry: fittings; castsShadows: car.flip > 0; materials: Painted { flip: car.flip } }
            // The steering wheel turns with the tyres. The wet road does not show it.
            Node {
                position: Qt.vector3d(0.700, 0.768, -0.31)
                eulerRotation.z: -22.9
                visible: car.flip > 0
                Model { eulerRotation.x: scene.held; geometry: helm; castsShadows: false; materials: Painted {} }
            }
        }
        Repeater3D {
            model: [[1.365, 0.868, 0.335, 1], [1.365, -0.868, 0.335, -1], [-1.365, 0.838, 0.355, 1], [-1.365, -0.838, 0.355, -1]]
            Node {
                id: wheel
                required property var modelData
                readonly property real r: modelData[2]
                position: Qt.vector3d(modelData[0], r, modelData[1])
                eulerRotation.y: (modelData[3] < 0 ? 180 : 0) + (modelData[0] > 0 ? scene.steer : 0)
                Model {
                    eulerRotation.z: scene.spin * -wheel.modelData[3]
                    geometry: wheel.modelData[0] > 0 ? front : rear
                    castsShadows: car.flip > 0
                    materials: Painted { flip: car.flip; rim: wheel.r - 0.052 }
                }
            }
        }
    }

    GovernedView {
        id: view
        // The first frames have no meshes yet.
        opacity: Math.max(0, Math.min(1, (scene.age - 0.15) / 0.3))
        readonly property var skins: ambient.kept("skins", () => Car.skins())
        Shape { id: hull; shape: view.skins.whole }
        Shape { id: edges; shape: view.skins.cut }
        Shape { id: fittings; shape: ambient.kept("parts", () => Car.parts()) }
        Shape { id: helm; shape: ambient.kept("helm", () => Car.helm()) }
        Shape { id: beside; shape: ambient.kept("road-near", () => Track.road(true)) }
        Shape { id: ahead; shape: ambient.kept("road-far", () => Track.road(false)) }
        Shape { id: front; shape: ambient.kept("wheel-front", () => Car.wheel(0.335, 0.255, 0.02)) }
        Shape { id: rear; shape: ambient.kept("wheel-rear", () => Car.wheel(0.355, 0.335, 0.10)) }

        environment: Lens { colors: themed; quality: view.quality; glow: 0.88 + 0.10 * scene.beat; vignetteStrength: 26; vignetteRadius: 0.36 }

        // What is written on the car.
        Texture {
            id: lettering
            sourceItem: Text {
                width: 512
                height: 128
                text: "Zonda HH"
                color: "white"
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                fontSizeMode: Text.Fit
                font { pixelSize: 104; italic: true; family: "cursive" }
            }
        }

/*D*/        LogoSdf { id: sdf }
        // Numbers at random for the noise in the shaders: each place holds its own and
        // those of the next ones, across, up and both.
        Texture {
            id: thrown
            minFilter: Texture.Nearest
            magFilter: Texture.Nearest
            mipFilter: Texture.None
            textureData: ProceduralTextureData {
                format: ProceduralTextureData.RGBA8
                width: 64
                height: 64
                textureData: Track.dice(64)
            }
        }
/*d*//*V*/        // The runes, cut once: 35 of them in a row that has no end.
        Texture {
            id: carving
            tilingModeHorizontal: Texture.Repeat
            tilingModeVertical: Texture.ClampToEdge
            sourceItem: Item {
                id: row
                readonly property real high: 72
                width: 35 * 56
                height: high + 8
                Repeater {
                    model: Norse.strokes()
                    Rectangle {
                        required property var modelData
                        readonly property real dx: (modelData[2] - modelData[0]) * 56
                        readonly property real dy: (modelData[1] - modelData[3]) * row.high
                        x: modelData[0] * 56 - 4
                        y: 4 + (1 - modelData[1]) * row.high - 4
                        width: Math.hypot(dx, dy) + 8
                        height: 8
                        radius: 3
                        antialiasing: true
                        transformOrigin: Item.TopLeft
                        transform: Rotation { origin.x: 4; origin.y: 4; angle: Math.atan2(dy, dx) * 180 / Math.PI }
                    }
                }
            }
        }

/*v*//*T*/        LogoSdf { id: name; mark: "wordmark" }
        // What the signs say, sixteen words from top to bottom, and the ways off the expressway:
        // see letters.sh.
        Texture { id: writing; source: "words.png"; generateMipmaps: true; mipFilter: Texture.Linear; tilingModeHorizontal: Texture.ClampToEdge; tilingModeVertical: Texture.ClampToEdge }
        Texture { id: ways; source: "exits.png"; generateMipmaps: true; mipFilter: Texture.Linear; tilingModeHorizontal: Texture.ClampToEdge; tilingModeVertical: Texture.ClampToEdge }

/*t*/        PerspectiveCamera {
            id: camera
            fieldOfView: scene.field
            clipNear: 0.1
            clipFar: 420
        }
        DirectionalLight {
            rotation: Quaternion.lookAt(scene.sun.times(10), Qt.vector3d(0, 0, 0))
            castsShadow: true
            shadowMapQuality: [Light.ShadowMapQualityMedium, Light.ShadowMapQualityHigh, Light.ShadowMapQualityVeryHigh][view.quality]
            shadowMapFar: 14
            shadowBias: 0.03
            shadowFactor: 100
            softShadowQuality: view.quality > 1 ? Light.PCF8 : Light.PCF4
            pcfFactor: 0.03
        }

        // The sky, the hills, the city and the sea, on one sphere around the eye.
        Model {
            source: "#Sphere"
            castsShadows: false
            depthBias: 1e6
            materials: Lit {
                shadingMode: CustomMaterial.Unshaded
                cullMode: Material.NoCulling
                depthDrawMode: Material.NeverDepthDraw
                property vector2d gone: scene.gone
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }
        Model {
            geometry: Shape { shape: ambient.kept("walls", () => Track.walls()) }
            castsShadows: false
            materials: Lit { shadingMode: CustomMaterial.Unshaded; cullMode: Material.NoCulling; property real curve: scene.swing[2]; vertexShader: "road.vert"; fragmentShader: "wall.frag" }
        }
/*Q*/        // The marks the road goes through, whole: what is under it shows through the wet.
        Model {
            geometry: LogoGeometry { plain: true; depth: 0.5 }
            castsShadows: false
            instancing: Copies { instanceCount: 33 }
            materials: Lit { shadingMode: CustomMaterial.Unshaded; property TextureInput outline: TextureInput { texture: LogoSdf {} } vertexShader: "gate.vert"; fragmentShader: "gate.frag" }
        }

/*q*//*V*/        Model { geometry: Shape { shape: ambient.kept("blades", () => Norse.roll(20, 40)) } castsShadows: false; instancing: Copies { instanceCount: 14 } materials: Norse_ { vertexShader: "pylon.vert"; fragmentShader: "pylon.frag" } }
        Model { geometry: Shape { shape: ambient.kept("slabs", () => Norse.slab()) } castsShadows: false; instancing: Copies { instanceCount: 12 } materials: Norse_ { vertexShader: "slab.vert"; fragmentShader: "slab.frag" } }
        Model { geometry: Shape { shape: ambient.kept("stays", () => Norse.stays()) } castsShadows: false; instancing: Copies { instanceCount: 14 } materials: Glow { vertexShader: "cable.vert"; fragmentShader: "cable.frag" } }

/*v*//*T*/        Model { geometry: Shape { shape: ambient.kept("house", () => Tokyo.house()) } castsShadows: false; instancing: Copies { instanceCount: 100 } materials: Town { vertexShader: "city.vert"; fragmentShader: "city.frag" } }
        Model { geometry: Shape { shape: ambient.kept("house", () => Tokyo.house()) } castsShadows: false; depthBias: 5e4; instancing: Copies { instanceCount: 100 } materials: Town { beyond: 1; vertexShader: "city.vert"; fragmentShader: "city.frag" } }
        Model { geometry: Shape { shape: ambient.kept("house", () => Tokyo.house()) } castsShadows: false; instancing: Copies { instanceCount: 96 } materials: Town { vertexShader: "sign.vert"; fragmentShader: "sign.frag" } }
        Model { geometry: Shape { shape: ambient.kept("house", () => Tokyo.house()) } castsShadows: false; instancing: Copies { instanceCount: 17 } materials: Town { vertexShader: "bill.vert"; fragmentShader: "bill.frag" } }
        Model { geometry: Shape { shape: ambient.kept("house", () => Tokyo.house()) } castsShadows: false; depthBias: 5e4; instancing: Copies { instanceCount: 17 } materials: Town { beyond: 1; vertexShader: "bill.vert"; fragmentShader: "bill.frag" } }
        Model { geometry: Shape { shape: ambient.kept("house", () => Tokyo.house()) } castsShadows: false; instancing: Copies { instanceCount: 33 } materials: Town { vertexShader: "post.vert"; fragmentShader: "beam.frag" } }
        Model { geometry: Shape { shape: ambient.kept("beam", () => Track.wide(Track.strips([[-13.6, 4.5], [-13.6, 5.2], [-11.6, 5.2], [-11.6, 4.5], [-13.6, 4.5]], Track.steps()))) } castsShadows: false; materials: Town { vertexShader: "road.vert"; fragmentShader: "beam.frag" } }
        Model { visible: Math.abs(scene.rail) < 440; geometry: Shape { shape: ambient.kept("train", () => Tokyo.train()) } castsShadows: false; depthBias: 5e4; materials: Town { beyond: 1; vertexShader: "train.vert"; fragmentShader: "train.frag" } }
        Model { geometry: Shape { shape: ambient.kept("torii", () => Tokyo.torii()) } castsShadows: false; instancing: Copies { instanceCount: 5 } materials: Town { vertexShader: "torii.vert"; fragmentShader: "torii.frag" } }
        Model { geometry: Shape { shape: ambient.kept("torii", () => Tokyo.torii()) } castsShadows: false; depthBias: 5e4; instancing: Copies { instanceCount: 5 } materials: Town { beyond: 1; vertexShader: "torii.vert"; fragmentShader: "torii.frag" } }
        Model { geometry: Shape { shape: ambient.kept("gantry", () => Tokyo.gantry()) } castsShadows: false; instancing: Copies { instanceCount: 3 } materials: Town { vertexShader: "gantry.vert"; fragmentShader: "gantry.frag" } }
        Model { geometry: Shape { shape: ambient.kept("gantry", () => Tokyo.gantry()) } castsShadows: false; depthBias: 5e4; instancing: Copies { instanceCount: 3 } materials: Town { beyond: 1; vertexShader: "gantry.vert"; fragmentShader: "gantry.frag" } }
        Model { geometry: Shape { shape: ambient.kept("tower", () => Tokyo.tower()) } castsShadows: false; materials: Glow { vertexShader: "tower.vert"; fragmentShader: "tower.frag" } }

        // The others and the line, only while someone plays.
        Model { visible: scene.game > 0; geometry: Shape { shape: ambient.kept("rival", () => Tokyo.rival()) } castsShadows: false; instancing: Copies { instanceCount: 14 } materials: Racer { vertexShader: "rival.vert"; fragmentShader: "rival.frag" } }
        Model { visible: scene.game > 0; geometry: Shape { shape: ambient.kept("under", () => Tokyo.flat()) } castsShadows: false; instancing: Copies { instanceCount: 7 } materials: Racer { sourceBlend: CustomMaterial.One; destinationBlend: CustomMaterial.OneMinusSrcAlpha; depthDrawMode: Material.NeverDepthDraw; vertexShader: "under.vert"; fragmentShader: "under.frag" } }
        Model { visible: scene.game > 0 && scene.finish - scene.driven < 300; geometry: Shape { shape: ambient.kept("line", () => Tokyo.line()) } castsShadows: false; materials: Glow { property real goal: scene.finish - scene.driven; vertexShader: "line.vert"; fragmentShader: "line.frag" } }

/*t*/        // The marks to pick up, and what the wet shows of them.
        Model {
            visible: scene.game > 0
            geometry: LogoGeometry { plain: true; depth: 2.2 }
            castsShadows: false
            instancing: Copies { instanceCount: 64 }
            materials: Lit {
                shadingMode: CustomMaterial.Unshaded
                cullMode: Material.NoCulling
                property real game: scene.game
                property real taken: scene.taken
                property matrix4x4 picks: scene.picks
                property matrix4x4 picks2: scene.picks2
                property vector4d purse: scene.purse
                property TextureInput outline: TextureInput { texture: LogoSdf {} }
                vertexShader: "coin.vert"
                fragmentShader: "coin.frag"
            }
        }

        // Below the road, upside down: what its water mirrors.
        Roadster { scale: Qt.vector3d(1, -1, 1); flip: -1 }
        // Under that, the sky the road mirrors.
        Repeater3D {
            model: 2
            Model {
                required property int index
                geometry: index ? ahead : beside
                castsShadows: false
                depthBias: 1e5
                materials: Lit { shadingMode: CustomMaterial.Unshaded; cullMode: Material.NoCulling; property vector2d gone: scene.gone; vertexShader: "wet.vert"; fragmentShader: "wet.frag" }
            }
        }
        // The road lies over that, and lets it through where it is wet. Only the piece
        // by the car looks for its shadow.
        Model {
            geometry: beside
            castsShadows: false
            depthBias: 2000
            materials: Asphalt {}
        }
        Model {
            geometry: ahead
            castsShadows: false
            depthBias: 2000
            materials: Asphalt { shadingMode: CustomMaterial.Unshaded; fragmentShader: "far.frag" }
        }

        Roadster {}
        Node {
            eulerRotation.y: scene.yaw
            Node {
                eulerRotation: Qt.vector3d(scene.roll, 0, scene.pitch)
                Repeater3D {
                    model: [[-1, -1], [1, -1], [-1, 1], [1, 1]]
                    Model {
                        required property var modelData
                        source: "#Sphere"
                        visible: scene.rev > 0.05
                        castsShadows: false
                        position: Qt.vector3d(-2.085, 0.608 + modelData[1] * 0.0475, modelData[0] * 0.0475)
                        materials: Lit { shadingMode: CustomMaterial.Unshaded; sourceBlend: CustomMaterial.One; destinationBlend: CustomMaterial.One; depthDrawMode: Material.NeverDepthDraw; vertexShader: "flame.vert"; fragmentShader: "flame.frag" }
                    }
                }
                Model {
                    geometry: Shape { shape: ambient.kept("glass", () => Car.glass()) }
                    castsShadows: false
                    materials: Glow { vertexShader: "glass.vert"; fragmentShader: "glass.frag" }
                }
            }
        }

/*V*/        Model {
            geometry: Shape { shape: ambient.kept("curtains", () => Norse.curtains()) }
            castsShadows: false
            materials: Glow { vertexShader: "curtain.vert"; fragmentShader: "curtain.frag" }
        }
/*v*/        Model {
            geometry: Shape { shape: ambient.kept("trails", () => Track.trails()) }
            castsShadows: false
            materials: Glow { property matrix4x4 past: scene.past; vertexShader: "trail.vert"; fragmentShader: "trail.frag" }
        }
        Model {
            source: "#Rectangle"
            castsShadows: false
            instancing: Copies { instanceCount: [60, 120, 200][view.quality] }
            materials: Glow { property real passed: scene.passed; vertexShader: "dash.vert"; fragmentShader: "dash.frag" }
        }
    }

    Hud {
        id: hud
        anchors.fill: parent
        colors: themed
        speed: scene.speed * 3.6
        distance: scene.driven
        best: scene.best
        mostMarks: scene.mostMarks
        beat: scene.beat
        time: scene.time
        marks: scene.marks
        nitro: scene.surge
        shown: scene.game
        hint: reminder.running ? 0.9 : 0
/*T*/        // Over the tank of the board.
        low: 186
/*t*/        Behavior on hint { NumberAnimation { duration: 500 } }
    }
/*T*/    Board {
        id: board
        anchors.fill: parent
        colors: themed
        shown: scene.game
        place: scene.position
        lap: scene.lap
        wins: scene.wins
        remaining: Math.max(0, scene.finish - scene.driven)
        length_: Race.LAP
        tank: scene.tank
        shot: Race.SHOT
        wake: scene.wake
        nitro: scene.surge
        time: scene.time
    }
/*t*/}
