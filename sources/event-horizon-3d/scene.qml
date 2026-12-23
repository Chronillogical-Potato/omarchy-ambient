import QtQuick
import QtQuick3D
import Omarchy.Ambient

// A black hole traced ray by ray (gravity.frag), and what falls to it: every
// rock is the Omarchy mark, too small to tell from afar and plain to see when one
// drifts by the camera. The pointer or left stick orbits, the wheel or RT falls
// closer, and a click or A throws a rock in: the tide draws it out, the disk
// flares and the poles erupt. Music burns in the disk, its bass by the hole and
// its treble at the rim, and drives the jets.
//
// Lengths are in Schwarzschild radii; the 3D world is 10 times that.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    property real spin: 0
    property real flare: 0
    // Radius of the shock running out through the disk.
    property real shock: 100
    property real jets: 0.12
    property real lean: 0
    property real leanGoal: 0

    // The rock thrown in: 0 for none, then 0..1 along its way.
    property real fall: 0
    property real fallFrom: 0
    property vector3d fallAt: Qt.vector3d(0, 0, 0)

    // Where the camera is around the hole, in radians.
    readonly property real azimuth: Math.sin(time * 0.05) * 0.5 + pilot.steerX * 0.55 + pilot.orbitX * 0.017
    readonly property real elevation: 0.17 + Math.sin(time * 0.071 + 1) * 0.09 + pilot.steerY * 0.26 + pilot.orbitY * 0.012

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 15
        onFire: if (scene.fall === 0) {
            scene.fall = 0.001;
            scene.fallFrom = scene.azimuth;
        }
        onCycle: step => scene.leanGoal += step * 0.35
        onButton: scene.jets = 1
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) {
            if (strength > 0.55 && scene.shock > 17) scene.shock = 2;
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) {
                scene.time -= scene.loop;
            }
            scene.spin = (scene.spin + dt * (1 + ambient.audio.energy * 0.9 + ambient.load.cpu * 1.5 + scene.flare * 1.6)) % scene.loop;
            scene.flare *= Math.exp(-dt * 0.75);
            scene.shock = Math.min(100, scene.shock + dt * 7.5);
            scene.jets += (0.12 + ambient.load.cpu * 0.3 - scene.jets) * (1 - Math.exp(-dt * 0.55));
            scene.lean += (scene.leanGoal - scene.lean) * (1 - Math.exp(-dt * 1.6));

            if (scene.fall > 0) {
                // In from beside the camera and down across the near side.
                scene.fall += dt / 4.2;
                const f = Math.min(1, scene.fall), r = 15.3 * Math.pow(1 - f, 0.9) + 1.2;
                const a = scene.fallFrom + 0.35 - Math.pow(f, 2.5) * 2.2;
                scene.fallAt = Qt.vector3d(Math.sin(a) * r * 10, (3.4 * (1 - f) + 0.1) * 10, Math.cos(a) * r * 10);
                if (f >= 1) {
                    scene.fall = 0;
                    scene.flare = 1;
                    scene.shock = 2;
                    scene.jets = 1;
                }
            }
        }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 1.15 }

        Node {
            eulerRotation.y: scene.azimuth * 180 / Math.PI
            Node {
                eulerRotation.x: -scene.elevation * 180 / Math.PI
                PerspectiveCamera {
                    id: camera
                    z: 208 - pilot.boost * 85 + Math.sin(scene.time * 0.09) * 14
                    eulerRotation.z: -9 + Math.sin(scene.time * 0.06) * 7 + scene.lean * 57
                    fieldOfView: 48 + Math.max(0, pilot.boost) * 16
                    clipNear: 1
                    clipFar: 9000
                }
            }
        }

        component Space: CustomMaterial {
            shadingMode: CustomMaterial.Unshaded
            property real time: scene.time
            property real spin: scene.spin
            property real light: themed.light
            property real flare: Math.min(1.2, scene.flare + ambient.audio.kick * 0.22)
            property real shock: scene.shock
            property real kick: ambient.audio.kick
            property matrix4x4 spectrum: ambient.audio.spectrum
            property color sky: themed.background
            property color ink: themed.foreground
            property color hueA: themed.accent
            property color hueB: themed.magenta
            property color hueC: themed.cyan
            property color hueD: themed.yellow
            property color hueE: themed.red
        }

        // Everything light can reach, seen from inside a sphere around the eye.
        Model {
            source: "#Sphere"
            scale: Qt.vector3d(60, 60, 60)
            position: camera.scenePosition
            depthBias: 1e6
            materials: Space {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                property int steps: [70, 110, 170][view.quality]
                property real jets: Math.min(1.2, scene.jets + ambient.audio.kick * 0.55 + ambient.audio.bass * 0.35)
                vertexShader: "gravity.vert"
                fragmentShader: "gravity.frag"
            }
        }

        component Rock: Space {
            // 0 the belt, 1 the few that pass by the camera, 2 the one thrown in.
            property int kind: 0
            property real fall: scene.fall
            property vector3d fallAt: scene.fallAt
            property vector3d eyeRight: camera.right
            vertexShader: "rubble.vert"
            fragmentShader: "rubble.frag"
        }

        LogoGeometry { id: beveledRock; depth: 1.5; bevel: 0.16 }
        Model {
            geometry: LogoGeometry { plain: true; depth: 1.8 }
            instancing: Copies { instanceCount: [350, 700, 1200][view.quality] }
            materials: Rock {}
        }
        Model {
            geometry: beveledRock
            instancing: Copies { instanceCount: [14, 20, 26][view.quality] }
            materials: Rock { kind: 1 }
        }
        Model {
            visible: scene.fall > 0
            geometry: beveledRock
            instancing: Copies { instanceCount: 1 }
            materials: Rock { kind: 2 }
        }
    }
}
