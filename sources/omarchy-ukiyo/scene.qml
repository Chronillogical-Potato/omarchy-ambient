import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient

// A woodblock print that moves: flat color, cut lines and paper grain. A click
// or A raises a great wave on that side; the pointer or left stick stirs the
// petals and leans the picture; the sea gets rougher with the machine's load.
// Music throws rings off the sun, one for each band, and rocks the lanterns.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    property real swell: 1
    property real blown: 0
    // Seconds since the great wave began to rise.
    property real rising: 40
    property real side: 1
    property vector3d wave: Qt.vector3d(-60, 0, 1)
    // Froth left where it broke.
    property vector2d spill: Qt.vector2d(0, 0)
    // In the picture's own plane: where the sun stands and how large it is.
    property vector3d sun: Qt.vector3d(0.17, 0.215, 0.165)

    readonly property vector3d aim: {
        const tall = Math.tan(camera.fieldOfView * Math.PI / 360);
        const wide = tall * scene.width / Math.max(1, scene.height);
        return camera.forward.plus(camera.right.times(pilot.steerX * wide))
                     .plus(camera.up.times(pilot.steerY * tall)).normalized();
    }

    function rise(from) {
        // One at a time: it has to fall before the next can rise.
        if (rising < 8.5) return;
        side = from <= 0 ? 1 : -1;
        rising = 0;
    }
    function ease(a, b, x) {
        const t = Math.max(0, Math.min(1, (x - a) / (b - a)));
        return t * t * (3 - 2 * t);
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 17
        onFire: (x, y) => scene.rise(x)
        onCycle: step => scene.rise(step)
        onButton: scene.rise(-scene.side)
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) {
                scene.time -= scene.loop;
            }
            scene.rising += dt;
            const want = 0.75 + ambient.load.cpu * 0.7 + Math.max(0, pilot.boost) * 0.7 + ambient.audio.energy * 0.7;
            scene.swell += (want - scene.swell) * (1 - Math.exp(-dt * 0.5));
            // 64 widths of the petals' room (190, petal.vert), where every one of them is back in its place.
            scene.blown = (scene.blown + dt * (5 + 12 * ambient.audio.energy + 16 * pilot.boost + 9 * pilot.steerX * pilot.manual) + 12160) % 12160;
            const t = scene.rising;
            const tall = 37 * scene.ease(0, 4, t) * (1 - scene.ease(6.2, 8.4, t));
            scene.wave = Qt.vector3d(scene.side * (-74 + Math.min(t, 9) * 4.2), tall, scene.side);
            scene.spill = Qt.vector2d(scene.side * -22, scene.ease(7, 8.4, t) * (1 - scene.ease(9.5, 14, t)));
        }
    }

    component Ink: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        property real time: scene.time % 131072
        property real light: themed.light
        property real tallness: view.explicitTextureHeight
        property real kick: ambient.audio.kick
        property matrix4x4 spectrum: ambient.audio.spectrum
        property color sky: themed.background
        property color ink: themed.foreground
        // The sea and sky of a print are blue in any theme.
        property color hueA: themed.blue
        property color hueB: themed.magenta
        property color hueC: themed.cyan
        property color hueD: themed.yellow
        property color hueE: themed.red
    }
    component Water: Ink {
        property vector3d wave: scene.wave
        property vector2d spill: scene.spill
        property vector3d sun: scene.sun.plus(Qt.vector3d(0, 0, ambient.audio.kick * 0.011))
        property real swell: scene.swell
    }
    component Wood: Ink {
        property real outline: 0
        property real bend: 0
        property real dark: 0
        property real plaque: 0
        property vector3d middle: gate.position
        property TextureInput mask: TextureInput { texture: LogoMask {} }
        vertexShader: "wood.vert"
        fragmentShader: "wood.frag"
    }
    // A beam or post and the ink line around it.
    component Beam: Node {
        id: beam
        property string shape: "#Cube"
        property vector3d size
        property real sweep: 0
        property real black: 0
        property real sign: 0
        Model {
            source: beam.shape
            scale: beam.size.times(0.01)
            materials: Wood { bend: beam.sweep; dark: beam.black; plaque: beam.sign }
        }
        Model {
            source: beam.shape
            scale: beam.size.times(0.01)
            materials: Wood { bend: beam.sweep; outline: 0.28; cullMode: Material.FrontFaceCulling }
        }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.45; vignetteEnabled: false }

        PerspectiveCamera {
            id: camera
            x: Math.sin(scene.time * 0.06) * 5 + pilot.steerX * 7
            y: 13.5 + Math.sin(scene.time * 0.4) * 0.6 + pilot.steerY * 3
            z: 92 - pilot.boost * 22
            eulerRotation: Qt.vector3d(3.2 + pilot.steerY * 2.5 - pilot.orbitY * 0.15,
                                       -pilot.steerX * 4 - Math.sin(scene.time * 0.06) * 1.5 - pilot.orbitX * 0.25,
                                       Math.sin(scene.time * 0.31) * 0.5)
            fieldOfView: 46
            clipNear: 1
            clipFar: 4000
        }

        Model {
            source: "#Sphere"
            depthBias: 1e6
            position: camera.scenePosition
            scale: Qt.vector3d(30, 30, 30)
            materials: Water {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }
        Model {
            geometry: PlaneGeometry {
                width: 100
                height: 100
                plane: PlaneGeometry.XZ
                meshResolution: [Qt.size(150, 90), Qt.size(230, 140), Qt.size(320, 190)][view.quality]
            }
            instancing: Copies { instanceCount: 1 }
            materials: Water {
                cullMode: Material.NoCulling
                vertexShader: "sea.vert"
                fragmentShader: "sea.frag"
            }
        }

        Node {
            id: gate
            position: Qt.vector3d(17, 0, -14)
            Beam { shape: "#Cylinder"; position: Qt.vector3d(-13, 14, 0); size: Qt.vector3d(3.2, 34, 3.2); eulerRotation.z: -2 }
            Beam { shape: "#Cylinder"; position: Qt.vector3d(13, 14, 0); size: Qt.vector3d(3.2, 34, 3.2); eulerRotation.z: 2 }
            Beam { position: Qt.vector3d(0, 24, 0); size: Qt.vector3d(35, 2.2, 1.7) }
            Beam { position: Qt.vector3d(0, 31.6, 0); size: Qt.vector3d(40, 2.0, 3.0); sweep: 0.0042 }
            Beam { position: Qt.vector3d(0, 33.7, 0); size: Qt.vector3d(45, 2.0, 4.2); sweep: 0.0042; black: 1 }
            Beam { position: Qt.vector3d(0, 27.9, 0.6); size: Qt.vector3d(6.6, 6.8, 1.4); sign: 1 }
        }

        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: [14, 20, 26][view.quality] }
            materials: Water {
                property TextureInput mask: TextureInput { texture: LogoMask {} }
                vertexShader: "lamp.vert"
                fragmentShader: "lamp.frag"
            }
        }
        Model {
            geometry: ProceduralMesh {
                // Neck, body and tail, and two wings of two panels each.
                positions: [Qt.vector3d(2.1, 0.1, 0), Qt.vector3d(0.5, 0.12, 0.16), Qt.vector3d(0.5, 0.12, -0.16), Qt.vector3d(-1.3, 0, 0),
                    Qt.vector3d(0.6, 0, 0.1), Qt.vector3d(-0.4, 0, 0.1), Qt.vector3d(0.75, 0, 1.2), Qt.vector3d(-0.3, 0, 1.2), Qt.vector3d(-0.1, 0, 2.5),
                    Qt.vector3d(0.6, 0, -0.1), Qt.vector3d(-0.4, 0, -0.1), Qt.vector3d(0.75, 0, -1.2), Qt.vector3d(-0.3, 0, -1.2), Qt.vector3d(-0.1, 0, -2.5)]
                normals: positions.map(() => Qt.vector3d(0, 1, 0))
                indexes: [0, 1, 2, 1, 3, 2, 4, 5, 6, 5, 7, 6, 6, 7, 8, 9, 10, 11, 10, 12, 11, 11, 12, 13]
            }
            instancing: Copies { instanceCount: 9 }
            materials: Ink { cullMode: Material.NoCulling; vertexShader: "crane.vert"; fragmentShader: "crane.frag" }
        }
        Model {
            source: "#Rectangle"
            instancing: Copies { instanceCount: 260 + [240, 440, 700][view.quality] }
            materials: Water {
                cullMode: Material.NoCulling
                property vector3d eye: camera.scenePosition
                property vector3d aim: scene.aim
                property real hand: 0.2 + 0.8 * pilot.manual
                property real blown: scene.blown
                vertexShader: "petal.vert"
                fragmentShader: "petal.frag"
            }
        }
    }

    // The maker's seal: the mark, cut out of red.
    Rectangle {
        id: seal
        readonly property real cell: Math.max(2, Math.round(scene.height / 330))
        width: cell * 21
        height: width
        radius: cell * 1.6
        color: themed.red
        opacity: 0.92
        rotation: -1.5
        antialiasing: true
        layer.enabled: true
        layer.smooth: true
        layer.textureSize: Qt.size(width * 2, height * 2)
        anchors { horizontalCenter: signature.horizontalCenter; top: signature.bottom; topMargin: cell * 5 }
        Repeater {
            model: [[0, 0, 15, 1], [0, 0, 1, 15], [14, 0, 1, 15], [0, 14, 8, 1], [9, 14, 6, 1], [7, 0, 1, 3], [2, 2, 6, 1],
                [11, 2, 2, 1], [2, 2, 1, 11], [12, 2, 1, 11], [0, 7, 3, 1], [2, 12, 11, 1], [7, 12, 1, 3]]
            Rectangle {
                required property var modelData
                x: (modelData[0] + 3) * seal.cell
                y: (modelData[1] + 3) * seal.cell
                width: modelData[2] * seal.cell
                height: modelData[3] * seal.cell
                color: themed.light > 0.5 ? "#ffffff" : themed.background
            }
        }
    }
    // Omakase, the word Omarchy starts with, signed above the seal.
    Column {
        id: signature
        readonly property string face: Qt.fontFamilies().find(f => /(Serif|Mincho).*(CJK JP|JP)|Mincho/.test(f))
            ?? Qt.fontFamilies().find(f => /CJK JP|Sans JP|Gothic/.test(f)) ?? ""
        visible: face !== ""
        anchors { right: parent.right; top: parent.top; rightMargin: scene.height * 0.075; topMargin: scene.height * 0.09 }
        Repeater {
            model: ["お", "ま", "か", "せ"]
            Text {
                required property string modelData
                text: modelData
                color: themed.foreground
                opacity: 0.85
                font { family: parent.face; pixelSize: seal.cell * 11; bold: true }
            }
        }
    }
}
