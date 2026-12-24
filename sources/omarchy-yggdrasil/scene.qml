import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "tree.js" as Tree

// The world tree. Ropes of thread hang dark from the mark until they catch
// light; the eye goes into it, comes out among the fibers of a trunk and draws
// back, turning, until the whole tree stands among the clouds with the mark in its
// heart. After a while it goes back in. A click sends a wave of light out through
// the wood and takes the leaves around; a right click or LB/RB go to the next view, the
// wheel or triggers go nearer. Music runs through the fibers from the heart to the
// tips, low to high, and every beat is a wave.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI

    // Seconds into the journey, and how long the tree is looked at.
    property real age: 0
    readonly property real spun: 7.2
    readonly property real back: 25
    readonly property real rest: Number(ambient.settings.rest ?? 0) || (ambient.placement === "screensaver" ? 70 : 240)
    readonly property real leave: spun + back + rest
    readonly property bool woven: age >= spun

    property real flash: 0
    property real lit: 0
    property real leafy: 0
    property real gust: 0
    property real blowing: 0
    property vector4d ages: Qt.vector4d(90, 90, 90, 90)
    property real sinceWave: 0

    // The eye: what it looks at, from how far, and how it is turned.
    property real reach: 20
    property real around: 0
    property real above: 0
    property real roll: 0
    property real aimX: 0
    property real aimY: 0
    property int shot: 0
    // How far each view is on, and the one before it off.
    property real shift: 1
    property var from: null
    // distance, height looked at, degrees around, degrees above, roll
    readonly property var shots: [[104, 8.8, 0, 3, 0], [21, 1, 10, -4, 0], [46, 25, -34, -22, 0], [38, -6, 24, 16, 0], [70, 8, -70, 34, 8]]

    readonly property var tree: ambient.kept("tree", () => Tree.grow())

    function smooth(a, b, x) { const t = Math.max(0, Math.min(1, (x - a) / (b - a))); return t * t * (3 - 2 * t); }
    function wave() {
        if (sinceWave < 0.22) return;
        sinceWave = 0;
        ages = Qt.vector4d(0, ages.x, ages.y, ages.z);
    }
    function look(step) {
        if (!woven || age < spun + back * 0.8) return;
        from = [reach, aimY, around, above, roll];
        shot = (shot + step + shots.length) % shots.length;
        shift = 0;
        // Whoever is looking has time to.
        age = Math.min(age, spun + back + 5);
    }

    function place(dt) {
        const t = age;
        const sway = Math.sin(time * 0.06) * 17 + Math.sin(time * 0.023) * 6;
        const narrow = Math.max(1, 1.5 * height / Math.max(1, width));
        let near;
        if (t < spun) {
            const go = smooth(spun * 0.66, spun, t);
            reach = (17 + 5 * smooth(0, spun * 0.7, t)) * Math.pow(0.08, go * go);
            around = -24 + 30 * smooth(0, spun, t);
            above = 10 - 12 * smooth(0, spun, t);
            roll = -6 * smooth(0, spun, t);
            aimY = 0; aimX = 0;
            lit = smooth(1.8, 5.6, t);
            flash = Math.max(smooth(spun * 0.80, spun * 0.985, t), 1 - smooth(0, 1.6, t + (first ? 9 : 0)));
        } else {
            const out = t - spun, e = smooth(0, back, out), goal = shots[shot];
            shift = Math.min(1, shift + dt / 4.5);
            const s = smooth(0, 1, shift);
            const mix = (k, still) => from && shift < 1 ? from[k] + (still - from[k]) * s : still;
            // By the logarithm, so it draws back as fast near as far.
            const far = goal[0] * (shot === 0 ? narrow : 1);
            reach = shot === 0 && e < 1 ? 7.5 * Math.pow(far / 7.5, e) : mix(0, far);
            aimY = shot === 0 && e < 1 ? goal[1] * smooth(0.35, 1, e) : mix(1, goal[1]);
            around = shot === 0 && e < 1 ? -62 * (1 - smooth(0.05, 0.95, e)) + sway * e : mix(2, goal[2] + sway * (shot === 1 ? 0.5 : 1));
            above = shot === 0 && e < 1 ? goal[3] * e - 8 * (1 - e) : mix(3, goal[3] + Math.sin(time * 0.041) * 3);
            roll = shot === 0 && e < 1 ? 84 * (1 - smooth(0.30, 0.92, e)) : mix(4, goal[4]);
            aimX = 0;
            const gone = smooth(leave - 5.5, leave, t);
            if (gone > 0) {
                const g = gone * gone;
                reach *= Math.pow(1.6 / reach, g);
                aimY *= 1 - smooth(0, 0.6, gone);
                roll += 60 * g;
            }
            flash = Math.max(1 - smooth(0.1, 3.6, out), smooth(leave - 1.3, leave - 0.1, t));
        }
        // A hand brings it nearer.
        reach *= Math.pow(0.45, Math.max(0, pilot.boost)) * (1 - 0.25 * Math.min(0, pilot.boost));
    }
    property bool first: true

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 0
        onFire: { scene.sinceWave = 1; scene.wave(); scene.blowing = 1; }
        onCycle: step => scene.look(step)
        onButton: scene.look(1)
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) { if (scene.woven) scene.wave(); }
    }
    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.age += dt;
            if (scene.age >= scene.leave) { scene.age = 0; scene.first = false; scene.shot = 0; scene.from = null; scene.shift = 1; scene.leafy = 0; }
            scene.sinceWave += dt;
            scene.ages = scene.ages.plus(Qt.vector4d(dt, dt, dt, dt));
            // In silence it breathes: a wave now and then.
            if (scene.woven && scene.sinceWave > (ambient.audio.playing ? 5 : 8)) scene.wave();
            scene.leafy = Math.max(0, Math.min(1, scene.leafy + (scene.age > scene.spun + scene.back * 0.5 ? dt / 9 : 0)));
            scene.gust += (scene.blowing - scene.gust) * (1 - Math.exp(-dt * (scene.blowing > scene.gust ? 1.6 : 0.55)));
            scene.blowing = Math.max(0, scene.blowing - dt / 2.4);
            scene.place(dt);
        }
    }

    component Lit: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling
        property real time: scene.time
        property real light: themed.light
        property matrix4x4 spectrum: ambient.audio.spectrum
        property real bass: ambient.audio.bass
        property real kick: ambient.audio.kick
        property real energy: ambient.audio.energy
        property vector4d ages: scene.ages
        property real grown: scene.woven ? 14 + 60 * scene.smooth(scene.spun + 4, scene.spun + scene.back, scene.age) : 200
        property real power: 1
        property real reach: scene.reach
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueG: themed.green
        property color hueY: themed.yellow
        property color hueC: themed.cyan
        property color hueL: themed.blue
        property color hueM: themed.magenta
    }
    component Strands: Lit {
        property real pulled: 0
        property real lit: scene.lit
        // Half a pixel, one unit away.
        property real hair: 0.55 * Math.tan(camera.fieldOfView * Math.PI / 360) / Math.max(1, view.explicitTextureHeight)
        vertexShader: "strand.vert"
        fragmentShader: "strand.frag"
    }
    component Shape: ProceduralMesh {
        property var parts: null
        positions: parts?.positions ?? []
        normals: parts?.normals ?? []
        uv0s: parts?.uv0s ?? []
        uv1s: parts?.uv1s ?? []
        indexes: parts?.indexes ?? []
    }
    component Clouds: Model {
        id: clouds
        property real side: -1
        property int many: 10
        source: "#Rectangle"
        visible: scene.woven
        instancing: Copies { instanceCount: clouds.many }
        depthBias: side < 0 ? 1e5 : -1e5
        materials: Lit {
            property real side: clouds.side
            property real turn: eye.eulerRotation.y * Math.PI / 180
            property real shown: scene.smooth(24, 70, scene.reach)
            depthDrawMode: Material.NeverDepthDraw
            sourceBlend: CustomMaterial.SrcAlpha
            destinationBlend: CustomMaterial.OneMinusSrcAlpha
            vertexShader: "cloud.vert"
            fragmentShader: "cloud.frag"
        }
    }

    // The sky and the clouds behind the tree. They are soft and dear, so they are drawn
    // small, some 600 lines whatever the screen has, and the tree goes over them whole.
    View3D {
        id: heavens
        readonly property real lines: Math.min(view.explicitTextureHeight, [360, 480, 620][view.quality])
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
            depthBias: 1e6
            position: small.position
            scale: Qt.vector3d(30, 30, 30)
            materials: Lit {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                power: scene.woven ? 1 : 0.25 + 0.75 * scene.lit
                property vector3d heart: Qt.vector3d(0, 0, 0).minus(small.position).normalized()
                property vector3d crown: Qt.vector3d(0, 27, 0).minus(small.position).normalized()
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }
        Clouds { side: -1; many: [6, 11, 16][view.quality] }
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.95; adjustmentSaturation: 1.38; vignetteStrength: 13 }

        Node {
            id: eye
            position: Qt.vector3d(scene.aimX, scene.aimY, 0)
            eulerRotation: Qt.vector3d(-scene.above + pilot.steerY * 7 + pilot.orbitY * 0.5, scene.around - pilot.steerX * 13 - pilot.orbitX, 0)
            PerspectiveCamera {
                id: camera
                z: scene.reach
                eulerRotation.z: scene.roll
                fieldOfView: 45
                clipNear: 0.3
                clipFar: 4000
            }
        }

        Model {
            source: "#Sphere"
            depthBias: 1e6
            position: camera.scenePosition
            scale: Qt.vector3d(30, 30, 30)
            materials: Lit {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                property TextureInput picture: TextureInput {
                    texture: Texture { sourceItem: heavens; tilingModeHorizontal: Texture.ClampToEdge; tilingModeVertical: Texture.ClampToEdge }
                }
                vertexShader: "far.vert"
                fragmentShader: "far.frag"
            }
        }

        Model {
            visible: !scene.woven
            geometry: Shape { parts: scene.tree.threads }
            materials: Strands { pulled: 1 }
        }
        Model {
            visible: scene.woven
            geometry: Shape { parts: scene.tree.wood }
            materials: Lit { vertexShader: "wood.vert"; fragmentShader: "wood.frag" }
        }
        Model {
            visible: scene.woven
            geometry: Shape { parts: scene.tree.fibers }
            materials: Strands {}
        }
        Model {
            visible: scene.leafy > 0
            geometry: Shape { parts: scene.tree.leaves }
            materials: Lit {
                property real leafy: scene.leafy
                property real gust: scene.gust
                property TextureInput mask: TextureInput { texture: LogoMask {} }
                vertexShader: "leaf.vert"
                fragmentShader: "leaf.frag"
            }
        }
        Model {
            // The mark, in the heart of it all, turning its face to whoever looks.
            z: 1.6
            scale: Qt.vector3d(0.33, 0.33, 0.33).times(1 + ambient.audio.kick * 0.05)
            eulerRotation.y: eye.eulerRotation.y * 0.55
            geometry: LogoGeometry { depth: 2.4; bevel: 0.16 }
            materials: Lit {
                property real shine: scene.woven ? 0.8 : scene.lit
                vertexShader: "mark.vert"
                fragmentShader: "mark.frag"
            }
        }
        Model {
            source: "#Rectangle"
            visible: scene.woven
            instancing: Copies { instanceCount: [140, 260, 420][view.quality] }
            materials: Lit {
                property real shown: scene.smooth(9, 30, scene.reach)
                depthDrawMode: Material.NeverDepthDraw
                sourceBlend: CustomMaterial.SrcAlpha
                destinationBlend: CustomMaterial.One
                vertexShader: "spark.vert"
                fragmentShader: "spark.frag"
            }
        }
        Clouds { side: 1; many: [3, 5, 7][view.quality] }
        Model {
            source: "#Rectangle"
            visible: scene.flash > 0
            instancing: Copies { instanceCount: 1 }
            depthBias: -1e6
            materials: Lit {
                property real flash: scene.flash
                property real aspect: scene.width / Math.max(1, scene.height)
                depthDrawMode: Material.NeverDepthDraw
                sourceBlend: CustomMaterial.SrcAlpha
                destinationBlend: CustomMaterial.OneMinusSrcAlpha
                vertexShader: "rush.vert"
                fragmentShader: "rush.frag"
            }
        }
    }
}
