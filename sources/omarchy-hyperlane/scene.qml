import QtQuick
import QtQuick3D
import Omarchy.Ambient

// A tunnel whose walls spell OMARCHY, flown through the mark's own opening. The
// pointer or left stick steers, the wheel or RT is the throttle, and a click or
// A blows the walls out into open space for a few seconds. Music raises the
// walls into an equalizer, and each beat races ahead as a ring of light.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    // Distance flown, wrapped where the tunnel repeats so floats stay sharp.
    property real way: 0
    property real speed: 260
    property real open: 0
    property real openFor: 0
    property real flash: 0
    property real flashGoal: 0
    property real roll: 0
    property real spin: 0
    // How far down the tunnel the last shot's light has run.
    property real shot: 1e5

    readonly property real pitch: 14
    readonly property real lap: pitch * 96 * 8

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 13
        onFire: {
            scene.openFor = 4.5;
            scene.flashGoal = 1;
            scene.shot = 0;
        }
        onCycle: step => scene.spin += step
        onButton: scene.shot = 0
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) {
            if (scene.shot > 1100) scene.shot = 0;
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            // The autopilot leans on the throttle now and then.
            const surge = Math.pow(Math.max(0, Math.sin(scene.time * 0.27)), 6) * (1 - pilot.manual);
            const push = Math.max(pilot.boost, surge);
            const want = 260 + ambient.load.cpu * 160 + ambient.audio.energy * 230 + (push > 0 ? push * 760 : push * 190);
            scene.speed += (want - scene.speed) * (1 - Math.exp(-dt * 1.7));
            scene.way = (scene.way + scene.speed * dt) % scene.lap;
            scene.openFor = Math.max(0, scene.openFor - dt);
            scene.open += ((scene.openFor > 0 ? 1 : 0) - scene.open) * (1 - Math.exp(-dt * (scene.openFor > 0 ? 3.2 : 1.5)));
            scene.flashGoal *= Math.exp(-dt * 2.2);
            scene.flash += (scene.flashGoal - scene.flash) * (1 - Math.exp(-dt * (scene.flashGoal > scene.flash ? 12 : 4)));
            scene.shot = Math.min(1e5, scene.shot + dt * 1500);
            scene.roll += (scene.spin * 90 - scene.roll) * (1 - Math.exp(-dt * 3));
        }
    }

    // What every shader here needs to agree on where the tunnel goes.
    component Lane: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        property real time: scene.time
        property real way: scene.way
        property real lap: scene.lap
        property real pitch: scene.pitch
        property real speed: scene.speed
        property real open: scene.open
        property real flash: scene.flash
        property real shot: scene.shot
        property real kick: ambient.audio.kick
        property matrix4x4 spectrum: ambient.audio.spectrum
        property real light: themed.light
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.accent
        property color hueB: themed.magenta
        property color hueC: themed.cyan
        property color hueD: themed.yellow
        property color hueE: themed.green
        property color hueF: themed.red
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.9 }

        PerspectiveCamera {
            id: camera
            x: pilot.steerX * 42
            y: pilot.steerY * 34
            eulerRotation.x: pilot.steerY * 7 + pilot.orbitY * 0.4
            eulerRotation.y: pilot.steerX * -9 - pilot.orbitX * 0.5
            eulerRotation.z: pilot.steerX * -16 + Math.sin(scene.time * 0.23) * 5 + scene.roll
            fieldOfView: 74 + Math.min(34, (scene.speed - 260) * 0.036) + ambient.audio.kick * 2.0
            clipNear: 2
            clipFar: 5000
        }

        Nebula { colors: themed; time: scene.time * 3; flash: Math.min(1, scene.flash * 0.25 + ambient.audio.kick * 0.06) }

        Model {
            source: "#Cube"
            instancing: Copies {
                // 4 walls of 21 panels a ring.
                instanceCount: 84 * [70, 95, 120][view.quality]
            }
            materials: Lane {
                property real rings: [70, 95, 120][view.quality]
                property TextureInput icon: TextureInput { texture: LogoMask {} }
                property TextureInput word: TextureInput { texture: LogoMask { mark: "wordmark" } }
                vertexShader: "wall.vert"
                fragmentShader: "wall.frag"
            }
        }

        Model {
            geometry: LogoGeometry { depth: 1.6; bevel: 0.14 }
            instancing: Copies { instanceCount: [4, 5, 6][view.quality] }
            materials: Lane {
                vertexShader: "gate.vert"
                fragmentShader: "gate.frag"
            }
        }

        Model {
            geometry: LogoGeometry { mark: "wordmark"; depth: 3; bevel: 0.1; split: true }
            materials: Lane {
                vertexShader: "sign.vert"
                fragmentShader: "gate.frag"
            }
        }

        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: [200, 350, 600][view.quality] }
            materials: Lane {
                vertexShader: "streak.vert"
                fragmentShader: "streak.frag"
            }
        }
    }
}
