import QtQuick
import QtQuick3D
import Omarchy.Ambient

// A creature of four dimensions. Only a slice of it fits in our space, so as it turns it
// changes its shape, as a cut through an apple does when the knife moves. It is cut open
// here too, so its heart can be seen, which is the mark. The theme decides which creature it is,
// what it is made of and the place it is in; when it changes, one leaves through the
// fourth dimension, smaller and smaller, while the next arrives. The pointer turns it in
// the planes where we can not look, a click sends a pulse through it, a right click or
// LB/RB bring the next one, the wheel or triggers turn it faster. Music lights its layers.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals.
    readonly property real loop: 2000 * Math.PI

    property var angles: [0.3, 0.9, 0.2, 0.5]
    property real pace: 1
    property real wave: 100
    property int step: 0
    property real alone: 0
    property real steerX: 0
    property real steerY: 0
    property real punch: 0

    property int now: 0
    property var kinds: [null, null]
    property matrix4x4 turn
    property vector3d heartX: Qt.vector3d(1, 0, 0)
    property vector3d heartY: Qt.vector3d(0, 1, 0)
    property vector4d cut: Qt.vector4d(0, 0, 1, 9)

    function ease(from, to, dt, pace) { return from + (to - from) * (1 - Math.exp(-dt * pace)); }
    function kind(palette, step) {
        const s = palette.seed;
        return {
            creature: (palette.pick(6) + step) % 6,
            stuff: (Math.floor(s * 24) + step) % 4,
            place: (Math.floor(s * 219) + step * 3) % 4,
            first: (Math.floor(s * 273) + step) % 6
        };
    }
    function settle() { const next = kinds.slice(); next[now] = kind(shift.after, step); kinds = next; }
    Component.onCompleted: { shift.start(); settle(); }

    // A turn in the plane of two of the four axes, after m.
    function turned(m, i, j, angle) {
        const c = Math.cos(angle), s = Math.sin(angle), out = m.map(row => row.slice());
        for (let k = 0; k < 4; ++k) { out[i][k] = c * m[i][k] - s * m[j][k]; out[j][k] = s * m[i][k] + c * m[j][k]; }
        return out;
    }

    ThemeColors { id: themed }
    ThemeShift {
        id: shift
        seconds: 4
        onShifted: { scene.now = 1 - scene.now; scene.settle(); scene.alone = 0; }
    }
    Pilot {
        id: pilot
        autoFire: 19
        onFire: { scene.wave = 0; scene.punch = 1; }
        onCycle: step => { if (!shift.moving) { scene.step += step > 0 ? 1 : 23; shift.again(); } }
        onButton: { if (!shift.moving) { scene.step += 1; shift.again(); } }
    }
    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.wave = Math.min(100, scene.wave + dt);
            scene.punch = scene.ease(scene.punch, 0, dt, 1.6);
            scene.alone += dt;
            if (scene.alone > 60 && !shift.moving && pilot.manual < 0.1) { scene.step += 1; shift.again(); }
            scene.pace = scene.ease(scene.pace, 1 + 4 * Math.max(0, pilot.boost) + 0.9 * Math.min(0, pilot.boost) + 1.0 * ambient.audio.energy + 3 * scene.punch, dt, 2);
            scene.steerX = scene.ease(scene.steerX, pilot.steerX, dt, 2.5);
            scene.steerY = scene.ease(scene.steerY, pilot.steerY, dt, 2.5);
            const rates = [0.21, 0.13, 0.17, 0.09], whole = 2 * Math.PI, a = scene.angles.map((v, i) => (v + dt * scene.pace * rates[i]) % whole);
            scene.angles = a;
            let m = [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]];
            m = scene.turned(m, 0, 2, a[0] + scene.steerX * 0.6);
            m = scene.turned(m, 1, 2, a[3] - scene.steerY * 0.5);
            m = scene.turned(m, 0, 3, a[1] + scene.steerX * 0.9);
            m = scene.turned(m, 1, 3, a[2] + scene.steerY * 0.9);
            scene.turn = Qt.matrix4x4(...m[0], ...m[1], ...m[2], ...m[3]);
            const swing = 0.42 * Math.sin(scene.time * 0.31) + scene.steerX * 0.4, nod = 0.25 * Math.sin(scene.time * 0.23);
            scene.heartX = Qt.vector3d(Math.cos(swing), 0, -Math.sin(swing));
            scene.heartY = Qt.vector3d(Math.sin(swing) * Math.sin(nod), Math.cos(nod), Math.cos(swing) * Math.sin(nod));
            // The knife: mostly facing us, coming and going, and now and then out of it altogether.
            const t = scene.time, yaw = 0.55 * Math.sin(t * 0.19), pitch = 0.42 * Math.sin(t * 0.151 + 1);
            const n = Qt.vector3d(Math.sin(yaw) * Math.cos(pitch), Math.sin(pitch), Math.cos(yaw) * Math.cos(pitch));
            scene.cut = Qt.vector4d(n.x, n.y, n.z, 0.55 + 0.45 * Math.sin(t * 0.27 - 1.2) + 0.10 * ambient.audio.kick);
        }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: 0; glow: 0.7; adjustmentSaturation: 1.10; adjustmentContrast: 1.04; vignetteEnabled: false }
        PerspectiveCamera { z: 100 }
        Repeater3D {
            model: 2
            Model {
                id: sheet
                required property int index
                readonly property bool fresh: scene.now === index
                readonly property var palette: fresh ? shift.after : shift.before
                readonly property var kind: scene.kinds[index]
                // How far along its own part of the passage: out of our space at 1.
                readonly property real gone: !shift.moving ? 0 : fresh ? Math.max(0, 1 - (shift.progress - 0.35) / 0.65) : Math.min(1, shift.progress / 0.62)
                visible: kind !== null && (fresh || shift.moving)
                source: "#Rectangle"
                instancing: Copies { instanceCount: 1 }
                materials: CustomMaterial {
                    shadingMode: CustomMaterial.Unshaded
                    cullMode: Material.NoCulling
                    depthDrawMode: Material.NeverDepthDraw
                    property real time: scene.time
                    property real aspect: scene.width / Math.max(1, scene.height)
                    property real grain: 2 / Math.max(1, view.explicitTextureHeight > 0 ? view.explicitTextureHeight : scene.height)
                    property real reach: Math.hypot(aspect, 1)
                    property matrix4x4 spectrum: ambient.audio.spectrum
                    property real quiet: ambient.audio.playing || ambient.audio.level > 0 || ambient.audio.kick > 0 ? 0 : 1
                    property real kick: ambient.audio.kick
                    property matrix4x4 turn: scene.turn
                    property vector4d cut: scene.cut
                    property vector2d sway: Qt.vector2d(0.10 * Math.sin(scene.time * 0.11), 0.05 * Math.sin(scene.time * 0.17))
                    property real dolly: 3.0 + 0.25 * Math.sin(scene.time * 0.13) - 0.12 * scene.punch
                    property real wave: scene.wave
                    property real moving: shift.moving ? 1 : 0
                    property real side_: sheet.fresh ? 1 : 0
                    property real front: { const x = Math.min(1, Math.max(0, (shift.progress - 0.22) / 0.5)); return x * x * (1.6 - 0.6 * x); }
                    property real slide: (sheet.fresh ? -1.25 : 1.25) * sheet.gone * sheet.gone * (3 - 2 * sheet.gone)
                    property real alive: sheet.gone < 1 ? 1 - sheet.gone : 0
                    property real creature: sheet.kind?.creature ?? 0
                    property vector3d heartX: scene.heartX
                    property vector3d heartY: scene.heartY
                    property real bass: ambient.audio.bass
                    property TextureInput outline: TextureInput { texture: LogoSdf {} }
                    property real stuff: sheet.kind?.stuff ?? 0
                    property real place: sheet.kind?.place ?? 0
                    property real first: sheet.kind?.first ?? 0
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
                    fragmentShader: "slice.frag"
                }
            }
        }
    }
}
