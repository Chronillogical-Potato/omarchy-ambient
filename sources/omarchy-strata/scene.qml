import QtQuick
import QtQuick3D
import Omarchy.Ambient

// A fall without end through parallel worlds, one under the other like sheets of thick
// paper. Each is cut open, and each cut is a slice through a shape of four dimensions, so
// it never stays the same. In every third one hangs the mark, and one falls through it. The
// theme decides how they are cut; when it changes, its own sheets come up from below and
// the fall gets fast until the last of the old ones is gone. The pointer looks aside, a
// click sends a wave down, a right click or LB/RB cut them another way, the wheel or
// triggers change the speed. Music opens the windows and lights the sheets.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals.
    readonly property real loop: 2000 * Math.PI

    property real fall: 0
    property real pace: 1
    property real wave: 100
    property int step: 0
    property real alone: 0
    property vector2d lean: Qt.vector2d(0, 0)

    property int now: 0
    property var kinds: [null, null]
    // From this sheet on they are of the theme that comes. The passage goes this deep.
    readonly property int deep: 11
    property int border: 0
    property real begun: 0

    function ease(from, to, dt, pace) { return from + (to - from) * (1 - Math.exp(-dt * pace)); }
    function kind(palette, step) {
        const s = palette.seed;
        return { cut: (palette.pick(6) + step) % 6, first: (Math.floor(s * 273) + step) % 6 };
    }
    function settle() { const next = kinds.slice(); next[now] = kind(shift.after, step); kinds = next; }
    Component.onCompleted: { shift.start(); settle(); }

    ThemeColors { id: themed }
    ThemeShift {
        id: shift
        seconds: 4
        onShifted: {
            scene.now = 1 - scene.now; scene.settle(); scene.alone = 0;
            scene.begun = scene.fall; scene.border = Math.ceil(scene.fall) + scene.deep;
        }
    }
    Pilot {
        id: pilot
        autoFire: 16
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
            scene.pace = scene.ease(scene.pace, 1 + 4 * Math.max(0, pilot.boost) + 0.85 * Math.min(0, pilot.boost) + 0.8 * ambient.audio.energy, dt, 2);
            if (shift.moving) {
                const x = shift.progress;
                scene.fall = scene.begun + (scene.deep + 0.6) * x * x * (3 - 2 * x);
            } else {
                scene.fall += dt * scene.pace * 0.34;
                // The way down and the sheets come around after 768.
                if (scene.fall > 800) scene.fall -= 768;
            }
            scene.lean = Qt.vector2d(scene.ease(scene.lean.x, pilot.steerX + 0.25 * Math.sin(scene.time * 0.27), dt, 2.5), scene.ease(scene.lean.y, pilot.steerY + 0.25 * Math.cos(scene.time * 0.21), dt, 2.5));
        }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: 0; glow: 0.6; adjustmentSaturation: 1.10; adjustmentContrast: 1.04; vignetteEnabled: false }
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
                // The sheets that go lie over those that come.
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
                    property matrix4x4 spectrum: ambient.audio.spectrum
                    property real quiet: ambient.audio.playing || ambient.audio.level > 0 || ambient.audio.kick > 0 ? 0 : 1
                    property real kick: ambient.audio.kick
                    property real bass: ambient.audio.bass
                    property real fall: scene.fall
                    property real roll: 0.30 * Math.sin(scene.time * 0.09)
                    property vector2d lean: scene.lean
                    property real wave: scene.wave
                    property real moving: shift.moving ? 1 : 0
                    property real side_: sheet.fresh ? 1 : 0
                    property real border: shift.moving ? scene.border : sheet.fresh ? -1 : 1e6
                    property real cut_: sheet.kind?.cut ?? 0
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
                    property TextureInput outline: TextureInput { texture: LogoSdf {} }
                    vertexShader: "plane.vert"
                    fragmentShader: "sheets.frag"
                }
            }
        }
    }
}
