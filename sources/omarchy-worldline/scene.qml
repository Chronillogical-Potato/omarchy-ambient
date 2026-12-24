import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "worldline.js" as WL

// Time as the fourth dimension: sweeping sculptures and the Omarchy mark leave
// their entire past and future standing as solid translucent worldlines stretching
// down a monumental architectural hall, while a glowing Present plane slices
// cleanly through them.
//   Pointer / Left Stick : scrubs the Present plane through time and orbits the hall
//   Left Click / A       : fires a time-echo snapshot rippling into past and future
//   Right Click / LB/RB  : cycles architectural viewpoints (nave, cutaway, slice, tunnel)
//   Wheel / Triggers     : speeds up or slows down the flow of time
Item {
    id: scene

    property real time: 0
    readonly property real loop: 2000 * Math.PI
    property real flow: 0
    property real speed: 1.0
    property real echo: 100
    property int viewIndex: 0
    property real camBlend: 0
    property real presentZ: 0.0

    readonly property var geoLow: ambient.kept("wl-48", () => WL.build(48))
    readonly property var geoHigh: ambient.kept("wl-72", () => WL.build(72))

    function ease(from, to, dt, rate) {
        return from + (to - from) * (1 - Math.exp(-dt * rate));
    }

    ThemeColors { id: themed }
    ThemeShift {
        id: shift
        seconds: 3.6
        onShifted: scene.echo = 0.0
    }

    Pilot {
        id: pilot
        autoFire: 12
        onFire: scene.echo = 0.0
        onCycle: step => {
            scene.viewIndex = (scene.viewIndex + step + 4) % 4;
        }
        onButton: scene.echo = 0.0
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) {
            if (strength > 0.52 && scene.echo > 2.2) scene.echo = 0.0;
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;

            const want = 1.0 + 1.9 * Math.max(0, pilot.boost) + 0.72 * Math.min(0, pilot.boost) + ambient.audio.energy * 0.45;
            scene.speed = scene.ease(scene.speed, want, dt, 1.8);
            scene.flow = (scene.flow + dt * scene.speed) % scene.loop;
            scene.echo = Math.min(100, scene.echo + dt * 1.15);

            // Present plane sweeps smoothly along Z; during ThemeShift it surges back-to-front!
            let targetZ = Math.sin(scene.time * 0.27) * 5.2 + pilot.steerX * 6.5;
            if (shift.moving) {
                targetZ = -18.0 + 36.0 * shift.progress;
            }
            scene.presentZ = shift.moving ? targetZ : scene.ease(scene.presentZ, targetZ, dt, 2.5);
            scene.camBlend = scene.ease(scene.camBlend, scene.viewIndex, dt, 1.4);
        }
    }

    readonly property var camStates: [
        { pos: Qt.vector3d(0.0, 5.8, 22.8), target: Qt.vector3d(0, 3.2, -3.0), fov: 50 },
        { pos: Qt.vector3d(13.5, 9.5, 20.5), target: Qt.vector3d(0, 2.8, -1.5), fov: 48 },
        { pos: Qt.vector3d(-15.0, 13.5, 21.0), target: Qt.vector3d(0, 2.6, -1.5), fov: 46 },
        { pos: Qt.vector3d(0.0, 15.5, 19.5), target: Qt.vector3d(0, 2.5, -2.0), fov: 46 }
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
            p.x + Math.sin(time * 0.075) * 1.6 + pilot.steerX * 2.2 + pilot.orbitX * 0.08,
            p.y + Math.sin(time * 0.061 + 1.0) * 1.0 + pilot.steerY * 2.0,
            p.z + Math.cos(time * 0.049) * 1.2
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

    function markX(z) { return Math.sin(z * 0.12 + flow * 0.28) * 0.85; }
    function markY(z) { return 3.4 + Math.cos(z * 0.11 - flow * 0.22) * 0.42; }

    component Shared: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling

        property real time: scene.time
        property real flow: scene.flow
        property real echo: scene.echo
        property real presentZ: scene.presentZ
        property real shiftP: shift.progress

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
            glow: 0.44
            adjustmentSaturation: 1.24
            adjustmentContrast: 1.06
            vignetteEnabled: false
        }

        PerspectiveCamera {
            id: camera
            position: scene.camPos()
            fieldOfView: scene.camFov()
            clipNear: 0.5
            clipFar: 240
            Component.onCompleted: lookAt(scene.blendVec("target"))
            onPositionChanged: lookAt(scene.blendVec("target"))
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

        Model {
            geometry: MeshPart { parts: (view.quality > 0 ? scene.geoHigh : scene.geoLow).floor }
            materials: SkyTex {
                vertexShader: "floor.vert"
                fragmentShader: "floor.frag"
            }
        }

        Model {
            geometry: MeshPart { parts: (view.quality > 0 ? scene.geoHigh : scene.geoLow).tube }
            instancing: Copies { instanceCount: 16 }
            materials: SkyTex {
                depthDrawMode: Material.NeverDepthDraw
                sourceBlend: CustomMaterial.One
                destinationBlend: CustomMaterial.OneMinusSrcAlpha
                vertexShader: "ribbon.vert"
                fragmentShader: "ribbon.frag"
            }
        }

        Repeater3D {
            model: 13
            delegate: Node {
                required property int index
                readonly property real zOff: (index - 6) * 2.65
                readonly property real zHere: zOff + (scene.presentZ * 0.25)
                position: Qt.vector3d(scene.markX(zHere), scene.markY(zHere), zHere)
                scale: {
                    const s = Math.abs(zHere - scene.presentZ) < 1.45 ? 0.21 : 0.175;
                    return Qt.vector3d(s, s, s);
                }
                eulerRotation: Qt.vector3d(0, Math.sin(zHere * 0.12 + scene.flow * 0.2) * 14, 0)
                Model {
                    geometry: LogoGeometry {
                        mark: "icon"
                        depth: 0.75
                        bevel: 0.14
                    }
                    materials: Shared {
                        property real markZ: zHere
                        depthDrawMode: Material.NeverDepthDraw
                        sourceBlend: CustomMaterial.One
                        destinationBlend: CustomMaterial.OneMinusSrcAlpha
                        vertexShader: "echo.vert"
                        fragmentShader: "echo.frag"
                    }
                }
            }
        }

        Node {
            position: Qt.vector3d(scene.markX(scene.presentZ), scene.markY(scene.presentZ), scene.presentZ)
            eulerRotation: Qt.vector3d(0, Math.sin(scene.presentZ * 0.12 + scene.flow * 0.2) * 14, 0)
            scale: {
                const s = 0.31 + 0.028 * ambient.audio.kick + 0.018 * Math.exp(-scene.echo * 1.8);
                return Qt.vector3d(s, s, s);
            }
            Model {
                geometry: LogoGeometry {
                    mark: "icon"
                    depth: 1.5
                    bevel: 0.18
                }
                materials: Shared {
                    cullMode: Material.BackFaceCulling
                    vertexShader: "hero.vert"
                    fragmentShader: "hero.frag"
                }
            }
        }

        Model {
            source: "#Rectangle"
            position: Qt.vector3d(0, 3.2, scene.presentZ)
            scale: Qt.vector3d(0.24, 0.125, 1.0)
            depthBias: -1e4
            materials: Shared {
                depthDrawMode: Material.NeverDepthDraw
                sourceBlend: CustomMaterial.One
                destinationBlend: CustomMaterial.OneMinusSrcAlpha
                vertexShader: "present.vert"
                fragmentShader: "present.frag"
            }
        }
    }
}
