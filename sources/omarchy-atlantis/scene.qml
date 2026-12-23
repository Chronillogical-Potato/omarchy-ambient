import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "fish.js" as Fish
import "ruins.js" as Ruins

// A drowned temple and what it was built for: the mark, still alight between
// its columns. The pointer or left stick carries a lantern through the ruins;
// it lights what it passes, and the sardines and rays, which swim on their own
// (Flock), come to look at it or flee when it comes at them. A click or A sends a
// ring of light through the water. Music beats in the relic, reads the
// carvings and runs through the shoal.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 2400 turns for every
    // sin(time * w) whose w has two decimals, and for the caustics' own. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 4800 * Math.PI
    property real age: 60
    property vector3d from: Qt.vector3d(0, 20, 0)
    property real load: 0
    property real turn: 0
    readonly property real beat: 0.85 + 0.15 * Math.sin(time * 0.9) + ambient.audio.kick * 0.8 + ambient.audio.bass * 0.4
    // The lantern hangs in the water: it follows the hand with some weight.
    property vector3d lamp: Qt.vector3d(20, 14, 8)
    property vector3d drift: Qt.vector3d(0, 0, 0)
    readonly property var ruins: ambient.kept("ruins", () => Ruins.build())

    function carry(dt) {
        const tall = Math.tan(camera.fieldOfView * Math.PI / 360), at = camera.scenePosition;
        const dir = camera.forward.plus(camera.right.times(pilot.steerX * tall * width / Math.max(1, height)))
                          .plus(camera.up.times(pilot.steerY * tall));
        let to = at.plus(dir.times(Math.min(120, (at.z - 9) / Math.max(0.1, -dir.z))));
        to = Qt.vector3d(to.x, Math.max(2.5, to.y), to.z);
        drift = drift.times(Math.exp(-dt * 11)).plus(to.minus(lamp).times(dt * 60));
        lamp = lamp.plus(drift.times(dt));
        shoal.eye = at;
        shoal.finger = lamp;
    }
    function ping() {
        from = lamp;
        age = 0;
        shoal.scare(lamp, 26, 1);
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 21
        patience: 8
        onFire: scene.ping()
        onCycle: scene.ping()
        onButton: scene.ping()
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) {
            shoal.startle(strength * 0.6);
            // Strong ones send a ring out from the relic, with nobody frightened.
            if (strength < 0.6 || scene.age < 5) return;
            scene.from = Qt.vector3d(0, 20, -13);
            scene.age = 0;
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.age += dt;
            scene.turn += dt * (1 + pilot.boost * 3);
            scene.load += (Math.min(1, ambient.load.cpu + ambient.audio.energy * 0.6) - scene.load) * (1 - Math.exp(-dt * 0.8));
            scene.carry(Math.min(dt, 0.05));
            shoal.step(dt);
        }
    }

    Flock {
        id: shoal
        low: Qt.vector3d(-52, 3, -46)
        high: Qt.vector3d(52, 46, 30)
        presence: 0.45 + 0.55 * pilot.manual
        reach: 13
        groups: [
            { count: [420, 850, 1300][view.quality], size: 1.75, speed: 9, schools: 4, unity: 0.95, bold: 0.35, circle: 0.7, low: 6, high: 44 },
            { count: 4, size: 7.5, speed: 5, schools: 0, bold: 0.7, circle: 0.8, low: 14, high: 42 }
        ]
        obstacles: scene.ruins.solid.concat([Qt.vector4d(-6, 13, -15, 7), Qt.vector4d(6, 13, -15, 7), Qt.vector4d(-6, 26, -15, 7), Qt.vector4d(6, 26, -15, 7),
            Qt.vector4d(-24, 40, -34, 7), Qt.vector4d(-12, 42, -34, 8), Qt.vector4d(0, 44, -34, 8), Qt.vector4d(10, 41, -34, 7), Qt.vector4d(-30, 37, -34, 5)])
    }

    component Wet: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        property real time: scene.time
        property real light: themed.light
        property real age: scene.age
        property vector3d from: scene.from
        property vector3d lamp: scene.lamp
        property real beat: scene.beat
        property real kick: ambient.audio.kick
        property real bass: ambient.audio.bass
        property matrix4x4 spectrum: ambient.audio.spectrum
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.accent
        property color hueB: themed.magenta
        property color hueC: themed.cyan
        property color hueD: themed.yellow
        property color hueE: themed.green
        property color hueF: themed.red
    }
    component Clear: Wet {
        cullMode: Material.NoCulling
        sourceBlend: CustomMaterial.One
        destinationBlend: CustomMaterial.OneMinusSrcAlpha
        depthDrawMode: Material.NeverDepthDraw
    }
    component Shape: ProceduralMesh {
        property var shape
        positions: shape.positions
        normals: shape.normals
        uv0s: shape.uv0s ?? []
        uv1s: shape.uv1s ?? []
        indexes: shape.indexes
    }
    component Swimmer: Wet {
        property int kind: 0
        property int first: 0
        cullMode: Material.NoCulling
        property TextureInput poses: TextureInput { texture: shoal.texture }
        vertexShader: "fish.vert"
        fragmentShader: "fish.frag"
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.85; vignetteStrength: 16; vignetteRadius: 0.16 }

        Node {
            y: 16
            z: -14
            eulerRotation.y: Math.sin(scene.turn * 0.055) * 17 + pilot.steerX * -3 + pilot.orbitX
            Node {
                eulerRotation.x: 1.5 + Math.sin(scene.time * 0.06) * 2.5 + pilot.steerY * 2 + pilot.orbitY * 0.3
                PerspectiveCamera {
                    id: camera
                    z: 80 + Math.sin(scene.time * 0.045) * 6 - pilot.boost * 26
                    y: 2
                    fieldOfView: 46
                    clipNear: 0.5
                    clipFar: 3000
                }
            }
        }

        Model {
            source: "#Sphere"
            scale: Qt.vector3d(24, 24, 24)
            depthBias: 1e6
            materials: Wet {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                property int detail: view.quality
                vertexShader: "sea.vert"
                fragmentShader: "sea.frag"
            }
        }
        Model {
            source: "#Rectangle"
            eulerRotation.x: -90
            scale: Qt.vector3d(14, 14, 1)
            materials: Wet { vertexShader: "sand.vert"; fragmentShader: "sand.frag" }
        }
        Model {
            geometry: Shape { shape: scene.ruins }
            materials: Wet { cullMode: Material.NoCulling; property int kind: 0; property TextureInput field: TextureInput { texture: LogoSdf {} } vertexShader: "stone.vert"; fragmentShader: "stone.frag" }
        }
        Model {
            position: Qt.vector3d(0, 19.8, -15)
            scale: Qt.vector3d(1.62, 1.62, 1.62)
            geometry: LogoGeometry { depth: 1.7; bevel: 0.15 }
            materials: Wet { property int kind: 1; property TextureInput field: TextureInput { texture: LogoSdf {} } vertexShader: "stone.vert"; fragmentShader: "stone.frag" }
        }
        Model {
            geometry: Shape { shape: ambient.kept("ribbon", () => Ruins.ribbon(16)) }
            instancing: Copies { instanceCount: [90, 180, 260][view.quality] }
            materials: Wet { cullMode: Material.NoCulling; vertexShader: "kelp.vert"; fragmentShader: "kelp.frag" }
        }
        Model {
            geometry: Shape { shape: ambient.kept("fish", () => Fish.build({ deep: 0.24, peak: 0.60, thick: 0.50, tail: 0.50, fork: 0.65, dorsal: [0.05, -0.25, 0.15, 0.18], fine: 8 })) }
            instancing: Copies { instanceCount: shoal.groups[0].count }
            materials: Swimmer {}
        }
        Model {
            geometry: Shape { shape: ambient.kept("manta", () => Ruins.manta()) }
            instancing: Copies { instanceCount: shoal.groups[1].count }
            materials: Swimmer { kind: 1; first: shoal.groups[0].count }
        }
        Model {
            source: "#Sphere"
            instancing: Copies { instanceCount: [4, 6, 8][view.quality] }
            materials: Clear { vertexShader: "jelly.vert"; fragmentShader: "jelly.frag" }
        }
        Model {
            source: "#Rectangle"
            instancing: Copies { instanceCount: [370, 700, 1000][view.quality] }
            materials: Clear { property real load: scene.load; vertexShader: "drift.vert"; fragmentShader: "drift.frag" }
        }
    }
}
