import QtQuick
import QtQuick3D
import Omarchy.Ambient

// The mark in liquid metal over a still pool. One drop follows the pointer or
// left stick and pulls the metal after it; a click or A splashes the mark into
// drops that find their way back; the wheel or triggers thin it out. Music swells
// the metal like a speaker and throws the drops.
Item {
    id: scene

    property real time: 0
    // 0 the mark whole .. 1 all of it in drops.
    property real melt: 1
    property real meltSpeed: 0
    property real meltGoal: 0
    property real calm: 0
    property real splash: 0
    // x, y, z and radius of each drop, in cells of the mark.
    property var drops: []
    property var _state: []

    readonly property real azimuth: Math.sin(time * 0.11) * 0.42 + pilot.steerX * 0.4 + pilot.orbitX * 0.017
    readonly property real elevation: 0.19 + Math.sin(time * 0.083) * 0.07 + pilot.steerY * 0.12 + pilot.orbitY * 0.008
    readonly property real far: 27.5 - pilot.boost * 5

    function burst(x, y) {
        splash = 1;
        meltSpeed += 3.4;
        calm = 0;
        _state.forEach((d, n) => {
            if (n === 0) return;
            const a = n * 2.39996 + time, r = 9 + (n * 37 % 10);
            d.vx += Math.cos(a) * r;
            d.vy += Math.sin(a) * r * 0.8 + 3;
            d.vz += ((n * 53 % 10) - 5) * 1.4;
        });
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 13
        onFire: (x, y) => scene.burst(x, y)
        onCycle: scene.meltGoal = scene.meltGoal > 0.5 ? 0 : 1
        onButton: scene.meltGoal = scene.meltGoal > 0.5 ? 0 : 1
    }

    Component.onCompleted: {
        for (let n = 0; n < 9; ++n) _state.push({ x: Math.sin(n * 2.4) * 8, y: Math.cos(n * 2.4) * 8, z: 0, vx: 0, vy: 0, vz: 0 });
        step(0.016);
    }

    // Drops on springs: each one circles a place of its own, the first one
    // follows whoever is steering.
    function step(dt) {
        const next = [], t = time;
        for (let n = 0; n < _state.length; ++n) {
            const d = _state[n];
            let gx, gy, gz, pull;
            if (n === 0) {
                gx = pilot.steerX * 10.5;
                gy = pilot.steerY * 8.5;
                gz = 2.4 + Math.sin(t * 0.9) * 0.8;
                pull = 30;
            } else {
                const a = n * 2.39996 + t * (0.24 + n * 0.022), r = 4 + 4.6 * (0.5 + 0.5 * Math.sin(t * 0.31 + n * 1.9));
                gx = Math.cos(a) * r;
                gy = Math.sin(a) * r * 0.9;
                gz = Math.sin(t * 0.53 + n * 2.1) * 2.7;
                pull = 7;
            }
            const damp = n === 0 ? 7 : 2.3;
            d.vx += ((gx - d.x) * pull - d.vx * damp) * dt;
            d.vy += ((gy - d.y) * pull - d.vy * damp) * dt;
            d.vz += ((gz - d.z) * pull - d.vz * damp) * dt;
            d.x += d.vx * dt;
            d.y = Math.max(-9.4, d.y + d.vy * dt);
            d.z += d.vz * dt;
            const size = n === 0 ? 0.55 + pilot.manual * 0.65 + melt * 0.6 : 0.32 + melt * (1.15 + 0.5 * Math.sin(n * 5.3)) + ambient.audio.band(n * 2 - 1) * 0.75;
            next.push(Qt.vector4d(d.x, d.y, d.z, size));
        }
        drops = next;
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) {
            _state.forEach((d, n) => {
                if (n === 0) return;
                const far = Math.max(1, Math.hypot(d.x, d.y));
                d.vx += d.x / far * strength * 6;
                d.vy += d.y / far * strength * 6;
                d.vz += (n % 2 ? 1 : -1) * strength * 5;
            });
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            scene.calm += dt;
            // Left alone, it comes apart by itself now and then.
            const drift = scene.calm > 15 && scene.calm < 20 ? 0.75 : 0;
            if (scene.calm > 26) scene.calm = 0;
            const goal = Math.max(scene.meltGoal, drift, Math.max(0, pilot.boost) * 0.7);
            scene.meltSpeed += ((goal - scene.melt) * 5.2 - scene.meltSpeed * 3.0) * dt;
            scene.melt = Math.max(0, Math.min(1.2, scene.melt + scene.meltSpeed * dt));
            scene.splash *= Math.exp(-dt * 0.8);
            scene.step(Math.min(dt, 0.033));
        }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.8 }

        Node {
            eulerRotation.y: scene.azimuth * 180 / Math.PI
            Node {
                eulerRotation.x: -scene.elevation * 180 / Math.PI
                PerspectiveCamera {
                    id: camera
                    y: -1.4
                    z: scene.far
                    fieldOfView: 46
                    clipNear: 0.1
                    clipFar: 500
                }
            }
        }

        // One sphere around the eye: the shader marches from there.
        Model {
            source: "#Sphere"
            position: camera.scenePosition
            scale: Qt.vector3d(2, 2, 2)
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                cullMode: Material.FrontFaceCulling
                property real time: scene.time
                property real light: themed.light
                property real melt: scene.melt
                property real splash: Math.min(1.2, scene.splash + ambient.audio.kick * 0.45)
                property real bass: ambient.audio.bass
                property real mid: ambient.audio.mid
                property real treble: ambient.audio.treble
                property int steps: [40, 56, 72][view.quality]
                property int mirror: [0, 22, 34][view.quality]
                property vector4d drop0: scene.drops[0]
                property vector4d drop1: scene.drops[1]
                property vector4d drop2: scene.drops[2]
                property vector4d drop3: scene.drops[3]
                property vector4d drop4: scene.drops[4]
                property vector4d drop5: scene.drops[5]
                property vector4d drop6: scene.drops[6]
                property vector4d drop7: scene.drops[7]
                property vector4d drop8: scene.drops[8]
                property color sky: themed.background
                property color ink: themed.foreground
                property color hueA: themed.accent
                property color hueB: themed.magenta
                property color hueC: themed.cyan
                property color hueD: themed.yellow
                property TextureInput field: TextureInput { texture: LogoSdf {} }
                vertexShader: "metal.vert"
                fragmentShader: "metal.frag"
            }
        }
    }
}
