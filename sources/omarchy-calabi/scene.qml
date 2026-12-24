import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "folds.js" as Folds

// One mark, that is many. Seen from here it is a single Omarchy mark; when it opens
// through the dimensions we do not have, it turns out to be 4, 9, 16 or 25 of them,
// joined by their borders in the folded shape that string theory puts in every point of
// space (z1^n + z2^n = 1). When the theme changes all of them close into one mark again,
// and from it comes another room, with another number of folds and made of something
// else. The pointer turns it through the fourth dimension, a click closes or opens it, a
// right click or LB/RB bring the next shape, the wheel or triggers go faster. Each mark
// listens to a part of the music.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals.
    readonly property real loop: 2000 * Math.PI

    property real fold: 1
    property bool closed: false
    property real since: 0
    property real alone: 0
    property real wave: 100
    property real pace: 1
    property real alpha: 0.6
    property real steerX: 0
    property real steerY: 0
    property real flash: 0
    property int step: 0

    property int now: 0
    property var kinds: [null, null]
    // The marks change when they are one, which is when nobody can tell.
    readonly property bool late: !shift.moving || shift.progress >= 0.44
    readonly property var tones: late ? shift.after : shift.before
    readonly property var kind_: kinds[late ? now : 1 - now] ?? kinds[now]
    onLateChanged: if (late && shift.moving) { flash = 1; wave = 0; }

    function ease(from, to, dt, pace) { return from + (to - from) * (1 - Math.exp(-dt * pace)); }
    function kind(palette, step) {
        const s = palette.seed;
        return {
            degree: 2 + (palette.pick(4) + step) % 4,
            stuff: (Math.floor(s * 24) + step) % 4,
            room: (Math.floor(s * 219) + step * 3) % 4,
            first: (Math.floor(s * 273) + step) % 6
        };
    }
    function settle() { const next = kinds.slice(); next[now] = kind(shift.after, step); kinds = next; }
    Component.onCompleted: { shift.start(); settle(); }

    ThemeColors { id: themed }
    ThemeShift {
        id: shift
        seconds: 4.6
        onShifted: { scene.now = 1 - scene.now; scene.settle(); scene.alone = 0; scene.closed = false; scene.since = 0; }
    }
    Pilot {
        id: pilot
        autoFire: 0
        onFire: { if (!shift.moving) { scene.closed = !scene.closed; scene.since = 0; scene.wave = 0; } }
        onCycle: step => { if (!shift.moving) { scene.step += step > 0 ? 1 : 19; shift.again(); } }
        onButton: { if (!shift.moving) { scene.step += 1; shift.again(); } }
    }
    Connections {
        target: ambient.audio
        function onBeat(strength) { if (strength > 0.55 && scene.wave > 2.5) scene.wave = 0; }
    }
    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.wave = Math.min(100, scene.wave + dt);
            scene.flash = scene.ease(scene.flash, 0, dt, 3);
            scene.alone += dt; scene.since += dt;
            // By itself it is open most of the time, and one now and then.
            if (scene.since > (scene.closed ? 4.5 : 24)) { scene.closed = !scene.closed; scene.since = 0; }
            if (scene.alone > 75 && !shift.moving && pilot.manual < 0.1) { scene.step += 1; shift.again(); }
            const shut = shift.moving ? shift.progress < 0.46 : scene.closed;
            scene.fold = Math.max(0, Math.min(1, scene.fold + dt / (shift.moving ? 1.9 : 3.2) * (shut ? -1 : 1)));
            scene.pace = scene.ease(scene.pace, 1 + 4 * Math.max(0, pilot.boost) + 0.9 * Math.min(0, pilot.boost) + 0.9 * ambient.audio.energy, dt, 2);
            scene.alpha = (scene.alpha + dt * scene.pace * 0.16) % (2 * Math.PI);
            scene.steerX = scene.ease(scene.steerX, pilot.steerX, dt, 2.5);
            scene.steerY = scene.ease(scene.steerY, pilot.steerY, dt, 2.5);
        }
    }

    component Themed: CustomMaterial {
        property var of: scene.tones
        property var kind: scene.kind_
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling
        property real time: scene.time
        property matrix4x4 spectrum: ambient.audio.spectrum
        property real kick: ambient.audio.kick
        property real first: kind?.first ?? 0
        property real light: of.light
        property color sky: of.background
        property color ink: of.foreground
        property color hueR: of.red
        property color hueY: of.yellow
        property color hueG: of.green
        property color hueC: of.cyan
        property color hueB: of.blue
        property color hueM: of.magenta
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.7; adjustmentSaturation: 1.12; adjustmentContrast: 1.04; vignetteEnabled: false }
        PerspectiveCamera {
            z: 7.2 + 0.35 * Math.sin(scene.time * 0.13)
            fieldOfView: Math.min(80, 38 * Math.max(1, scene.height / Math.max(1, scene.width)))
            clipNear: 0.5
            clipFar: 60
        }
        Repeater3D {
            model: 2
            Model {
                id: sheet
                required property int index
                readonly property bool fresh: scene.now === index
                visible: scene.kinds[index] !== null && (fresh || shift.moving)
                source: "#Rectangle"
                instancing: Copies { instanceCount: 1 }
                depthBias: 1e6
                materials: Themed {
                    of: sheet.fresh ? shift.after : shift.before
                    kind: scene.kinds[sheet.index]
                    depthDrawMode: Material.NeverDepthDraw
                    property real room: kind?.room ?? 0
                    property real aspect: scene.width / Math.max(1, scene.height)
                    property real grain: 2 / Math.max(1, view.explicitTextureHeight > 0 ? view.explicitTextureHeight : scene.height)
                    property vector2d sway: Qt.vector2d(0.05 * Math.sin(scene.time * 0.11) - 0.05 * scene.steerX, 0.04 * Math.sin(scene.time * 0.17) - 0.04 * scene.steerY)
                    property real moving: shift.moving ? 1 : 0
                    property real side_: sheet.fresh ? 1 : 0
                    property real front: { const x = Math.min(1, Math.max(0, (shift.progress - 0.44) / 0.34)); return x * x * (1.6 - 0.6 * x); }
                    vertexShader: "plane.vert"
                    fragmentShader: "room.frag"
                }
            }
        }
        Model {
            visible: scene.kind_ !== null
            geometry: ProceduralMesh {
                readonly property var parts: ambient.kept("mark-" + [2, 3, 4][view.quality], () => Folds.sheet([2, 3, 4][view.quality]))
                positions: parts.positions
                normals: parts.normals
                indexes: parts.indexes
            }
            instancing: Copies { instanceCount: Math.pow(scene.kind_?.degree ?? 5, 2) }
            materials: Themed {
                property real stuff: kind?.stuff ?? 0
                property real degree: kind?.degree ?? 5
                property real big: [1.02, 1.22, 1.30, 1.36][degree - 2]
                property real fold: scene.fold
                property real wave: scene.wave
                property real flash: scene.flash
                property real bass: ambient.audio.bass
                property real alpha: scene.alpha + scene.steerX * 1.1
                property real beta: 0.45 * Math.sin(scene.time * 0.091) + scene.steerY * 0.8
                property vector4d lean: Qt.vector4d(Math.cos(alpha), Math.sin(alpha), Math.cos(beta), Math.sin(beta))
                property matrix4x4 stance: {
                    // One, it faces us; open, it shows itself from all around.
                    const e = scene.fold * scene.fold * (3 - 2 * scene.fold), t = scene.time;
                    const a = (0.30 + 0.75 * e) * Math.sin(t * 0.17) + 0.25 * scene.steerX, b = (0.16 + 0.42 * e) * Math.sin(t * 0.13 + 0.8) - 0.2 * scene.steerY;
                    const ca = Math.cos(a), sa = Math.sin(a), cb = Math.cos(b), sb = Math.sin(b);
                    return Qt.matrix4x4(ca, sa * sb, sa * cb, 0, 0, cb, -sb, 0, -sa, ca * sb, ca * cb, 0, 0, 0, 0, 1);
                }
                property TextureInput outline: TextureInput { texture: LogoSdf {} }
                vertexShader: "folds.vert"
                fragmentShader: "folds.frag"
            }
        }
    }
}
