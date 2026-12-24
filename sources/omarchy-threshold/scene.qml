import QtQuick
import QtQuick3D
import Omarchy.Ambient

// A flight through doors, without end. Every door is the mark and opens on another world,
// with its own up, its own colors and its own stuff, and every world has doors on its walls,
// its floor and its ceiling. They are not next to each other anywhere: each door leads to a
// world of its own, so there is more in here than would fit. The theme decides what worlds
// there are; when it changes the new ones come from the far end, faster and faster. The
// pointer looks around, a click sends a pulse ahead, a right click or LB/RB build other
// worlds, the wheel or triggers change the speed. Music lights the doors and the walls.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals.
    readonly property real loop: 2000 * Math.PI

    property real pace: 1
    property real wave: 100
    property int step: 0
    property real alone: 0
    property real steerX: 0
    property real steerY: 0

    property int now: 0
    property var kinds: [null, null]

    // The world we are in, the side we leave it by, and how far through it we are, 0..1.
    property int world: 7919
    property int exit: 1
    property real through: 0.15
    property vector3d eye
    property vector3d sideways
    property vector3d up
    property vector3d ahead

    function ease(from, to, dt, pace) { return from + (to - from) * (1 - Math.exp(-dt * pace)); }
    function kind(palette, step) {
        const s = palette.seed;
        return { stuff: (palette.pick(6) + step) % 6, first: (Math.floor(s * 273) + step) % 6 };
    }
    function settle() { const next = kinds.slice(); next[now] = kind(shift.after, step); kinds = next; }
    Component.onCompleted: { shift.start(); settle(); exit = leave(world); look(0); }

    // The same numbers doors.frag gives.
    function scramble(x) { x >>>= 0; x ^= x >>> 16; x = Math.imul(x, 0x7feb352d); x ^= x >>> 15; x = Math.imul(x, 0x846ca68b); return (x ^ (x >>> 16)) >>> 0; }
    function behind(id, face) { return scramble(id * 6 + face + 0x3c6ef372) >>> 8; }
    function door(id, face) { return face === 0 || (scramble(id * 6 + face + 0x1b873593) & 3) !== 0; }
    // Mostly around a corner: that is where there is something to see.
    function leave(id) {
        const wish = scramble(id + 0x51ed27) % 6;
        for (let i = 0; i < 5; ++i) { const face = (wish + i) % 5; if ((face > 0 || wish === 0) && door(id, face)) return face; }
        return 0;
    }
    readonly property var sides: [Qt.vector3d(0, 0, 1), Qt.vector3d(1, 0, 0), Qt.vector3d(-1, 0, 0), Qt.vector3d(0, 1, 0), Qt.vector3d(0, -1, 0)]

    function look(dt) {
        const z = Qt.vector3d(0, 0, 1), n = sides[exit], turns = exit !== 0;
        // Around a corner in a quarter of a circle, or straight.
        const a = through * Math.PI / 2, along = (v, w, x, y) => v.times(x).plus(w.times(y));
        eye = turns ? n.minus(z).plus(along(n, z, -Math.cos(a), Math.sin(a))) : Qt.vector3d(0, 0, 2 * through - 1);
        const bend = turns ? a : 0, f = along(z, n, Math.cos(bend), Math.sin(bend));
        const turned = v => { const p = v.dotProduct(n), rest = v.minus(n.times(p)); return turns ? rest.plus(along(n, z, p * Math.cos(bend), -p * Math.sin(bend))) : v; };
        let r = turned(Qt.vector3d(1, 0, 0)), u = turned(Qt.vector3d(0, 1, 0));
        const yaw = steerX * 0.75 + 0.10 * Math.sin(time * 0.31), pitch = steerY * 0.60 + 0.08 * Math.sin(time * 0.23), roll = 0.35 * Math.sin(time * 0.11);
        let g = along(f, r, Math.cos(yaw), Math.sin(yaw)); r = along(r, f, Math.cos(yaw), -Math.sin(yaw));
        const g2 = along(g, u, Math.cos(pitch), Math.sin(pitch)); u = along(u, g, Math.cos(pitch), -Math.sin(pitch));
        sideways = along(r, u, Math.cos(roll), Math.sin(roll)); up = along(u, r, Math.cos(roll), -Math.sin(roll)); ahead = g2;
    }

    ThemeColors { id: themed }
    ThemeShift {
        id: shift
        seconds: 4
        onShifted: { scene.now = 1 - scene.now; scene.settle(); scene.alone = 0; }
    }
    Pilot {
        id: pilot
        autoFire: 17
        onFire: scene.wave = 0
        onCycle: step => { if (!shift.moving) { scene.step += step > 0 ? 1 : 5; shift.again(); } }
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
            const rush = shift.moving ? Math.sin(Math.PI * shift.progress) : 0;
            scene.pace = scene.ease(scene.pace, 1 + 3 * Math.max(0, pilot.boost) + 0.85 * Math.min(0, pilot.boost) + 0.7 * ambient.audio.energy + 1.6 * rush, dt, 2);
            scene.steerX = scene.ease(scene.steerX, pilot.steerX, dt, 3);
            scene.steerY = scene.ease(scene.steerY, pilot.steerY, dt, 3);
            scene.through += dt * scene.pace * 0.42 / (scene.exit === 0 ? 2 : Math.PI / 2);
            if (scene.through >= 1) {
                scene.through -= 1;
                scene.world = scene.behind(scene.world, scene.exit);
                scene.exit = scene.leave(scene.world);
            }
            scene.look(dt);
        }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: 0; glow: 0.65; adjustmentSaturation: 1.10; adjustmentContrast: 1.04; vignetteEnabled: false }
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
                // The worlds that go lie on those that come.
                depthBias: fresh ? 1e5 : -1e5
                instancing: Copies { instanceCount: 1 }
                materials: CustomMaterial {
                    shadingMode: CustomMaterial.Unshaded
                    cullMode: Material.NoCulling
                    depthDrawMode: Material.NeverDepthDraw
                    // The one that comes covers all of it.
                    sourceBlend: sheet.fresh ? CustomMaterial.NoBlend : CustomMaterial.SrcAlpha
                    destinationBlend: sheet.fresh ? CustomMaterial.NoBlend : CustomMaterial.OneMinusSrcAlpha
                    property real quiet: ambient.audio.playing || ambient.audio.level > 0 || ambient.audio.kick > 0 ? 0 : 1
                    property real time: scene.time
                    property real aspect: scene.width / Math.max(1, scene.height)
                    property real grain: 2 / Math.max(1, view.explicitTextureHeight > 0 ? view.explicitTextureHeight : scene.height)
                    property matrix4x4 spectrum: ambient.audio.spectrum
                    property real kick: ambient.audio.kick
                    property real bass: ambient.audio.bass
                    property real world: scene.world
                    property vector3d eye: scene.eye
                    property vector3d sideways: scene.sideways
                    property vector3d up: scene.up
                    property vector3d ahead: scene.ahead
                    property real rush: shift.moving ? Math.sin(Math.PI * shift.progress) : 0
                    property real wave: scene.wave
                    property real leaving: sheet.fresh ? -1 : shift.progress
                    property real front: 15 * Math.pow(1 - shift.progress, 1.7) - 0.3
                    property real stuff: sheet.kind?.stuff ?? 0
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
                    fragmentShader: "doors.frag"
                }
            }
        }
    }
}
