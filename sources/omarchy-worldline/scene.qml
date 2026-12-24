import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "trail.js" as Trail

// The Omarchy mark with time as its fourth dimension. It is only ever in the present,
// the face of light that looks at us, but here everything it has been stays, solid,
// behind it. What it heard is in there too: it is broad where the music was loud and lit
// where there was a beat, so a song goes by and can be seen whole. When the theme changes
// the old time comes to its end and is left behind, and another begins, with a dance of
// its own, made of something else and with another sky. The pointer moves whoever looks,
// a click sends a pulse into the past, a right click or LB/RB bring the next dance, the
// wheel or triggers make time go faster.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals.
    readonly property real loop: 2000 * Math.PI
    // The time of the mark goes at its own pace. How much of it is kept:
    property real flow: 0
    readonly property real span: 16
    property real pace: 1
    property real wave: 100
    property real alone: 0
    property int step: 0
    property real steerX: 0
    property real steerY: 0
    property real beat: 0

    // What was heard, 64 moments, the last one first, and how late the last one is.
    property var heard: []
    property real late: 0
    property var loud: [m0, m0, m0, m0]
    property var beats: [m0, m0, m0, m0]
    readonly property matrix4x4 m0: Qt.matrix4x4(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)

    property int now: 0
    property var kinds: [null, null]
    // When the time of each began, and when it ended, as time ago.
    property real born: 100
    property real ended: 0

    function ease(from, to, dt, pace) { return from + (to - from) * (1 - Math.exp(-dt * pace)); }
    function kind(palette, step) {
        const s = palette.seed;
        return {
            dance: (palette.pick(5) + step) % 5,
            stuff: (Math.floor(s * 24) + step) % 4,
            room: (Math.floor(s * 219) + step * 3) % 4,
            first: (Math.floor(s * 273) + step) % 6
        };
    }
    function settle() { const next = kinds.slice(); next[now] = kind(shift.after, step); kinds = next; }
    function table(which) {
        const all = [];
        for (let k = 0; k < 4; ++k) {
            const m = [];
            for (let row = 0; row < 4; ++row) for (let col = 0; col < 4; ++col) m.push(heard[k * 16 + col * 4 + row]?.[which] ?? 0);
            all.push(Qt.matrix4x4(...m));
        }
        return all;
    }
    function remember(moved) {
        const each = span / 63;
        late += moved / each;
        // Until it is its turn, the last moment is the present.
        const list = heard.slice();
        while (late >= 1) { late -= 1; list.unshift([0, 0]); }
        if (!list.length) list.push([0, 0]);
        list.length = Math.min(list.length, 64);
        list[0] = [ambient.audio.level * 0.75 + ambient.audio.bass * 0.25, Math.max(late < 0.2 ? 0 : list[0][1], beat)];
        heard = list; loud = table(0); beats = table(1);
    }
    Component.onCompleted: { shift.start(); settle(); }

    ThemeColors { id: themed }
    ThemeShift {
        id: shift
        seconds: 4.2
        onShifted: { scene.now = 1 - scene.now; scene.settle(); scene.alone = 0; scene.born = 0; scene.ended = 0; }
    }
    Pilot {
        id: pilot
        autoFire: 0
        onFire: scene.wave = 0
        onCycle: step => { if (!shift.moving) { scene.step += step > 0 ? 1 : 59; shift.again(); } }
        onButton: { if (!shift.moving) { scene.step += 1; shift.again(); } }
    }
    Connections {
        target: ambient.audio
        function onBeat(strength) { scene.beat = Math.max(scene.beat, 0.5 + 0.5 * strength); }
    }
    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.wave = Math.min(100, scene.wave + dt);
            scene.pace = scene.ease(scene.pace, 1 + 2.5 * Math.max(0, pilot.boost) + 0.85 * Math.min(0, pilot.boost) + 0.5 * ambient.audio.energy, dt, 2);
            const moved = dt * scene.pace;
            scene.flow += moved;
            if (scene.flow >= scene.loop) scene.flow -= scene.loop;
            scene.born = Math.min(100, scene.born + dt * 4.5); scene.ended += dt;
            if (ambient.audio.playing || scene.heard.some(x => x[0] > 0 || x[1] > 0)) scene.remember(moved);
            scene.beat = scene.ease(scene.beat, 0, dt, 9);
            scene.alone += dt;
            if (scene.alone > 60 && !shift.moving && pilot.manual < 0.1) { scene.step += 1; shift.again(); }
            scene.steerX = scene.ease(scene.steerX, pilot.steerX, dt, 2);
            scene.steerY = scene.ease(scene.steerY, pilot.steerY, dt, 2);
        }
    }

    component Themed: CustomMaterial {
        required property int index
        readonly property bool fresh: scene.now === index
        readonly property var of: fresh ? shift.after : shift.before
        readonly property var kind: scene.kinds[index]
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
        environment: Lens { colors: themed; quality: view.quality; glow: 0.75; adjustmentSaturation: 1.12; adjustmentContrast: 1.04; vignetteEnabled: false }
        PerspectiveCamera {
            id: camera
            readonly property real aside: 4.4 * Math.sin(scene.time * 0.083 + 0.9) + 5 * scene.steerX
            readonly property real above: 2.0 + 1.6 * Math.sin(scene.time * 0.061 + 0.4) + 3.5 * scene.steerY
            position: Qt.vector3d(aside, above, 7.4)
            fieldOfView: Math.min(95, 52 * Math.max(1, Math.sqrt(1.3 * scene.height / Math.max(1, scene.width))))
            clipNear: 0.3
            clipFar: 200
            function aim() { lookAt(Qt.vector3d(0, 0, -4.5)); }
            onPositionChanged: aim()
            Component.onCompleted: aim()
        }
        Repeater3D {
            model: 2
            Node {
                id: age
                required property int index
                readonly property bool fresh: scene.now === index
                readonly property var kind: scene.kinds[index]
                visible: kind !== null && (fresh || shift.moving)
                Model {
                    source: "#Rectangle"
                    instancing: Copies { instanceCount: 1 }
                    depthBias: 1e6
                    materials: Themed {
                        index: age.index
                        depthDrawMode: Material.NeverDepthDraw
                        property real room: kind?.room ?? 0
                        property real aspect: scene.width / Math.max(1, scene.height)
                        property real grain: 2 / Math.max(1, view.explicitTextureHeight > 0 ? view.explicitTextureHeight : scene.height)
                        property vector2d sway: Qt.vector2d(camera.aside * 0.03, (camera.above - 2.0) * 0.03 - 0.10)
                        property real moving: shift.moving ? 1 : 0
                        property real side_: fresh ? 1 : 0
                        property real front: { const x = Math.min(1, shift.progress / 0.45); return x * x * (1.6 - 0.6 * x); }
                        vertexShader: "plane.vert"
                        fragmentShader: "time.frag"
                    }
                }
                Model {
                    geometry: ProceduralMesh {
                        readonly property int rings: [140, 220, 300][view.quality]
                        readonly property var parts: ambient.kept("trail-" + rings, () => Trail.trail(rings))
                        positions: parts.positions
                        normals: parts.normals
                        indexes: parts.indexes
                    }
                    instancing: Copies { instanceCount: [1, 3, 1, 6, 2][age.kind?.dance ?? 0] }
                    materials: Themed {
                        index: age.index
                        property real dance: kind?.dance ?? 0
                        property real stuff: kind?.stuff ?? 0
                        property real rate: [3, 4, 2, 3][stuff]
                        property real flow: scene.flow
                        property real span: scene.span
                        property real late: scene.late
                        property real wave: scene.wave
                        // An old time stays where it ended, and falls behind.
                        property real from: fresh ? 0 : Math.min(scene.span, scene.ended * scene.pace)
                        property real to: fresh ? Math.min(scene.span, scene.born) : scene.span
                        property real away: fresh ? 0 : -9 * scene.ended * scene.ended
                        property real cut: fresh ? 1 : Math.max(0, 1 - scene.ended)
                        property matrix4x4 loud0: scene.loud[0]
                        property matrix4x4 loud1: scene.loud[1]
                        property matrix4x4 loud2: scene.loud[2]
                        property matrix4x4 loud3: scene.loud[3]
                        property matrix4x4 beat0: scene.beats[0]
                        property matrix4x4 beat1: scene.beats[1]
                        property matrix4x4 beat2: scene.beats[2]
                        property matrix4x4 beat3: scene.beats[3]
                        property TextureInput outline: TextureInput { texture: LogoSdf {} }
                        vertexShader: "trail.vert"
                        fragmentShader: "trail.frag"
                    }
                }
            }
        }
    }
}
