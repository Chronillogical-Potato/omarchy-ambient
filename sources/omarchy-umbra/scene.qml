import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "flesh.js" as Flesh

// A dark dimension. Whoever is in it flies low over a crust of wet scales, between
// worlds of the same stuff, lanterns full of holes and the tendrils that tie them
// together, and one eye that has the mark for a pupil looks on. It follows the pointer and
// blinks when it likes. A click makes it send out a wave of light; a right click or
// LB/RB turn the colors of the place, the wheel or triggers go faster. Music runs along
// the tendrils, burns in the lanterns and opens the eye.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI

    // Meters flown; everything comes round after a lap.
    readonly property real lap: 1536
    property real stand: 30
    property real pace: 9

    property real wave: 100
    property real open: 0
    property real blink: 0
    property real sinceBlink: 0
    property real nextBlink: 9
    property real gazeX: 0
    property real gazeY: 0
    // Which color of the circle stands where the first did.
    property int turns: 0
    property real realm: 0
    readonly property vector3d eyeAt: Qt.vector3d(Math.sin(time * 0.037) * 26, 66 + Math.sin(time * 0.053) * 6, -270)

    readonly property var flesh: ambient.kept("flesh-" + Math.min(1, view.quality), () => Flesh.build(view.quality))

    function ease(from, to, dt, pace) { return from + (to - from) * (1 - Math.exp(-dt * pace)); }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 17
        onFire: scene.wave = 0
        onCycle: step => scene.turns += step
        onButton: scene.turns += 1
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.wave = Math.min(100, scene.wave + dt);
            const want = 9 * (1 + 2.2 * Math.max(0, pilot.boost) + 0.8 * Math.min(0, pilot.boost)) + ambient.audio.energy * 7;
            scene.pace = scene.ease(scene.pace, want, dt, 1.2);
            scene.stand = (scene.stand + scene.pace * dt) % scene.lap;
            scene.realm = scene.ease(scene.realm, scene.turns, dt, 1.1);
            if (Math.abs(scene.turns) >= 6 && Math.abs(scene.realm - scene.turns) < 0.002) { scene.turns %= 6; scene.realm = scene.turns; }
            scene.sinceBlink += dt;
            if (scene.sinceBlink > scene.nextBlink) { scene.sinceBlink = 0; scene.nextBlink = 5 + Math.random() * 12; }
            // Shut for a moment, wide with the music and when it strikes.
            const shut = scene.sinceBlink < 0.16 && scene.time > 6 ? 0.02 : 0.80 + 0.25 * ambient.audio.energy + 0.35 * Math.exp(-scene.wave * 1.6);
            scene.open = scene.ease(scene.open, shut, dt, shut < 0.1 ? 24 : 5);
            scene.gazeX = scene.ease(scene.gazeX, pilot.manual > 0.2 ? pilot.steerX : Math.sin(scene.time * 0.23) * 0.8, dt, 2.5);
            scene.gazeY = scene.ease(scene.gazeY, pilot.manual > 0.2 ? pilot.steerY : -0.5 + Math.sin(scene.time * 0.31) * 0.5, dt, 2.5);
        }
    }

    component Lit: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling
        property real time: scene.time
        property real light: themed.light
        property matrix4x4 spectrum: ambient.audio.spectrum
        property real kick: ambient.audio.kick
        property real bass: ambient.audio.bass
        property real energy: ambient.audio.energy
        property real stand: scene.stand
        property real wave: scene.wave
        property real realm: ((scene.realm % 6) + 6) % 6
        property vector3d eyeAt: scene.eyeAt
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueR: themed.red
        property color hueM: themed.magenta
        property color hueB: themed.blue
        property color hueC: themed.cyan
        property color hueG: themed.green
        property color hueY: themed.yellow
    }
    // What stands in the air of the place, and so goes into its sky with the distance.
    // One picture of it for all: each would be drawn on its own.
    Texture {
        id: skyTex
        sourceItem: heavens
        tilingModeHorizontal: Texture.ClampToEdge
        tilingModeVertical: Texture.ClampToEdge
    }
    component Solid: Lit {
        property TextureInput picture: TextureInput { texture: skyTex }
    }
    component Ball: Solid {
        property real part: 0
        // A world is drawn by the one whose pixels its radius is between.
        property real least: 0
        property real most: 1e9
        property real lines: view.explicitTextureHeight
        // The far side of a lantern is seen through its holes.
        cullMode: part > 0 ? Material.BackFaceCulling : Material.NoCulling
        vertexShader: "ball.vert"
        fragmentShader: "ball.frag"
    }
    component Limb: Solid {
        property real skip: 0
        cullMode: Material.FrontFaceCulling
        vertexShader: "limb.vert"
        fragmentShader: "limb.frag"
    }
    component Shape: ProceduralMesh {
        property var parts: null
        positions: parts?.positions ?? []
        normals: parts?.normals ?? []
        indexes: parts?.indexes ?? []
    }

    // The sky is soft and dear, so it is drawn small, some 500 lines whatever the screen has.
    View3D {
        id: heavens
        readonly property real lines: Math.min(view.explicitTextureHeight, [300, 420, 540][view.quality])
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
        camera: small
        PerspectiveCamera {
            id: small
            position: camera.scenePosition
            rotation: camera.sceneRotation
            fieldOfView: camera.fieldOfView
            clipNear: camera.clipNear
            clipFar: camera.clipFar
        }
        Model {
            source: "#Sphere"
            position: small.position
            scale: Qt.vector3d(30, 30, 30)
            materials: Lit {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.95; adjustmentSaturation: 1.25; adjustmentContrast: 1.06; vignetteStrength: 14 }

        PerspectiveCamera {
            id: camera
            x: Math.sin(scene.time * 0.11) * 4 + pilot.steerX * 6
            y: 3 + Math.sin(scene.time * 0.083) * 4 + pilot.steerY * 5
            eulerRotation: Qt.vector3d(5 + Math.sin(scene.time * 0.071) * 2.5 + pilot.steerY * 6 + pilot.orbitY * 0.6, Math.sin(scene.time * 0.047) * 9 - pilot.steerX * 11 - pilot.orbitX, -pilot.steerX * 6 + Math.sin(scene.time * 0.061) * 4)
            fieldOfView: Math.min(88, 50 * Math.max(1, Math.sqrt(1.3 * scene.height / Math.max(1, scene.width))))
            clipNear: 0.4
            clipFar: 2500
        }

        Model {
            source: "#Sphere"
            depthBias: 1e6
            position: camera.scenePosition
            scale: Qt.vector3d(30, 30, 30)
            materials: Solid {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "far.vert"
                fragmentShader: "far.frag"
            }
        }
        Repeater3D {
            model: 3
            Model {
                id: worlds
                required property int index
                geometry: Shape { parts: scene.flesh.balls[worlds.index] }
                instancing: Copies { instanceCount: 13 }
                materials: Ball { part: 0; least: [0, 18, 70][worlds.index]; most: [18, 70, 1e9][worlds.index] }
            }
        }
        Model {
            geometry: Shape { parts: scene.flesh.bead }
            instancing: Copies { instanceCount: 26 * 3 + 72 }
            materials: Ball { part: 1 }
        }
        Model {
            geometry: Shape { parts: scene.flesh.stone }
            instancing: Copies { instanceCount: [50, 80, 120][view.quality] }
            materials: Ball { part: 2 }
        }
        Model {
            geometry: Shape { parts: scene.flesh.tube }
            instancing: Copies { instanceCount: 26 + 72 }
            materials: Limb {}
        }
        Model {
            geometry: Shape { parts: scene.flesh.pillar }
            instancing: Copies { instanceCount: 12 }
            materials: Limb { skip: 26 + 72 }
        }
        Model {
            geometry: Shape { parts: scene.flesh.land }
            instancing: Copies { instanceCount: 1 }
            materials: Solid { vertexShader: "land.vert"; fragmentShader: "land.frag" }
        }
        Model {
            source: "#Rectangle"
            instancing: Copies { instanceCount: 1 }
            depthBias: 1e5
            materials: Lit {
                property real open: scene.open
                property vector2d gaze: Qt.vector2d(scene.gazeX, scene.gazeY)
                property TextureInput mask: TextureInput { texture: LogoMask {} }
                depthDrawMode: Material.NeverDepthDraw
                sourceBlend: CustomMaterial.One
                destinationBlend: CustomMaterial.OneMinusSrcAlpha
                vertexShader: "eye.vert"
                fragmentShader: "eye.frag"
            }
        }
        Model {
            source: "#Rectangle"
            instancing: Copies { instanceCount: [260, 420, 640][view.quality] }
            depthBias: -1e5
            materials: Lit {
                depthDrawMode: Material.NeverDepthDraw
                sourceBlend: CustomMaterial.SrcAlpha
                destinationBlend: CustomMaterial.One
                vertexShader: "dust.vert"
                fragmentShader: "dust.frag"
            }
        }
    }
}
