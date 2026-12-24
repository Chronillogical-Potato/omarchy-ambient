import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "calabi.js" as Calabi

// A Calabi-Yau cross-section — the curled-up extra dimensions — sculpted as an
// iridescent, glossy, folded sheet of liquid pearl glass turning in 4D over a
// receding lattice of smaller crystalline manifolds. Each theme's seed picks
// its fold order (n = 3..7) and folding angle.
//   Pointer / Left Stick : steers the 4D projection angle and tilts the manifold
//   Left Click / A       : sends a harmonic ripple across the hero sheets and lattice
//   Right Click / LB/RB  : cycles camera viewpoints (hero, mandala, horizon, intimate)
//   Wheel / Triggers     : speeds up or slows down the 4D folding and drift
Item {
    id: scene

    property real time: 0
    readonly property real loop: 2000 * Math.PI
    property real flow: 0
    property real speed: 1.0
    property real ripple: 100
    property int viewIndex: 0
    property real camBlend: 0
    property real alpha4D: 0.42
    property real beta4D: 0.0

    readonly property var geoLow: ambient.kept("calabi-18", () => Calabi.build(18, 16))
    readonly property var geoHigh: ambient.kept("calabi-26", () => Calabi.build(26, 22))

    function ease(from, to, dt, rate) {
        return from + (to - from) * (1 - Math.exp(-dt * rate));
    }

    ThemeColors { id: themed }
    ThemeShift {
        id: shift
        seconds: 3.6
        onShifted: scene.ripple = 0.0
    }

    Pilot {
        id: pilot
        autoFire: 14
        onFire: scene.ripple = 0.0
        onCycle: step => {
            scene.viewIndex = (scene.viewIndex + step + 4) % 4;
        }
        onButton: scene.ripple = 0.0
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) {
            if (strength > 0.52 && scene.ripple > 2.2) scene.ripple = 0.0;
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;

            const want = 1.0 + 1.8 * Math.max(0, pilot.boost) + 0.72 * Math.min(0, pilot.boost) + ambient.audio.energy * 0.45;
            scene.speed = scene.ease(scene.speed, want, dt, 1.8);
            scene.flow = (scene.flow + dt * scene.speed) % scene.loop;
            scene.ripple = Math.min(100, scene.ripple + dt * 1.15);

            const targetA = 0.48 + Math.sin(scene.time * 0.091) * 0.42 + pilot.steerX * 0.65 + pilot.orbitX * 0.012;
            const targetB = Math.sin(scene.time * 0.067) * 0.35 + pilot.steerY * 0.55 + pilot.orbitY * 0.012;
            scene.alpha4D = scene.ease(scene.alpha4D, targetA, dt, 2.2);
            scene.beta4D = scene.ease(scene.beta4D, targetB, dt, 2.2);
            scene.camBlend = scene.ease(scene.camBlend, scene.viewIndex, dt, 1.4);
        }
    }

    readonly property var camStates: [
        { pos: Qt.vector3d(0.0, 5.2, 16.5), target: Qt.vector3d(0, -0.4, 0), fov: 44 },
        { pos: Qt.vector3d(0.0, 13.2, 11.4), target: Qt.vector3d(0, 0.0, 0), fov: 44 },
        { pos: Qt.vector3d(-11.5, 2.4, 15.0), target: Qt.vector3d(0, -1.2, -3.5), fov: 46 },
        { pos: Qt.vector3d(8.2, 4.8, 12.2), target: Qt.vector3d(0, 0.2, 0), fov: 48 }
    ]

    function blendVec(key) {
        const i0 = Math.floor(camBlend) % 4;
        const i1 = (i0 + 1) % 4;
        const f = camBlend - Math.floor(camBlend);
        const s = f * f * (3 - 2 * f);
        const a = camStates[i0][key], b = camStates[i1][key];
        return Qt.vector3d(a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s, a.z + (b.z - a.z) * s);
    }

    function camPos() {
        const p = blendVec("pos");
        return Qt.vector3d(
            p.x + Math.sin(time * 0.073) * 1.4 + pilot.steerX * 1.8,
            p.y + Math.sin(time * 0.059 + 1.0) * 0.8 + pilot.steerY * 1.2,
            p.z + Math.cos(time * 0.043) * 0.9
        );
    }

    function camTarget() {
        return blendVec("target");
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
        property real ripple: scene.ripple
        property real shiftP: shift.progress
        property vector4d turn4: Qt.vector4d(scene.alpha4D, scene.beta4D, scene.flow * 0.14, scene.time * 0.037)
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
        anchors.fill: parent
        visible: false
        renderMode: View3D.Offscreen
        explicitTextureHeight: Math.max(1, Math.round(lines))
        explicitTextureWidth: Math.max(1, Math.round(lines * width / Math.max(1, height)))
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
            adjustmentSaturation: 1.24
            adjustmentContrast: 1.05
            vignetteEnabled: false
        }

        PerspectiveCamera {
            id: camera
            position: scene.camPos()
            fieldOfView: scene.camFov()
            clipNear: 0.5
            clipFar: 260
            Component.onCompleted: lookAt(scene.camTarget())
            onPositionChanged: lookAt(scene.camTarget())
        }

        Model {
            source: "#Sphere"
            depthBias: 1e6
            position: camera.scenePosition
            scale: Qt.vector3d(40, 40, 40)
            materials: SkyTex {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "far.vert"
                fragmentShader: "far.frag"
            }
        }

        // Receding lattice of graceful miniature Calabi-Yau rings below & behind
        Model {
            geometry: MeshPart { parts: (view.quality > 0 ? scene.geoHigh : scene.geoLow).mini }
            instancing: Copies { instanceCount: [144, 216, 288][view.quality] }
            materials: SkyTex {
                vertexShader: "lattice.vert"
                fragmentShader: "lattice.frag"
            }
        }

        // Hero Calabi-Yau manifold: up to 7x7 = 49 glossy iridescent folded sheets
        Model {
            geometry: MeshPart { parts: (view.quality > 0 ? scene.geoHigh : scene.geoLow).patch }
            instancing: Copies { instanceCount: 49 }
            materials: SkyTex {
                vertexShader: "manifold.vert"
                fragmentShader: "manifold.frag"
            }
        }

        // Sculpted Omarchy mark crowning the glowing focal center of the manifold
        Node {
            position: Qt.vector3d(0, 1.55 + Math.sin(scene.time * 0.22) * 0.18, 5.6)
            eulerRotation: Qt.vector3d(
                Math.sin(scene.time * 0.16) * 6 + pilot.steerY * 10,
                Math.sin(scene.time * 0.11) * 14 + pilot.steerX * 16,
                Math.sin(scene.time * 0.08) * 3
            )
            scale: {
                const s = 0.148 + 0.018 * ambient.audio.kick + 0.012 * Math.exp(-scene.ripple * 1.8);
                return Qt.vector3d(s, s, s);
            }
            Model {
                geometry: LogoGeometry {
                    mark: "icon"
                    depth: 1.8
                    bevel: 0.20
                }
                materials: Shared {
                    cullMode: Material.BackFaceCulling
                    vertexShader: "mark.vert"
                    fragmentShader: "mark.frag"
                }
            }
        }
    }
}
