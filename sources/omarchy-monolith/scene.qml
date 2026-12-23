import QtQuick
import QtQuick3D
import Omarchy.Ambient

// The mark as a monolith over a sea of 17,000 pillars that mirrors it. The
// pointer or left stick turns the mark and lifts the water under it; a click or
// A shatters the mark and sends a ring across the sea. Music stands on the water
// as an equalizer, its beats run out from under the mark and light the sky.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    // Shatter: 0 whole .. 1 apart, a spring that always comes home.
    property real burst: 0
    property real burstSpeed: 0
    property int hits: 0
    // The last three rings on the water: x, z, start time, strength.
    property vector4d ringA: Qt.vector4d(0, 0, -100, 0)
    property vector4d ringB: Qt.vector4d(0, 0, -100, 0)
    property vector4d ringC: Qt.vector4d(0, 0, -100, 0)
    property real storm: 0
    property real spin: 0

    readonly property real unit: 12
    readonly property matrix4x4 markInverse: mark.sceneTransform.inverted()
    // Where the pointer's ray meets the water.
    readonly property vector3d touch: {
        const from = camera.scenePosition;
        const tall = Math.tan(camera.fieldOfView * Math.PI / 360);
        const wide = tall * scene.width / Math.max(1, scene.height);
        const dir = camera.forward.plus(camera.right.times(pilot.steerX * wide)).plus(camera.up.times(pilot.steerY * tall));
        const reach = dir.y < -0.02 ? Math.min(900, -from.y / dir.y) : 900;
        return from.plus(dir.times(reach));
    }

    function hit(x, z, strength) {
        ringC = ringB;
        ringB = ringA;
        ringA = Qt.vector4d(x, z, time, strength);
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 11
        onFire: {
            scene.hits += 1;
            scene.burstSpeed += 4.6;
            scene.hit(0, 0, 1);
        }
        onCycle: scene.hit(scene.touch.x, scene.touch.z, 0.8)
        onButton: scene.hit(scene.touch.x, scene.touch.z, 0.8)
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) {
            if (scene.time - scene.ringA.z > 0.85) scene.hit(0, 0, strength * 0.42);
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) {
                scene.time -= scene.loop;
                const back = r => Qt.vector4d(r.x, r.y, Math.max(-1e4, r.z - scene.loop), r.w);
                scene.ringA = back(scene.ringA); scene.ringB = back(scene.ringB); scene.ringC = back(scene.ringC);
            }
            scene.burstSpeed += (-scene.burst * 5.5 - scene.burstSpeed * 2.6) * dt;
            scene.burst = Math.max(0, scene.burst + scene.burstSpeed * dt);
            if (scene.burst === 0 && scene.burstSpeed < 0) scene.burstSpeed = 0;
            // A busy machine makes for a rough sea, and so does the trigger.
            const want = ambient.load.cpu * 0.8 + Math.max(0, pilot.boost) * 1.2 + ambient.audio.energy * 0.4;
            scene.storm += (want - scene.storm) * (1 - Math.exp(-dt * 1.2));
            scene.spin += dt * (1 + pilot.boost * 2.5);
        }
    }

    GovernedView {
        id: view

        environment: Lens { colors: themed; quality: view.quality }

        Node {
            y: 78
            eulerRotation.y: Math.sin(scene.time * 0.11) * 17 + pilot.steerX * -8 + pilot.orbitX
            eulerRotation.x: Math.sin(scene.time * 0.083) * 3 + pilot.steerY * 3 + pilot.orbitY * 0.35
            PerspectiveCamera {
                id: camera
                z: 430 - pilot.boost * 60 - scene.burst * 24
                y: -8
                eulerRotation.x: -3
                fieldOfView: 52 + pilot.boost * 10
                clipNear: 5
                clipFar: 6000
            }
        }

        // The sky: stars and an aurora in the theme's themed.
        Model {
            source: "#Sphere"
            depthBias: 1e6
            scale: Qt.vector3d(50, 50, 50)
            position: camera.scenePosition
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                property real time: scene.time
                property real light: themed.light
                property real storm: scene.storm
                property real kick: ambient.audio.kick
                property matrix4x4 spectrum: ambient.audio.spectrum
                property color sky: themed.background
                property color hueA: themed.accent
                property color hueB: themed.magenta
                property color hueC: themed.cyan
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }

        Model {
            source: "#Cube"
            instancing: Copies {
                // Rows of 170; fewer rows leave out the far edge.
                instanceCount: 170 * [56, 78, 100][view.quality]
            }
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                property real time: scene.time
                property real light: themed.light
                property real storm: scene.storm
                property real kick: ambient.audio.kick
                property matrix4x4 spectrum: ambient.audio.spectrum
                property real burst: scene.burst
                property real unit: scene.unit
                property vector3d touch: scene.touch
                property real touching: 0.35 + pilot.manual * 0.65
                property vector4d ringA: scene.ringA
                property vector4d ringB: scene.ringB
                property vector4d ringC: scene.ringC
                property matrix4x4 markInverse: scene.markInverse
                property color sky: themed.background
                property color ink: themed.foreground
                property color hueA: themed.accent
                property color hueB: themed.magenta
                property color hueC: themed.cyan
                property TextureInput mask: TextureInput { texture: LogoMask {} }
                vertexShader: "sea.vert"
                fragmentShader: "sea.frag"
            }
        }

        // Sparks drawn up from the water into the mark.
        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: [250, 500, 900][view.quality] }
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                property real time: scene.time
                property real light: themed.light
                property real burst: scene.burst
                property color hueA: themed.accent
                property color hueB: themed.magenta
                property color hueC: themed.cyan
                vertexShader: "sparks.vert"
                fragmentShader: "sparks.frag"
            }
        }

        Node {
            id: mark
            y: 118 + Math.sin(scene.time * 0.7) * 5
            scale: Qt.vector3d(scene.unit, scene.unit, scene.unit).times(1 + ambient.audio.kick * 0.035)
            eulerRotation.y: Math.sin(scene.spin * 0.27) * 22 + pilot.steerX * 26
            eulerRotation.x: Math.sin(scene.spin * 0.41) * 4 - pilot.steerY * 20
            eulerRotation.z: Math.sin(scene.spin * 0.33) * 2.5

            component Body: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                property real time: scene.time
                property real light: themed.light
                property real burst: scene.burst
                property real seed: scene.hits
                property real kick: ambient.audio.kick
                property matrix4x4 spectrum: ambient.audio.spectrum
                property color sky: themed.background
                property color ink: themed.foreground
                property color hueA: themed.accent
                property color hueB: themed.magenta
                property color hueC: themed.cyan
                vertexShader: "mark.vert"
                fragmentShader: "mark.frag"
            }

            Model {
                visible: scene.burst < 0.004
                geometry: LogoGeometry { depth: 2.4; bevel: 0.16 }
                materials: Body {}
            }
            Model {
                visible: scene.burst >= 0.004
                geometry: LogoGeometry { depth: 2.4; bevel: 0.05; split: true }
                materials: Body {}
            }
        }
    }
}
