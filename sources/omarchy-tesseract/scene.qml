import QtQuick
import QtQuick3D
import Omarchy.Ambient

// The 24 square faces of a hypercube are bookcases, and the hypercube turns in
// four dimensions: rooms swell, pass through each other and come back inside
// out, exactly as a tesseract's shadow does. Every face spells the mark in lit
// books. The pointer or left stick looks around and draws books off the
// shelves; a click or A sends a wave through them; LB/RB fold the room along
// another axis. Music pushes the books out by bands, and the mark beats.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    property real wave: 100
    property real pull: 0
    property int plane: 0
    // Quarter turns: how many are asked for in each plane, and how far it got.
    property var goal: [0, 0, 0]
    property real turnA: 0
    property real turnB: 0
    property real turnC: 0
    property real rest: 0
    // How much it is folding, 0 to 1. It comes up over a moment: the lights follow it.
    property real moving: 0

    function fold(step) {
        const g = goal.slice();
        g[plane] += step;
        goal = g;
        plane = (plane + 1) % 3;
        rest = 0;
    }
    // A turn in the plane of axes a and b, as a 4x4 matrix on (x, y, z, w).
    function planeTurn(a, b, angle) {
        const m = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1], s = Math.sin(angle), c = Math.cos(angle);
        m[a * 4 + a] = c; m[a * 4 + b] = -s;
        m[b * 4 + a] = s; m[b * 4 + b] = c;
        return Qt.matrix4x4(...m);
    }

    readonly property matrix4x4 turn: {
        const q = Math.PI / 2;
        // Never quite still, even between folds.
        const a = turnA * q + Math.sin(time * 0.23) * 0.09;
        const b = turnB * q + Math.sin(time * 0.19 + 2) * 0.07;
        const c = turnC * q + Math.sin(time * 0.17 + 4) * 0.09;
        return planeTurn(2, 3, c).times(planeTurn(1, 3, b)).times(planeTurn(0, 3, a));
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 7
        onFire: scene.wave = 0
        onCycle: step => scene.fold(step)
        onButton: scene.fold(1)
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) {
            if (strength > 0.6 && scene.wave > 2.2) scene.wave = 0;
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt * (1 + Math.max(0, pilot.boost));
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.wave = Math.min(100, scene.wave + dt * 1.15);
            scene.rest += dt * (1 + ambient.load.cpu);
            if (scene.rest > 9) scene.fold(1);
            const k = 1 - Math.exp(-dt * 0.75), most = dt * 0.42;
            const ease = (now, goal) => now + Math.max(-most, Math.min(most, (goal - now) * k * 1.8));
            scene.turnA = ease(scene.turnA, scene.goal[0]);
            scene.turnB = ease(scene.turnB, scene.goal[1]);
            scene.turnC = ease(scene.turnC, scene.goal[2]);
            const left = Math.min(1, Math.abs(scene.goal[0] - scene.turnA) + Math.abs(scene.goal[1] - scene.turnB) + Math.abs(scene.goal[2] - scene.turnC));
            scene.moving += (left - scene.moving) * (1 - Math.exp(-dt * 4));
            // Only whole turns are taken off, so the wrap cannot be seen.
            if (Math.min(...scene.goal) >= 4) {
                scene.goal = scene.goal.map(g => g - 4);
                scene.turnA -= 4; scene.turnB -= 4; scene.turnC -= 4;
            }
        }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 1.2 }

        Node {
            eulerRotation.y: Math.sin(scene.time * 0.11) * 20 + pilot.steerX * -24 + pilot.orbitX
            eulerRotation.x: Math.sin(scene.time * 0.09 + 1) * 11 + pilot.steerY * 17 + pilot.orbitY
            eulerRotation.z: Math.sin(scene.time * 0.07) * 9
            PerspectiveCamera {
                id: camera
                z: 236 - pilot.boost * 70 + Math.sin(scene.time * 0.13) * 14
                fieldOfView: 74
                clipNear: 2
                clipFar: 3000
            }
        }

        component Paper: CustomMaterial {
            shadingMode: CustomMaterial.Unshaded
            property real time: scene.time
            property real light: themed.light
            property real wave: scene.wave
            property real moving: scene.moving
            property real kick: ambient.audio.kick
            property matrix4x4 spectrum: ambient.audio.spectrum
            property matrix4x4 turn: scene.turn
            property color sky: themed.background
            property color ink: themed.foreground
            property color hueA: themed.accent
            property color hueB: themed.magenta
            property color hueC: themed.cyan
            property color hueD: themed.yellow
            property color hueE: themed.green
            property color hueF: themed.red
        }

        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: 24 * 15 * [15, 30, 30][view.quality] }
            materials: Paper {
                property real across: [15, 30, 30][view.quality]
                property real touching: 0.3 + pilot.manual * 0.7
                property vector3d ray: {
                    const tall = Math.tan(camera.fieldOfView * Math.PI / 360);
                    const wide = tall * scene.width / Math.max(1, scene.height);
                    return camera.forward.plus(camera.right.times(pilot.steerX * wide)).plus(camera.up.times(pilot.steerY * tall)).normalized();
                }
                property TextureInput mask: TextureInput { texture: LogoMask {} }
                vertexShader: "book.vert"
                fragmentShader: "book.frag"
            }
        }
        Model {
            // Shelves: 16 boards on each of the 24 faces, then the 32 edges.
            source: "#Cube"
            instancing: Copies { instanceCount: 24 * 16 + 32 }
            materials: Paper {
                vertexShader: "board.vert"
                fragmentShader: "board.frag"
            }
        }
        Model {
            // Light strung through the rooms along their fourth direction.
            source: "#Cube"
            instancing: Copies { instanceCount: [250, 500, 900][view.quality] }
            materials: Paper {
                vertexShader: "thread.vert"
                fragmentShader: "board.frag"
            }
        }
    }
}
