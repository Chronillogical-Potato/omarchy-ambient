import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "shapes.js" as Shapes

// A sphere of four dimensions, divided into cells, as it looks from the three we have. It
// turns in directions that do not exist here, so cells open, pass around whoever looks
// and close again on the other side, with the mark in the middle of each. Every theme is
// a universe of its own, with its division, its stuff and its sky, and when the theme
// changes the new one is born in the middle of the old one and swallows it. The pointer
// turns it through the fourth dimension, a click goes to the next universe, a right click
// or LB/RB to the next view, the wheel or triggers go faster. Music runs in the threads.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI

    // How far it has turned in xw, yz, zw and xy.
    property real xw: 0.6
    property real yz: 0.2
    property real zw: 0.3
    property real xy: 0
    property real pace: 1
    property real push: 0
    property matrix4x4 turn

    // Two places for a universe; `now` says which one has the theme in force.
    property int now: 0
    property var kinds: [null, null]
    property int step: 0
    property real alone: 0
    property real ball: 0

    // The views: 0 from outside, 1 near, 2 from within, 3 from above.
    property int shot: 0
    property real shift_: 1
    property var from: null
    property var eye: [0, 40, 330]

    function ease(from, to, dt, pace) { return from + (to - from) * (1 - Math.exp(-dt * pace)); }
    function smooth(t) { return t * t * t * (t * (t * 6 - 15) + 10); }

    // What the universe of a theme is made of, after so many steps from its own.
    function kind(palette, step) {
        const s = palette.seed, shape = (palette.pick(6) + step) % 6;
        return {
            shape: shape,
            style: (Math.floor(s * 6 * 4) + step) % 4,
            air: (Math.floor(s * 6 * 4 * 4) + step * 3) % 4,
            circle: (Math.floor(s * 997) % 6 + step * 1.0) % 6,
            parts: ambient.kept(Shapes.NAMES[shape], () => Shapes.build(shape))
        };
    }
    function settle(palette) {
        const next = kinds.slice();
        next[now] = kind(palette, step);
        kinds = next;
    }
    Component.onCompleted: { shift.start(); settle(shift.after); }

    function view_(k) {
        const t = time, a = t * 0.06;
        if (k === 1) return [Math.cos(a * 1.4 + 1) * 215, 40 * Math.sin(t * 0.07), Math.sin(a * 1.4 + 1) * 215];
        if (k === 2) return [Math.cos(a) * 42, 14 * Math.sin(t * 0.09), Math.sin(a) * 42];
        if (k === 3) return [Math.cos(a) * 130, 300, Math.sin(a) * 130];
        return [Math.cos(a + 1.2) * 340, 70 * Math.sin(t * 0.05 + 0.5), Math.sin(a + 1.2) * 340];
    }
    function look(step) { from = eye; shot = (shot + step + 4) % 4; shift_ = 0; }

    ThemeColors { id: themed }
    ThemeShift {
        id: shift
        seconds: 4
        onShifted: {
            scene.now = 1 - scene.now;
            scene.settle(shift.after);
            scene.alone = 0;
            scene.push = 1;
        }
    }

    Pilot {
        id: pilot
        autoFire: 0
        onFire: { if (!shift.moving) { scene.step += 1; shift.again(); } }
        onCycle: step => scene.look(step)
        onButton: scene.look(1)
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) { scene.push = Math.min(1.2, scene.push + 0.25 * strength); }
    }
    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.pace = scene.ease(scene.pace, 1 + 3 * Math.max(0, pilot.boost) + 0.9 * Math.min(0, pilot.boost) + 0.6 * ambient.audio.energy, dt, 1.5);
            scene.push *= Math.exp(-dt * 0.9);
            const go = dt * (scene.pace + 3 * scene.push), full = 2 * Math.PI;
            scene.xw = (scene.xw + go * 0.110) % full; scene.yz = (scene.yz + go * 0.083) % full;
            scene.zw = (scene.zw + go * 0.047) % full; scene.xy = (scene.xy + go * 0.031) % full;
            // Rotations in planes, one after the other; the hand adds to the two through w.
            const s = Math.sin, c = Math.cos, a = scene.xw + pilot.steerX * 0.8, b = scene.yz, d = scene.zw + pilot.steerY * 0.8, e = scene.xy;
            scene.turn = Qt.matrix4x4(c(a), 0, 0, -s(a), 0, 1, 0, 0, 0, 0, 1, 0, s(a), 0, 0, c(a))
                .times(Qt.matrix4x4(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, c(d), -s(d), 0, 0, s(d), c(d)))
                .times(Qt.matrix4x4(c(e), -s(e), 0, 0, s(e), c(e), 0, 0, 0, 0, 1, 0, 0, 0, 0, 1))
                .times(Qt.matrix4x4(1, 0, 0, 0, 0, c(b), -s(b), 0, 0, s(b), c(b), 0, 0, 0, 0, 1));

            // Left alone, it goes on to another universe by itself.
            scene.alone += dt;
            if (scene.alone > 55 && !shift.moving && pilot.manual < 0.1) { scene.step += 1; shift.again(); scene.look(1); }

            scene.shift_ = Math.min(1, scene.shift_ + dt / 5);
            let at = scene.view_(scene.shot);
            if (scene.shift_ < 1 && scene.from) { const k = scene.smooth(scene.shift_); at = at.map((x, i) => scene.from[i] + (x - scene.from[i]) * k); }
            scene.eye = at;

            // Slow at first, and then it is everywhere.
            const far = Math.sqrt(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]), p = shift.progress;
            scene.ball = shift.moving ? Math.max(0.5, far * 1.03 * (0.30 * scene.smooth(Math.min(1, p / 0.45)) + 0.70 * Math.pow(p, 3.2))) : 0;
        }
    }

    component Stuff: CustomMaterial {
        required property var of
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling
        property real time: scene.time
        property matrix4x4 turn: scene.turn
        property matrix4x4 spectrum: ambient.audio.spectrum
        property real kick: ambient.audio.kick
        property real bass: ambient.audio.bass
        property real energy: ambient.audio.energy
        property real ball: scene.ball
        property real side_: shift.moving ? (of.fresh ? 1 : 0) : 2
        property real light: of.palette.light
        property real circle: of.kind?.circle ?? 0
        property real style: of.kind?.style ?? 0
        property color sky: of.palette.background
        property color ink: of.palette.foreground
        property color hueR: of.palette.red
        property color hueY: of.palette.yellow
        property color hueG: of.palette.green
        property color hueC: of.palette.cyan
        property color hueB: of.palette.blue
        property color hueM: of.palette.magenta
    }
    component Solid: Stuff {
        property TextureInput picture: TextureInput {
            texture: Texture { sourceItem: heavens; tilingModeHorizontal: Texture.ClampToEdge; tilingModeVertical: Texture.ClampToEdge }
        }
    }
    component Film: Stuff {
        depthDrawMode: Material.NeverDepthDraw
        sourceBlend: CustomMaterial.One
        destinationBlend: CustomMaterial.OneMinusSrcAlpha
    }

    // One universe: what it is made of, its colors, and on which side of the ball it is.
    component Universe: Node {
        id: universe
        required property int index
        readonly property bool fresh: scene.now === index
        readonly property var palette: fresh ? shift.after : shift.before
        readonly property var kind: scene.kinds[index]
        visible: kind !== null && (fresh || shift.moving)

        Model {
            geometry: Shape { parts: universe.kind?.parts.threads ?? null }
            instancing: Copies { instanceCount: 1 }
            materials: Solid {
                of: universe
                property real width: [0.034, 0.030, 0.019, 0.013, 0.017, 0.026][universe.kind?.shape ?? 0]
                vertexShader: "thread.vert"; fragmentShader: "thread.frag"
            }
        }
        Model {
            visible: [true, true, false, false, true, false][universe.kind?.shape ?? 0]
            geometry: Shape { parts: universe.kind?.parts.panes ?? null }
            instancing: Copies { instanceCount: 1 }
            depthBias: 2e4
            materials: Film {
                of: universe
                property real marked: [1, 0, 0, 0, 1, 0][universe.kind?.shape ?? 0]
                property TextureInput mask: TextureInput { texture: LogoMask {} }
                vertexShader: "pane.vert"; fragmentShader: "pane.frag"
            }
        }
        Model {
            visible: universe.kind?.shape !== 4
            geometry: LogoGeometry { depth: 2.2; bevel: 0.18 }
            instancing: Copies { instanceCount: universe.kind?.shape === 0 ? 8 : 24 }
            materials: Solid {
                of: universe
                property real between: universe.kind?.shape === 1 || universe.kind?.shape === 3 ? 1 : 0
                property real big: [2.6, 2.3, 1.35, 1.2, 2, 2][universe.kind?.shape ?? 0]
                vertexShader: "sign.vert"; fragmentShader: "sign.frag"
            }
        }
        Model {
            source: "#Rectangle"
            instancing: Copies { instanceCount: [500, 900, 1500][view.quality] }
            depthBias: -1e5
            materials: Film { of: universe; vertexShader: "mote.vert"; fragmentShader: "mote.frag" }
        }
        Model {
            source: "#Rectangle"
            visible: universe.fresh && shift.moving && scene.ball < 0.985 * Math.hypot(scene.eye[0], scene.eye[1], scene.eye[2])
            instancing: Copies { instanceCount: 1 }
            depthBias: -2e5
            materials: Film { of: universe; vertexShader: "rim.vert"; fragmentShader: "rim.frag" }
        }
    }
    component Shape: ProceduralMesh {
        property var parts: null
        positions: parts?.positions ?? []
        normals: parts?.normals ?? []
        uv0s: parts?.uv0s ?? []
        uv1s: parts?.uv1s ?? []
        indexes: parts?.indexes ?? []
    }

    // The sky is soft and dear, so it is drawn small, some 500 lines whatever the screen has.
    View3D {
        id: heavens
        readonly property real lines: Math.min(view.explicitTextureHeight, [300, 420, 540][view.quality])
        anchors.fill: parent
        visible: false
        renderMode: View3D.Offscreen
        explicitTextureHeight: Math.max(1, Math.round(lines))
        explicitTextureWidth: Math.max(1, Math.round(lines * width / Math.max(1, height)))
        environment: SceneEnvironment {
            clearColor: "black"
            backgroundMode: SceneEnvironment.Color
            antialiasingMode: SceneEnvironment.NoAA
            tonemapMode: SceneEnvironment.TonemapModeNone
        }
        camera: small
        PerspectiveCamera {
            id: small
            position: camera.scenePosition
            rotation: camera.sceneRotation
            fieldOfView: camera.fieldOfView
            clipNear: camera.clipNear
            clipFar: camera.clipFar
        }
        Repeater3D {
            model: 2
            Heaven {}
        }
    }
    component Heaven: Model {
        id: heaven
        required property int index
        readonly property bool fresh: scene.now === index
        readonly property var palette: fresh ? shift.after : shift.before
        readonly property var kind: scene.kinds[index]
        visible: kind !== null && (fresh || shift.moving)
        source: "#Sphere"
        position: small.position
        scale: Qt.vector3d(30, 30, 30)
        materials: CustomMaterial {
            shadingMode: CustomMaterial.Unshaded
            cullMode: Material.FrontFaceCulling
            depthDrawMode: Material.NeverDepthDraw
            property matrix4x4 turn: scene.turn
            property matrix4x4 spectrum: ambient.audio.spectrum
            property real kick: ambient.audio.kick
            property real bass: ambient.audio.bass
            property real energy: ambient.audio.energy
            property real ball: scene.ball
            property real side_: shift.moving ? (heaven.fresh ? 1 : 0) : 2
            property real light: heaven.palette.light
            property real circle: heaven.kind?.circle ?? 0
            property real air: heaven.kind?.air ?? 0
            property color sky: heaven.palette.background
            property color hueR: heaven.palette.red
            property color hueY: heaven.palette.yellow
            property color hueG: heaven.palette.green
            property color hueC: heaven.palette.cyan
            property color hueB: heaven.palette.blue
            property color hueM: heaven.palette.magenta
            vertexShader: "sky.vert"
            fragmentShader: "sky.frag"
        }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.85; adjustmentSaturation: 1.15; adjustmentContrast: 1.05; vignetteEnabled: false }

        PerspectiveCamera {
            id: camera
            position: Qt.vector3d(scene.eye[0], scene.eye[1], scene.eye[2])
            readonly property real flat: Math.sqrt(scene.eye[0] * scene.eye[0] + scene.eye[2] * scene.eye[2])
            eulerRotation: Qt.vector3d(Math.atan2(-scene.eye[1], flat) * 180 / Math.PI + pilot.orbitY * 0.6, Math.atan2(scene.eye[0], scene.eye[2]) * 180 / Math.PI - pilot.orbitX, 5 * Math.sin(scene.time * 0.053))
            fieldOfView: Math.min(95, 56 * Math.max(1, Math.sqrt(1.3 * scene.height / Math.max(1, scene.width))))
            clipNear: 2
            clipFar: 4000
        }
        Model {
            source: "#Sphere"
            depthBias: 1e6
            position: camera.scenePosition
            scale: Qt.vector3d(60, 60, 60)
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                property TextureInput picture: TextureInput {
                    texture: Texture { sourceItem: heavens; tilingModeHorizontal: Texture.ClampToEdge; tilingModeVertical: Texture.ClampToEdge }
                }
                vertexShader: "far.vert"
                fragmentShader: "far.frag"
            }
        }
        Repeater3D {
            model: 2
            Universe {}
        }
    }
}
