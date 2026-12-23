import QtQuick
import QtQuick3D
import Omarchy.Ambient

// One swarm of cubes flying from shape to shape. The pointer or left stick
// parts it like a hand through water; a click or A sets off a blast and the
// next shape; LB/RB or a right click step through them. With music every cube
// dances to a band of its own, and the desktop shape draws the spectrum.
Item {
    id: scene

    // The order shapes come up in, by their number in swarm.vert. The mark
    // returns between the others: it is what the swarm is.
    readonly property var show: [0, 1, 2, 0, 4, 5, 0, 3, 1, 6]
    property int step: 0
    property int from: 7
    property int to: 0
    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    property real morph: 0.3
    property real held: 0
    property real blast: 0
    property real turn: 0
    property real beat: 0

    function go(by) {
        from = to;
        step = (step + by + show.length) % show.length;
        to = show[step];
        morph = 0;
        held = 0;
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 0
        onFire: {
            scene.blast = 1;
            scene.go(1);
        }
        onCycle: by => scene.go(by)
        onButton: scene.blast = 1
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.morph = Math.min(1, scene.morph + dt / 3.4);
            scene.held += dt;
            scene.blast *= Math.exp(-dt * 1.5);
            scene.beat += ((0.3 + ambient.load.cpu) - scene.beat) * (1 - Math.exp(-dt));
            scene.turn += dt * (1 + pilot.boost * 4);
            if (scene.held > 8.5) scene.go(1);
        }
    }

    GovernedView {
        id: view

        environment: Lens { colors: themed; quality: view.quality }

        Node {
            eulerRotation.y: Math.sin(scene.turn * 0.21) * 26 + pilot.steerX * -16 + pilot.orbitX
            eulerRotation.x: Math.sin(scene.turn * 0.17 + 1) * 9 + pilot.steerY * 10 + pilot.orbitY
            PerspectiveCamera {
                id: camera
                z: 400 - pilot.boost * 110 + Math.sin(scene.time * 0.13) * 20 + scene.blast * 60
                eulerRotation.z: Math.sin(scene.time * 0.19) * 2.5
                fieldOfView: 50 + pilot.boost * 14
                clipNear: 5
                clipFar: 6000
            }
        }

        Nebula { colors: themed; time: scene.time; flash: Math.min(1, scene.blast + ambient.audio.kick * 0.22) }

        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: [5000, 8500, 12000][view.quality] }
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                property real time: scene.time
                property real light: themed.light
                property real count: [5000, 8500, 12000][view.quality]
                property int shapeA: scene.from
                property int shapeB: scene.to
                property real morph: scene.morph
                property real blast: scene.blast
                property real beat: scene.beat
                property real kick: ambient.audio.kick
                property matrix4x4 spectrum: ambient.audio.spectrum
                property real energy: ambient.audio.energy
                property real touching: 0.25 + pilot.manual * 0.75
                // The pointer's ray, from the eye.
                property vector3d ray: {
                    const tall = Math.tan(camera.fieldOfView * Math.PI / 360);
                    const wide = tall * scene.width / Math.max(1, scene.height);
                    return camera.forward.plus(camera.right.times(pilot.steerX * wide)).plus(camera.up.times(pilot.steerY * tall)).normalized();
                }
                property color sky: themed.background
                property color ink: themed.foreground
                property color hueA: themed.accent
                property color hueB: themed.magenta
                property color hueC: themed.cyan
                property color hueD: themed.yellow
                property color hueE: themed.green
                property color hueF: themed.red
                property TextureInput cells: TextureInput { texture: LogoCells {} }
                vertexShader: "swarm.vert"
                fragmentShader: "swarm.frag"
            }
        }
    }
}
