import QtQuick
import QtQuick3D
import Omarchy.Ambient

// A metropolis whose street plan is the Omarchy mark. The pointer or left stick
// flies around it and raises the blocks it passes over; a click or A cuts the
// power, and the lights come back block by block. A busy machine leaves more
// office windows lit. With music the skyline is the equalizer.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    // An upright screen opens the lens until the mark fits across it; from further off it would be in the haze.
    readonly property real back: Math.max(1, Math.min(2.6, 1.45 * height / Math.max(1, width)))
    property real busy: 0
    // The blackout: x, z, when it started.
    property vector3d outage: Qt.vector3d(0, 0, -100)
    readonly property int rows: [66, 78, 96][view.quality]

    readonly property real azimuth: Math.sin(time * 0.047) * 0.62 + pilot.steerX * 0.5 + pilot.orbitX * 0.017
    readonly property real elevation: Math.max(0.12, Math.min(1.35,
        0.54 + Math.sin(time * 0.061 + 0.6) * 0.27 + pilot.steerY * 0.34 + pilot.orbitY * 0.012))

    // Where the pointer's ray meets the ground.
    readonly property vector3d touch: {
        const from = camera.scenePosition;
        const tall = Math.tan(camera.fieldOfView * Math.PI / 360);
        const wide = tall * scene.width / Math.max(1, scene.height);
        const dir = camera.forward.plus(camera.right.times(pilot.steerX * wide)).plus(camera.up.times(pilot.steerY * tall));
        const reach = dir.y < -0.02 ? Math.min(1200, -from.y / dir.y) : 1200;
        return from.plus(dir.times(reach));
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 17
        onFire: scene.outage = Qt.vector3d(scene.touch.x, scene.touch.z, scene.time)
        onCycle: scene.outage = Qt.vector3d(0, 0, scene.time)
        onButton: scene.outage = Qt.vector3d(0, 0, scene.time)
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt * (1 + pilot.boost * 0.6);
            if (scene.time >= scene.loop) {
                scene.time -= scene.loop;
                scene.outage = Qt.vector3d(scene.outage.x, scene.outage.y, Math.max(-1e4, scene.outage.z - scene.loop));
            }
            scene.busy += (Math.min(1, ambient.load.cpu + ambient.audio.energy * 0.35) - scene.busy) * (1 - Math.exp(-dt * 0.8));
        }
    }

    component Lit: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        property real time: scene.time
        property real light: themed.light
        property real busy: scene.busy
        property real kick: ambient.audio.kick
        property matrix4x4 spectrum: ambient.audio.spectrum
        property real rows: scene.rows
        property vector3d touch: scene.touch
        property real touching: 0.3 + pilot.manual * 0.7
        property vector3d outage: scene.outage
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.accent
        property color hueB: themed.magenta
        property color hueC: themed.cyan
        property color hueD: themed.yellow
        property color hueE: themed.red
        property TextureInput mask: TextureInput { texture: LogoMask {} }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 1.1 }

        Node {
            y: 14
            eulerRotation.y: scene.azimuth * 180 / Math.PI
            Node {
                eulerRotation.x: -scene.elevation * 180 / Math.PI
                PerspectiveCamera {
                    id: camera
                    z: 690 - Math.max(0, pilot.boost) * 270 - pilot.boost * 40 + Math.sin(scene.time * 0.083) * 50
                    eulerRotation.x: (1 - scene.elevation) * 5
                    fieldOfView: Math.atan(Math.tan((23 + pilot.boost * 5) * Math.PI / 180) * scene.back) * 360 / Math.PI
                    clipNear: 5
                    clipFar: 9000
                }
            }
        }

        // The sky, with the mark cast on the clouds.
        Model {
            source: "#Sphere"
            depthBias: 1e6
            scale: Qt.vector3d(60, 60, 60)
            position: camera.scenePosition
            materials: Lit {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }

        // The ground between the blocks.
        Model {
            source: "#Rectangle"
            eulerRotation.x: -90
            scale: Qt.vector3d(40, 40, 1)
            materials: Lit {
                vertexShader: "ground.vert"
                fragmentShader: "ground.frag"
            }
        }

        // The buildings.
        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: 120 * scene.rows }
            materials: Lit {
                vertexShader: "tower.vert"
                fragmentShader: "tower.frag"
            }
        }

        // The traffic.
        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: [900, 1700, 2600][view.quality] }
            materials: Lit {
                vertexShader: "car.vert"
                fragmentShader: "car.frag"
            }
        }

        // Searchlights from the roofs.
        Repeater3D {
            model: 4
            Node {
                id: beam
                required property int index
                position: Qt.vector3d(index % 2 ? 210 : -210, 58, index < 2 ? -210 : 210)
                eulerRotation.x: Math.sin(scene.time * 0.31 + index * 1.7) * 24
                eulerRotation.z: Math.cos(scene.time * 0.23 + index * 2.3) * 24
                Model {
                    source: "#Cone"
                    y: 260
                    // Point down: the lamp is the tip.
                    eulerRotation.x: 180
                    pivot: Qt.vector3d(0, 50, 0)
                    position: Qt.vector3d(0, 0, 0)
                    scale: Qt.vector3d(0.75, 5.6, 0.75)
                    materials: Lit {
                        property real which: beam.index
                        cullMode: Material.BackFaceCulling
                        depthDrawMode: Material.NeverDepthDraw
                        sourceBlend: CustomMaterial.SrcAlpha
                        destinationBlend: CustomMaterial.One
                        vertexShader: "beam.vert"
                        fragmentShader: "beam.frag"
                    }
                }
            }
        }
    }
}
