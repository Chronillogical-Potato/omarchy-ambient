import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "fibers.js" as Fibers

// The Hopf fibration in four dimensions: hundreds of silky, luminous fiber strands
// linked across the 3-sphere and projected stereographically into nested Clifford
// tori turning inside out around the Omarchy mark.
//   Pointer / Left Stick : tilts the 3-sphere through the 4th dimension
//   Left Click / A       : sends an inversion wave pulsing through every fiber
//   Right Click / LB/RB  : cycles camera viewpoints around and down the torus throat
//   Wheel / Triggers     : speeds up or slows down the 4D turning and light flow
Item {
    id: scene

    property real time: 0
    readonly property real loop: 2000 * Math.PI
    property real flow: 0
    property real speed: 1.0
    property real pulse: 100
    property int viewIndex: 0
    property real camBlend: 0
    property real rotXW: 0
    property real rotYW: 0
    property real rotZW: 0
    property real rotXY: 0

    readonly property var geoLow: ambient.kept("fibers-64-v2", () => Fibers.build(64))
    readonly property var geoHigh: ambient.kept("fibers-96-v2", () => Fibers.build(96))

    function ease(from, to, dt, rate) {
        return from + (to - from) * (1 - Math.exp(-dt * rate));
    }

    // The slow turn in four dimensions, the same for every point of a shape, so it is worked out here.
    function rot4Matrix(tiltBias) {
        const aXW = rotXW * 0.65 + Math.sin(time * 0.043 + tiltBias) * 0.26;
        const aYW = rotYW * 0.60 + Math.sin(time * 0.057 + 1.2) * 0.22;
        const aYZ = 0.28 + Math.sin(time * 0.037) * 0.20;
        const aXY = rotXY * 0.85;
        const cxw = Math.cos(aXW), sxw = Math.sin(aXW);
        const cyw = Math.cos(aYW), syw = Math.sin(aYW);
        const cyz = Math.cos(aYZ), syz = Math.sin(aYZ);
        const cxy = Math.cos(aXY), sxy = Math.sin(aXY);
        const mXW = Qt.matrix4x4(cxw, 0, 0, -sxw, 0, 1, 0, 0, 0, 0, 1, 0, sxw, 0, 0, cxw);
        const mYW = Qt.matrix4x4(1, 0, 0, 0, 0, cyw, 0, -syw, 0, 0, 1, 0, 0, syw, 0, cyw);
        const mYZ = Qt.matrix4x4(1, 0, 0, 0, 0, cyz, -syz, 0, 0, syz, cyz, 0, 0, 0, 0, 1);
        const mXY = Qt.matrix4x4(cxy, -sxy, 0, 0, sxy, cxy, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);
        return mXY.times(mYZ).times(mYW).times(mXW);
    }

    readonly property real tau: Math.PI * 2
    readonly property matrix4x4 rot4B: rot4Matrix(shift.before.seed * tau)
    readonly property matrix4x4 rot4A: rot4Matrix(shift.after.seed * tau)
    readonly property matrix4x4 rot4Shell: rot4Matrix((shift.before.seed + shift.after.seed) * 0.5 * tau)
    readonly property matrix4x4 rot4Dust: rot4Matrix(0)
    readonly property real wScale: 0.72 - 0.08 * Math.sin(pulse * 2.0) * Math.exp(-pulse * 0.9)
    readonly property real waveDecay: Math.exp(-pulse * 0.65)
    readonly property real shifting: shift.moving ? 1.0 : 0.0

    ThemeColors { id: themed }
    ThemeShift {
        id: shift
        seconds: 3.6
        onShifted: scene.pulse = 0.0
    }

    Pilot {
        id: pilot
        autoFire: 15
        onFire: scene.pulse = 0.0
        onCycle: step => {
            scene.viewIndex = (scene.viewIndex + step + 4) % 4;
        }
        onButton: scene.pulse = 0.0
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) {
            if (strength > 0.50 && scene.pulse > 2.0) scene.pulse = 0.0;
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;

            const wantSpeed = 1.0 + 1.9 * Math.max(0, pilot.boost) + 0.7 * Math.min(0, pilot.boost) + ambient.audio.energy * 0.5;
            scene.speed = scene.ease(scene.speed, wantSpeed, dt, 1.8);
            scene.flow = (scene.flow + dt * scene.speed) % scene.loop;
            scene.pulse = Math.min(100, scene.pulse + dt * 1.15);

            // Smooth controlled 4D tilt so tori turn inside out gracefully without tangling
            const tx = pilot.steerX * 0.55 + pilot.orbitX * 0.012;
            const ty = pilot.steerY * 0.48 + pilot.orbitY * 0.012;
            scene.rotXW = scene.ease(scene.rotXW, tx, dt, 2.2);
            scene.rotYW = scene.ease(scene.rotYW, ty, dt, 2.2);
            scene.rotZW = scene.time * 0.048;
            scene.rotXY = scene.time * 0.065;
            scene.camBlend = scene.ease(scene.camBlend, scene.viewIndex, dt, 1.4);
        }
    }

    readonly property var camStates: [
        { pos: Qt.vector3d(0.0, 2.2, 17.6), fov: 46 },
        { pos: Qt.vector3d(0.0, 0.2, 14.2), fov: 50 },
        { pos: Qt.vector3d(9.8, 4.6, 14.2), fov: 47 },
        { pos: Qt.vector3d(-7.8, -2.8, 15.6), fov: 48 }
    ]

    function camPos() {
        const i0 = Math.floor(camBlend) % 4;
        const i1 = (i0 + 1) % 4;
        const f = camBlend - Math.floor(camBlend);
        const s = f * f * (3 - 2 * f);
        const a = camStates[i0].pos, b = camStates[i1].pos;
        return Qt.vector3d(
            a.x + (b.x - a.x) * s + Math.sin(time * 0.079) * 1.4 + pilot.steerX * 2.2,
            a.y + (b.y - a.y) * s + Math.sin(time * 0.063 + 1.1) * 1.1 + pilot.steerY * 1.6,
            a.z + (b.z - a.z) * s + Math.cos(time * 0.047) * 0.9
        );
    }

    function camFov() {
        const i0 = Math.floor(camBlend) % 4;
        const i1 = (i0 + 1) % 4;
        const f = camBlend - Math.floor(camBlend);
        const s = f * f * (3 - 2 * f);
        const base = camStates[i0].fov + (camStates[i1].fov - camStates[i0].fov) * s;
        return Math.min(82, base * Math.max(1, Math.sqrt(1.22 * scene.height / Math.max(1, scene.width))));
    }

    component Shared: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling

        property real time: scene.time
        property real flow: scene.flow
        property real pulse: scene.pulse
        property real shiftP: shift.progress
        property real shifting: scene.shifting
        property real wScale: scene.wScale
        property real waveDecay: scene.waveDecay
        property matrix4x4 rot4B: scene.rot4B
        property matrix4x4 rot4A: scene.rot4A
        property matrix4x4 rot4Shell: scene.rot4Shell
        property matrix4x4 rot4Dust: scene.rot4Dust
        property vector4d turn4: Qt.vector4d(scene.rotXW, scene.rotYW, scene.rotZW, scene.rotXY)
        property vector2d steer: Qt.vector2d(pilot.steerX, pilot.steerY)

        property matrix4x4 spectrum: ambient.audio.spectrum
        property real kick: ambient.audio.kick
        property real bass: ambient.audio.bass
        property real mid: ambient.audio.mid
        property real treble: ambient.audio.treble
        property real energy: ambient.audio.energy

        property color bSky: shift.before.background
        property color bInk: shift.before.foreground
        property color bAcc: shift.before.accent
        property color bR: shift.before.red
        property color bY: shift.before.yellow
        property color bG: shift.before.green
        property color bC: shift.before.cyan
        property color bB: shift.before.blue
        property color bM: shift.before.magenta
        property real bLight: shift.before.light
        property real bSeed: shift.before.seed

        property color aSky: shift.after.background
        property color aInk: shift.after.foreground
        property color aAcc: shift.after.accent
        property color aR: shift.after.red
        property color aY: shift.after.yellow
        property color aG: shift.after.green
        property color aC: shift.after.cyan
        property color aB: shift.after.blue
        property color aM: shift.after.magenta
        property real aLight: shift.after.light
        property real aSeed: shift.after.seed
    }

    component SkyTex: Shared {
        property TextureInput picture: TextureInput {
            texture: Texture {
                sourceItem: heavens
                tilingModeHorizontal: Texture.ClampToEdge
                tilingModeVertical: Texture.ClampToEdge
            }
        }
    }

    component MeshPart: ProceduralMesh {
        property var parts: null
        positions: parts?.positions ?? []
        normals: parts?.normals ?? []
        uv0s: parts?.uv0s ?? []
        indexes: parts?.indexes ?? []
    }

    View3D {
        id: heavens
        readonly property real lines: Math.min(view.explicitTextureHeight, [280, 400, 520][view.quality])
        width: Math.max(1, Math.round(lines * scene.width / Math.max(1, scene.height) / ambient.scale))
        height: Math.max(1, Math.round(lines / ambient.scale))
        visible: false
        renderMode: View3D.Offscreen
        explicitTextureHeight: Math.max(1, Math.round(lines))
        explicitTextureWidth: Math.max(1, Math.round(lines * scene.width / Math.max(1, scene.height)))
        environment: SceneEnvironment {
            clearColor: "black"
            backgroundMode: SceneEnvironment.Color
            antialiasingMode: SceneEnvironment.NoAA
            tonemapMode: SceneEnvironment.TonemapModeNone
        }
        camera: skyCam
        PerspectiveCamera {
            id: skyCam
            position: camera.scenePosition
            rotation: camera.sceneRotation
            fieldOfView: camera.fieldOfView
            clipNear: camera.clipNear
            clipFar: camera.clipFar
        }
        Model {
            source: "#Sphere"
            position: skyCam.position
            scale: Qt.vector3d(30, 30, 30)
            materials: Shared {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }
    }

    GovernedView {
        id: view
        environment: Lens {
            colors: themed
            quality: view.quality
            glow: 0.72
            adjustmentSaturation: 1.26
            adjustmentContrast: 1.06
            vignetteEnabled: false
        }

        PerspectiveCamera {
            id: camera
            position: scene.camPos()
            fieldOfView: scene.camFov()
            clipNear: 0.5
            clipFar: 220
            Component.onCompleted: lookAt(Qt.vector3d(0, 0, 0))
            onPositionChanged: lookAt(Qt.vector3d(0, 0, 0))
        }

        // Edge-to-edge themed nebula / watercolor paper vault
        Model {
            source: "#Rectangle"
            depthBias: 1e6
            materials: SkyTex {
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "far.vert"
                fragmentShader: "far.frag"
            }
        }

        // Sculpted Omarchy mark anchored in the glowing central portal
        Node {
            id: coreNode
            eulerRotation: Qt.vector3d(
                Math.sin(scene.time * 0.17) * 10 + pilot.steerY * 14,
                Math.sin(scene.time * 0.12) * 18 + pilot.steerX * 20,
                Math.sin(scene.time * 0.09) * 5
            )
            scale: {
                const s = 0.24 + 0.025 * ambient.audio.kick + 0.018 * Math.exp(-scene.pulse * 1.8);
                return Qt.vector3d(s, s, s);
            }
            Model {
                geometry: LogoGeometry {
                    mark: "icon"
                    depth: 1.6
                    bevel: 0.18
                }
                materials: Shared {
                    cullMode: Material.BackFaceCulling
                    vertexShader: "mark.vert"
                    fragmentShader: "mark.frag"
                }
            }
        }

        // Translucent nested Clifford torus glass membranes
        Model {
            geometry: MeshPart { parts: (view.quality > 0 ? scene.geoHigh : scene.geoLow).torus }
            instancing: Copies { instanceCount: 3 }
            depthBias: 4e4
            materials: Shared {
                depthDrawMode: Material.NeverDepthDraw
                sourceBlend: CustomMaterial.One
                destinationBlend: CustomMaterial.OneMinusSrcAlpha
                vertexShader: "shell.vert"
                fragmentShader: "shell.frag"
            }
        }

        // Hero Hopf fibration: 360–720 airy luminous silk circles turning inside out
        Model {
            geometry: MeshPart { parts: (view.quality > 0 ? scene.geoHigh : scene.geoLow).ribbon }
            instancing: Copies { instanceCount: [360, 540, 720][view.quality] }
            materials: Shared {
                property real totalCount: [360, 540, 720][view.quality]
                property real widthScale: [1.28, 1.10, 0.96][view.quality]
                depthDrawMode: Material.NeverDepthDraw
                sourceBlend: CustomMaterial.One
                destinationBlend: CustomMaterial.OneMinusSrcAlpha
                vertexShader: "strand.vert"
                fragmentShader: "strand.frag"
            }
        }

        // Delicate luminous sparks riding along the Hopf circles
        Model {
            source: "#Rectangle"
            instancing: Copies { instanceCount: [200, 320, 480][view.quality] }
            depthBias: -2e4
            materials: Shared {
                property real totalDust: [200, 320, 480][view.quality]
                depthDrawMode: Material.NeverDepthDraw
                sourceBlend: CustomMaterial.One
                destinationBlend: CustomMaterial.OneMinusSrcAlpha
                vertexShader: "dust.vert"
                fragmentShader: "dust.frag"
            }
        }
    }
}
