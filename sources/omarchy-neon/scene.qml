import QtQuick
import QtQuick3D
import Omarchy.Ambient

// The Omarchy sign on a brick wall over a wet street, still on when everything
// else has closed. The pointer or left stick looks around and carries a lamp; a
// click or A shorts the sign out; a busy machine makes it rain harder. With music
// every letter burns to a band of it, and there is a party behind the door.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    // An upright screen steps back and opens the lens until the sign fits across it.
    readonly property real back: Math.max(1, Math.min(2.6, 1.45 * height / Math.max(1, width)))
    property real rain: 0.5
    // The short circuit: 1 when it goes, easing to 0 as the tubes strike again.
    property real fault: 0
    property real flash: 0
    property real thunder: 14
    // How bright each letter burns, the last one being the small sign.
    property var tubes: [1, 1, 1, 1, 1, 1, 1, 1]
    // The headlights of a passing car: where along the street, -1 for none.
    property real car: -1
    property real nextCar: 5

    // Sparks fall from here.
    property vector3d sparkAt: Qt.vector3d(0, 40, 2)
    property real sparked: -100

    readonly property vector3d touch: {
        // Where the pointer's ray meets the wall.
        const from = camera.scenePosition;
        const tall = Math.tan(camera.fieldOfView * Math.PI / 360);
        const wide = tall * scene.width / Math.max(1, scene.height);
        const dir = camera.forward.plus(camera.right.times(pilot.steerX * wide)).plus(camera.up.times(pilot.steerY * tall));
        return from.plus(dir.times(dir.z < -0.05 ? Math.min(400, -from.z / dir.z) : 400));
    }

    function short_(x, y) {
        fault = 1;
        sparkAt = Qt.vector3d(Math.max(-62, Math.min(62, x)), Math.max(30, Math.min(56, y)), 2);
        sparked = time;
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 21
        onFire: scene.short_(scene.touch.x, scene.touch.y)
        onCycle: scene.thunder = 0
        onButton: scene.thunder = 0
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) {
                scene.time -= scene.loop;
                scene.sparked = Math.max(-1e4, scene.sparked - scene.loop);
            }
            const t = scene.time;
            const want = Math.min(1, 0.4 + ambient.load.cpu * 0.6 + Math.max(0, pilot.boost) * 0.6);
            scene.rain += (want - scene.rain) * (1 - Math.exp(-dt * 0.7));
            scene.fault = Math.max(0, scene.fault - dt / 2.6);
            scene.flash *= Math.exp(-dt * 5);
            scene.thunder -= dt;
            if (scene.thunder <= 0) {
                // Two strokes, close together.
                scene.flash = 1;
                scene.thunder = scene.thunder > -1 && Math.random() < 0.5 ? 0.13 : 16 + Math.random() * 20;
            }
            if (scene.car >= 0) {
                scene.car += dt / 4.5;
                if (scene.car > 1) { scene.car = -1; scene.nextCar = 9 + Math.random() * 14; }
            } else if ((scene.nextCar -= dt) <= 0) scene.car = 0;

            // Old tubes: each letter hums, and one of them is about to go.
            const next = [];
            for (let n = 0; n < 8; ++n) {
                let v = 0.94 + 0.06 * Math.sin(t * 14 + n * 2);
                if (n === 4 && Math.sin(t * 0.9) + Math.sin(t * 2.3) > 1.35) v = 0.62 + 0.38 * Math.sin(t * 13) * Math.sin(t * 5.3);
                // After a short they strike again one by one.
                // Each letter has a band, the small sign has the beat.
                const heard = n < 7 ? 0.40 + ambient.audio.band(1 + n * 2) * 1.4 : 0.45 + ambient.audio.kick * 1.1;
                v *= 1 + (heard - 1) * Math.min(1, ambient.audio.energy * 5) * 0.85;
                const back = 1 - scene.fault, own = 0.25 + ((n * 5) % 8) * 0.08;
                if (scene.fault > 0) v = back < own ? 0.02 : back < own + 0.14 ? 0.15 + (back - own) / 0.14 : v;
                next.push(v);
            }
            scene.tubes = next;
        }
    }

    component Lit: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        property real time: scene.time
        property real light: themed.light
        property real rain: scene.rain
        property real kick: ambient.audio.kick
        property matrix4x4 spectrum: ambient.audio.spectrum
        property real flash: scene.flash
        property real car: scene.car
        property vector4d tubesA: Qt.vector4d(scene.tubes[0], scene.tubes[1], scene.tubes[2], scene.tubes[3])
        property vector4d tubesB: Qt.vector4d(scene.tubes[4], scene.tubes[5], scene.tubes[6], scene.tubes[7])
        property vector3d touch: scene.touch
        property real touching: pilot.manual
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.accent
        property color hueB: themed.magenta
        property color hueC: themed.cyan
        property color hueD: themed.yellow
        property color hueE: themed.red
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.75 }

        Node {
            y: 27
            eulerRotation.y: Math.sin(scene.time * 0.07) * 13 + pilot.steerX * -13 + pilot.orbitX * 0.6
            Node {
                eulerRotation.x: 2 + Math.sin(scene.time * 0.053) * 3 + pilot.steerY * 7 + pilot.orbitY * 0.3
                PerspectiveCamera {
                    id: camera
                    x: Math.sin(scene.time * 0.041) * 9
                    y: -4
                    z: (122 - pilot.boost * 34) * Math.sqrt(scene.back)
                    fieldOfView: Math.atan(Math.tan(24 * Math.PI / 180) * Math.sqrt(scene.back)) * 360 / Math.PI
                    clipNear: 1
                    clipFar: 3000
                }
            }
        }

        // Wall, street and sky, worked out ray by ray around the eye.
        Model {
            source: "#Sphere"
            position: camera.scenePosition
            scale: Qt.vector3d(20, 20, 20)
            materials: Lit {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                property int detail: view.quality
                property TextureInput name: TextureInput { texture: LogoSdf { mark: "wordmark" } }
                property TextureInput halo: TextureInput { texture: LogoMask { mark: "wordmark" } }
                property TextureInput icon: TextureInput { texture: LogoSdf {} }
                property TextureInput iconHalo: TextureInput { texture: LogoMask {} }
                vertexShader: "alley.vert"
                fragmentShader: "alley.frag"
            }
        }

        // The rain, and the sparks when the sign shorts.
        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: [700, 1500, 2600][view.quality] }
            materials: Lit {
                sourceBlend: CustomMaterial.SrcAlpha
                destinationBlend: CustomMaterial.One
                depthDrawMode: Material.NeverDepthDraw
                property vector3d eye: camera.scenePosition
                vertexShader: "rain.vert"
                fragmentShader: "rain.frag"
            }
        }
        Model {
            source: "#Cube"
            visible: scene.time - scene.sparked < 2.4
            instancing: Copies { instanceCount: 160 }
            materials: Lit {
                property vector3d from: scene.sparkAt
                property real age: scene.time - scene.sparked
                vertexShader: "spark.vert"
                fragmentShader: "spark.frag"
            }
        }
    }
}
