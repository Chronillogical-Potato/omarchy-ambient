import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "world.js" as World

// Two cities face to face, and the flight between them. They hang on the walls of a long
// room of mirrors: floor and ceiling at first, and then four more that open from the
// horizon until six show the same place, a kaleidoscope with depth. The room also turns
// like a screw. Rings of sparks hold the mark, and each one flown through changes the
// shape. A click sends a wave through the towers; a right click or LB/RB go to the next
// shape, the wheel or triggers go faster. Music raises the towers and feeds the sparks.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI

    // Meters flown; the land comes round after a lap, with a ring every so many.
    readonly property real lap: 6656
    readonly property real apart: lap / 16
    property real stand: 40
    property real pace: 30
    property int ring: 0

    // The mirrors: how far floor and ceiling reach to each side (a right angle: all the
    // way) and how much the room turns. Each shape has both, and what came loose.
    readonly property var shapes: [[90, 0, 1], [30, 0, 0.6], [30, 170, 0.6], [90, 200, 1], [45, -110, 0.8]]
    property int shape: 0
    property real shut: Math.PI / 2
    property real turned: 0
    property real loose: 1
    property real roll: 0
    property real wave: 100
    property real rush: 0

    readonly property var world: ambient.kept("world", () => World.build())

    function change(step) { shape = (shape + step + shapes.length) % shapes.length; }
    function ease(from, to, dt, pace) { return from + (to - from) * (1 - Math.exp(-dt * pace)); }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 21
        onFire: scene.wave = 0
        onCycle: step => scene.change(step)
        onButton: scene.change(1)
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.wave = Math.min(100, scene.wave + dt);
            const want = 32 * (1 + 1.5 * Math.max(0, pilot.boost) + 0.8 * Math.min(0, pilot.boost)) + ambient.audio.energy * 16 + scene.rush * 60;
            scene.pace = scene.ease(scene.pace, want, dt, 1.4);
            scene.rush *= Math.exp(-dt * 1.3);
            scene.stand += scene.pace * dt;
            const passed = Math.floor(scene.stand / scene.apart);
            if (scene.stand >= scene.lap) scene.stand -= scene.lap;
            if (passed !== scene.ring) {
                scene.ring = passed % 16;
                scene.change(1);
                scene.rush = 1;
            }
            const to = scene.shapes[scene.shape];
            scene.shut = scene.ease(scene.shut, to[0] * Math.PI / 180, dt, 0.55);
            scene.turned = scene.ease(scene.turned, to[1] * Math.PI / 180, dt, 0.40);
            scene.loose = scene.ease(scene.loose, to[2], dt, 0.5);
            // The room itself turns about whoever flies, slowly, unless it lies flat.
            scene.roll = Math.sin(scene.time * 0.05) * 0.10 + Math.sin(scene.time * 0.031) * 0.55 * (1 - scene.shut / (Math.PI / 2));
        }
    }

    component Lit: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling
        property real time: scene.time
        property real light: themed.light
        property matrix4x4 spectrum: ambient.audio.spectrum
        property real kick: ambient.audio.kick
        property real energy: ambient.audio.energy
        property real stand: scene.stand
        property real deep: 100
        property real shut: scene.shut
        property real turned: scene.turned
        property real loose: scene.loose
        property real roll: scene.roll
        property real wave: scene.wave
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.blue
        property color hueC: themed.cyan
        property color hueR: themed.red
        property color hueY: themed.yellow
    }
    component Ring: Lit {
        readonly property real next: scene.apart - scene.stand % scene.apart
        property real size: 46
        property vector3d first: Qt.vector3d(0, 0, -next)
        property vector3d second: Qt.vector3d(0, 0, -next - scene.apart)
        depthDrawMode: Material.NeverDepthDraw
        sourceBlend: CustomMaterial.SrcAlpha
        destinationBlend: CustomMaterial.OneMinusSrcAlpha
    }
    component Shape: ProceduralMesh {
        property var parts: null
        positions: parts?.positions ?? []
        normals: parts?.normals ?? []
        indexes: parts?.indexes ?? []
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.75; adjustmentSaturation: 1.22; adjustmentContrast: 1.10; vignetteStrength: 16 }

        PerspectiveCamera {
            id: camera
            x: Math.sin(scene.time * 0.21) * 7 + pilot.steerX * 14
            y: Math.sin(scene.time * 0.17 + 1) * 5 + pilot.steerY * 11
            eulerRotation: Qt.vector3d(pilot.steerY * 6 + pilot.orbitY * 0.6 - Math.sin(scene.time * 0.17 + 1) * 1.5, -pilot.steerX * 10 - pilot.orbitX + Math.sin(scene.time * 0.21) * 3, -pilot.steerX * 8 + Math.sin(scene.time * 0.13) * 3)
            fieldOfView: Math.min(92, 58 * Math.max(1, Math.sqrt(1.3 * scene.height / Math.max(1, scene.width))) + scene.rush * 14)
            clipNear: 0.5
            clipFar: 4000
        }

        Model {
            source: "#Sphere"
            depthBias: 1e6
            position: camera.scenePosition
            scale: Qt.vector3d(30, 30, 30)
            materials: Lit {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }
        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: 2 * 42 * (scene.shut > 1.55 ? 92 : 92 + 64) }
            materials: Lit { vertexShader: "tower.vert"; fragmentShader: "tower.frag" }
        }
        Model {
            geometry: Shape { parts: scene.world.sheet }
            instancing: Copies { instanceCount: scene.shut > 1.55 ? 2 : 6 }
            materials: Lit { vertexShader: "land.vert"; fragmentShader: "land.frag" }
        }
        Model {
            geometry: Shape { parts: scene.world.rock }
            instancing: Copies { instanceCount: 52 }
            materials: Lit { vertexShader: "rock.vert"; fragmentShader: "rock.frag" }
        }
        Model {
            source: "#Rectangle"
            instancing: Copies { instanceCount: 2 }
            depthBias: -1e4
            materials: Ring {
                property TextureInput mask: TextureInput { texture: LogoMask {} }
                vertexShader: "ring.vert"
                fragmentShader: "ring.frag"
            }
        }
        Model {
            source: "#Rectangle"
            instancing: Copies { instanceCount: [240, 420, 640][view.quality] }
            depthBias: -2e4
            materials: Ring {
                destinationBlend: CustomMaterial.One
                vertexShader: "spark.vert"
                fragmentShader: "spark.frag"
            }
        }
    }
}
