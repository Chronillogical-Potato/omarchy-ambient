import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "tree.js" as Tree

// A cherry tree over still water. It opens its blossoms when the scene starts;
// a click or A calls up a gust that takes petals off the tree and draws the
// mark with them across the moon, and the next one scatters it. The pointer or
// left stick stirs the petals, the triggers blow the wind. Music opens and lights
// the blossoms band by band, swings the lanterns and lights the moon's halo.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    property real bloom: 0
    property real wind: 0
    property real blown: 0
    property real bare: 0
    property real gather: 0
    property bool drawing: false
    // Seconds the mark has been up, or since it last was.
    property real held: 0

    property var tree: ({})
    readonly property vector3d moonway: Qt.vector3d(0.29, 0.27, -0.92).normalized()

    readonly property vector3d aim: {
        const tall = Math.tan(camera.fieldOfView * Math.PI / 360);
        const wide = tall * scene.width / Math.max(1, scene.height);
        return camera.forward.plus(camera.right.times(pilot.steerX * wide))
                     .plus(camera.up.times(pilot.steerY * tall)).normalized();
    }

    function gust() {
        drawing = !drawing;
        held = 0;
        wind = 1.6;
    }

    Component.onCompleted: tree = ambient.kept("tree", () => Tree.grow(1.9))

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 0
        onFire: scene.gust()
        onCycle: scene.bare = 1
        onButton: { scene.bare = 1; scene.wind = 1.6; }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.held += dt;
            scene.bloom = Math.min(1, scene.bloom + dt / 7);
            // By itself: up for nine seconds, away for fourteen.
            if (scene.held > (scene.drawing ? 9 : 14)) scene.gust();
            scene.gather = Math.max(0, Math.min(1, scene.gather + (scene.drawing ? dt / 4.5 : -dt / 2.8)));
            const want = 0.15 + ambient.load.cpu * 0.5 + Math.max(0, pilot.boost) * 1.4 + ambient.audio.energy * 0.3;
            scene.wind += (want - scene.wind) * (1 - Math.exp(-dt * 0.6));
            scene.blown += (scene.wind * 14 - scene.blown) * (1 - Math.exp(-dt * 0.5));
            // What the wind took grows back.
            const taken = scene.drawing ? 0.42 : 0;
            scene.bare += (taken - scene.bare) * (1 - Math.exp(-dt * (scene.drawing ? 0.7 : 0.22)));
        }
    }

    component Leafy: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        property real time: scene.time
        property real light: themed.light
        property real wind: scene.wind
        property real kick: ambient.audio.kick
        property matrix4x4 spectrum: ambient.audio.spectrum
        property real bass: ambient.audio.bass
        property real flip: 0
        property vector4d place: Qt.vector4d(0, 0, 0, 1)
        // Where the moon is and half its width as an angle.
        property vector4d moon: Qt.vector4d(scene.moonway.x, scene.moonway.y, scene.moonway.z, 0.175)
        property color sky: themed.background
        property color ink: themed.foreground
        // Magenta alone is violet in many themes; cherry blossoms are pink.
        property color hueB: Qt.rgba(themed.magenta.r * 0.45 + themed.red.r * 0.55, themed.magenta.g * 0.45 + themed.red.g * 0.55, themed.magenta.b * 0.45 + themed.red.b * 0.55, 1)
        property color hueC: themed.cyan
        property color hueD: themed.yellow
        property color hueE: themed.green
        property color hueF: themed.red
    }

    component Shape: ProceduralMesh {
        property var parts: null
        positions: parts?.positions ?? []
        normals: parts?.normals ?? []
        uv0s: parts?.uv0s ?? []
        uv1s: parts?.uv1s ?? []
        indexes: parts?.indexes ?? []
    }

    // The tree and all around it, once upright and once in the water.
    component Garden: Node {
        id: garden
        property real flip: 0
        // Where it stands, and its size: a negative one mirrors it.
        property vector4d place: Qt.vector4d(0, 0, 0, 1)
        property bool alone: false
        Model {
            visible: !garden.alone
            y: -2.5
            source: "#Sphere"
            scale: Qt.vector3d(0.62, 0.13, 0.40)
            materials: Leafy { flip: garden.flip; cullMode: Material.NoCulling; vertexShader: "isle.vert"; fragmentShader: "isle.frag" }
        }
        Model {
            geometry: wood
            instancing: Copies { instanceCount: 1 }
            materials: Leafy { flip: garden.flip; place: garden.place; cullMode: Material.NoCulling; vertexShader: "wood.vert"; fragmentShader: "wood.frag" }
        }
        Model {
            geometry: blossom
            instancing: Copies { instanceCount: 1 }
            materials: Leafy {
                flip: garden.flip
                place: garden.place
                cullMode: Material.NoCulling
                property real bloom: scene.bloom
                property real bare: scene.bare
                property real thick: 1.0
                vertexShader: "bloom.vert"
                fragmentShader: "bloom.frag"
            }
        }
        Model {
            source: "#Rectangle"
            visible: !garden.alone
            instancing: Copies { instanceCount: [900, 1500, 2200][view.quality] }
            materials: Leafy {
                flip: garden.flip
                cullMode: Material.NoCulling
                property real blown: scene.blown
                property real gather: scene.gather
                property real hand: 0.15 + 0.85 * pilot.manual
                property real cell: 1.42
                property vector3d eye: camera.scenePosition
                property vector3d aim: scene.aim
                property vector3d center: camera.scenePosition.plus(scene.moonway.times(100))
                vertexShader: "petal.vert"
                fragmentShader: "petal.frag"
            }
        }
        Repeater3D {
            // Every so many of the low twigs carries a lantern.
            model: garden.alone ? [] : (scene.tree.hooks ?? []).filter((p, n, all) => n % Math.max(1, Math.floor(all.length / 5)) === 0).slice(0, 5)
            Node {
                id: lantern
                required property var modelData
                Repeater3D {
                    model: 2
                    Model {
                        required property int index
                        source: "#Cylinder"
                        instancing: Copies { instanceCount: 1 }
                        materials: Leafy {
                            flip: garden.flip
                            property vector3d hook: lantern.modelData
                            property real cord: index
                            property TextureInput mask: TextureInput { texture: LogoMask {} }
                            cullMode: Material.NoCulling
                            vertexShader: "lantern.vert"
                            fragmentShader: "lantern.frag"
                        }
                    }
                }
            }
        }
    }

    GovernedView {
        id: view
        // One mesh each for every tree in the picture.
        Shape { id: wood; parts: scene.tree.wood }
        Shape { id: blossom; parts: scene.tree.bloom }

        environment: Lens { colors: themed; quality: view.quality; glow: 0.6 }

        PerspectiveCamera {
            id: camera
            readonly property vector3d home: Qt.vector3d(9, 9.5, 86)
            x: home.x + Math.sin(scene.time * 0.05) * 5 + pilot.steerX * 7 + pilot.orbitX * 0.4
            y: home.y + Math.sin(scene.time * 0.07) * 1.5 + pilot.steerY * 5
            z: home.z - pilot.boost * 22
            eulerRotation: Qt.vector3d(6 + pilot.steerY * 2.0, -pilot.steerX * 4 - Math.sin(scene.time * 0.05) * 2.0, 0)
            fieldOfView: 47
            clipNear: 1
            clipFar: 4000
        }

        Model {
            source: "#Sphere"
            depthBias: 1e6
            position: camera.scenePosition
            scale: Qt.vector3d(30, 30, 30)
            materials: Leafy {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                property int detail: view.quality
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }
        Garden {}
        Garden { flip: 1; visible: view.quality > 0 }
        // Another one nearer, of which only the outer branches are in the picture.
        Garden { alone: true; place: Qt.vector4d(Math.max(63, 36 * scene.width / Math.max(1, scene.height)), -2.5, 36, -1) }
    }
}
