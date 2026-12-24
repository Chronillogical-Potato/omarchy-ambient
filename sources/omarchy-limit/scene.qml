import QtQuick
import QtQuick3D
import Omarchy.Ambient

// A window onto the hyperbolic plane, where there is more room than here: the same tile
// fits without end before the edge is reached, and beyond the edge there is another plane.
// Every tile has the mark in it, and some are open and show the plane below. The theme
// decides how many sides a tile has, what the plane looks like from here and what it is
// made of; when it changes, every tile shrinks to nothing and uncovers the new ones. The
// pointer leans the whole plane, a click sends a wave over it, a right click or LB/RB lay
// other tiles, the wheel or triggers go faster. Music lights the tiles.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals.
    readonly property real loop: 2000 * Math.PI

    property real stroll: 0
    property real pace: 1
    property real wave: 100
    property int step: 0
    property real alone: 0

    property int now: 0
    property var kinds: [null, null]
    property vector4d view_
    property vector4d below
    property vector2d lean: Qt.vector2d(0, 0)

    function ease(from, to, dt, pace) { return from + (to - from) * (1 - Math.exp(-dt * pace)); }
    // What a theme lays: sides of a tile and how many meet at a corner, the shape of the plane, the stuff.
    function kind(palette, step) {
        const s = palette.seed, k = (palette.pick(6) + step) % 6, tile = [[4, 5], [6, 4], [8, 3], [5, 4], [4, 6], [7, 3]][k];
        const sides = tile[0], inner = Math.acosh(Math.cos(Math.PI / tile[1]) / Math.sin(Math.PI / sides));
        // The ways its sides face, two to a vector, and the turns half as far back: see facing() in plane.frag.
        const pairs = back => [0, 2, 4, 6].map(j => {
            const a = [j, j + 1].map(i => i < sides ? (i <= sides / 2 ? i : i - sides) * 2 * Math.PI / sides * back : 0);
            return Qt.vector4d(Math.cos(a[0]), Math.sin(a[0]), Math.cos(a[1]), Math.sin(a[1]));
        });
        return {
            sides: sides,
            inner: inner,
            tile: Qt.vector4d(Math.tanh(inner), Math.cosh(inner), Math.sinh(inner), Math.tanh(inner * 0.5)),
            facing: pairs(1),
            half_: pairs(-0.5),
            style: (Math.floor(s * 24) + step) % 4,
            model: (Math.floor(s * 96) + step * 3) % 4,
            first: (Math.floor(s * 997) + step) % 6
        };
    }
    function settle() { const next = kinds.slice(); next[now] = kind(shift.after, step); kinds = next; }
    Component.onCompleted: { shift.start(); settle(); }

    // Motions of the plane: a turn, and a way of some length in some direction.
    function after(f, g) {
        const m = (a, b, c, d) => [a * c - b * d, a * d + b * c];
        const p = m(f[0], f[1], g[0], g[1]), q = m(f[2], f[3], g[2], -g[3]), r = m(f[0], f[1], g[2], g[3]), s = m(f[2], f[3], g[0], -g[1]);
        return [p[0] + q[0], p[1] + q[1], r[0] + s[0], r[1] + s[1]];
    }
    function way(length, angle) { const s = Math.sinh(length / 2); return [Math.cosh(length / 2), 0, s * Math.cos(angle), s * Math.sin(angle)]; }
    function turn(angle) { return [Math.cos(angle / 2), Math.sin(angle / 2), 0, 0]; }

    ThemeColors { id: themed }
    ThemeShift {
        id: shift
        seconds: 3.6
        onShifted: { scene.now = 1 - scene.now; scene.settle(); scene.alone = 0; }
    }
    Pilot {
        id: pilot
        autoFire: 21
        onFire: scene.wave = 0
        onCycle: step => { if (!shift.moving) { scene.step += step > 0 ? 1 : 23; shift.again(); } }
        onButton: { if (!shift.moving) { scene.step += 1; shift.again(); } }
    }
    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.wave = Math.min(100, scene.wave + dt);
            scene.alone += dt;
            if (scene.alone > 60 && !shift.moving && pilot.manual < 0.1) { scene.step += 1; shift.again(); }
            scene.pace = scene.ease(scene.pace, 1 + 3.5 * Math.max(0, pilot.boost) + 0.9 * Math.min(0, pilot.boost) + 0.8 * ambient.audio.energy, dt, 1.4);
            scene.stroll = (scene.stroll + dt * scene.pace * 0.085) % (40 * Math.PI);
            // A walk that comes back: far out one looks at other tiles, but never so far that numbers run out.
            const t = scene.stroll, far = 1.7 + 1.1 * Math.sin(t * 0.7), to = t * 0.9 + 0.7 * Math.sin(t * 0.5);
            const here = scene.after(scene.way(far, to), scene.after(scene.turn(0.35 * t), scene.way(0.7 * Math.hypot(pilot.steerX, pilot.steerY), Math.atan2(pilot.steerY, pilot.steerX))));
            scene.view_ = Qt.vector4d(here[0], here[1], here[2], here[3]);
            const deep = scene.after(scene.way(far * 0.6, to + 1), scene.after(scene.turn(0.35 * t + 0.5), scene.way(0.35 * Math.hypot(pilot.steerX, pilot.steerY), Math.atan2(pilot.steerY, pilot.steerX))));
            scene.below = Qt.vector4d(deep[0], deep[1], deep[2], deep[3]);
            scene.lean = Qt.vector2d(scene.ease(scene.lean.x, pilot.steerX + 0.6 * Math.sin(scene.time * 0.21) * (1 - pilot.manual), dt, 3), scene.ease(scene.lean.y, pilot.steerY + 0.6 * Math.cos(scene.time * 0.17) * (1 - pilot.manual), dt, 3));
        }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: 0; glow: 0.75; adjustmentSaturation: 1.12; adjustmentContrast: 1.04; vignetteEnabled: false }
        PerspectiveCamera { z: 100 }
        Repeater3D {
            model: 2
            Model {
                id: sheet
                required property int index
                readonly property bool fresh: scene.now === index
                readonly property var palette: fresh ? shift.after : shift.before
                readonly property var kind: scene.kinds[index]
                visible: kind !== null && (fresh || shift.moving)
                source: "#Rectangle"
                // The one that goes lies on the one that comes.
                depthBias: fresh ? 1e5 : -1e5
                instancing: Copies { instanceCount: 1 }
                materials: CustomMaterial {
                    shadingMode: CustomMaterial.Unshaded
                    cullMode: Material.NoCulling
                    depthDrawMode: Material.NeverDepthDraw
                    // The one that comes covers all of it.
                    sourceBlend: sheet.fresh ? CustomMaterial.NoBlend : CustomMaterial.SrcAlpha
                    destinationBlend: sheet.fresh ? CustomMaterial.NoBlend : CustomMaterial.OneMinusSrcAlpha
                    property real time: scene.time
                    property real aspect: scene.width / Math.max(1, scene.height)
                    property real grain: 2 / Math.max(1, view.explicitTextureHeight > 0 ? view.explicitTextureHeight : scene.height)
                    property real reach: Math.hypot(aspect, 1)
                    property matrix4x4 spectrum: ambient.audio.spectrum
                    property real quiet: ambient.audio.playing || ambient.audio.level > 0 || ambient.audio.kick > 0 ? 0 : 1
                    property real kick: ambient.audio.kick
                    property real bass: ambient.audio.bass
                    property vector4d view: scene.view_
                    property vector4d below: scene.below
                    property vector2d lean: scene.lean
                    property real wave: scene.wave
                    property real leaving: sheet.fresh ? -1 : shift.progress
                    property real sides: sheet.kind?.sides ?? 4
                    property real inner: sheet.kind?.inner ?? 1
                    property vector4d tile: sheet.kind?.tile ?? Qt.vector4d(1, 1, 1, 1)
                    property vector4d side01: sheet.kind?.facing[0] ?? Qt.vector4d(1, 0, 1, 0)
                    property vector4d side23: sheet.kind?.facing[1] ?? Qt.vector4d(1, 0, 1, 0)
                    property vector4d side45: sheet.kind?.facing[2] ?? Qt.vector4d(1, 0, 1, 0)
                    property vector4d side67: sheet.kind?.facing[3] ?? Qt.vector4d(1, 0, 1, 0)
                    property vector4d half01: sheet.kind?.half_[0] ?? Qt.vector4d(1, 0, 1, 0)
                    property vector4d half23: sheet.kind?.half_[1] ?? Qt.vector4d(1, 0, 1, 0)
                    property vector4d half45: sheet.kind?.half_[2] ?? Qt.vector4d(1, 0, 1, 0)
                    property vector4d half67: sheet.kind?.half_[3] ?? Qt.vector4d(1, 0, 1, 0)
                    property real style: sheet.kind?.style ?? 0
                    property real model: sheet.kind?.model ?? 0
                    property real first: sheet.kind?.first ?? 0
                    property real fan: 1.5
                    property real light: sheet.palette.light
                    property color sky: sheet.palette.background
                    property color ink: sheet.palette.foreground
                    property color hueR: sheet.palette.red
                    property color hueY: sheet.palette.yellow
                    property color hueG: sheet.palette.green
                    property color hueC: sheet.palette.cyan
                    property color hueB: sheet.palette.blue
                    property color hueM: sheet.palette.magenta
                    property TextureInput mask: TextureInput { texture: LogoMask {} }
                    vertexShader: "plane.vert"
                    fragmentShader: "plane.frag"
                }
            }
        }
    }
}
