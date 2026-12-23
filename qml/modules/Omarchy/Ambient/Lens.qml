import QtQuick
import QtQuick3D

// The look the Omarchy scenes share: HDR glow on dark themes, almost none on
// light ones, and antialiasing that follows the view's quality. The glow takes
// four small passes, a quarter of the picture and down from there, and a fifth
// puts it all together: ExtendedSceneEnvironment has the same look in fifteen,
// which costs an Apple M2 some 4 ms more in every frame.
SceneEnvironment {
    id: env
    required property ThemeColors colors
    property int quality: 2
    property real glow: 1
    property bool vignetteEnabled: colors.light < 0.5
    property real vignetteStrength: 9
    property real vignetteRadius: 0.36
    property real adjustmentSaturation: 1.2
    property real adjustmentContrast: 1.04

    clearColor: colors.background
    backgroundMode: SceneEnvironment.Color
    antialiasingMode: quality > 0 ? SceneEnvironment.MSAA : SceneEnvironment.NoAA
    antialiasingQuality: quality > 1 ? SceneEnvironment.High : SceneEnvironment.Medium
    tonemapMode: SceneEnvironment.TonemapModeNone

    component Glow: Buffer {
        format: Buffer.RGBA16F
        textureFilterOperation: Buffer.Linear
        textureCoordOperation: Buffer.ClampToEdge
        bufferFlags: Buffer.None
    }

    effects: Effect {
        property real glowStrength: 1.0 - env.colors.light * 0.55
        property real glowIntensity: (0.8 - env.colors.light * 0.55) * env.glow
        property real glowMin: 0.88 + env.colors.light * 0.45
        property real vignetteOn: env.vignetteEnabled ? 1.0 : 0.0
        property real vignetteStrength: env.vignetteStrength
        property real vignetteRadius: env.vignetteRadius
        property real adjustmentSaturation: env.adjustmentSaturation
        property real adjustmentContrast: env.adjustmentContrast
        readonly property TextureInput glow2: TextureInput { texture: Texture {} }
        readonly property TextureInput glow3: TextureInput { texture: Texture {} }
        readonly property TextureInput glow4: TextureInput { texture: Texture {} }
        readonly property TextureInput glow5: TextureInput { texture: Texture {} }

        Shader { id: down; stage: Shader.Fragment; shader: "lens-down.frag" }
        Shader { id: blur; stage: Shader.Fragment; shader: "lens-blur.frag" }
        Shader { id: tone; stage: Shader.Fragment; shader: "lens-tone.frag" }
        Glow { id: buf2; name: "buf2"; sizeMultiplier: 0.25 }
        Glow { id: buf3; name: "buf3"; sizeMultiplier: 0.125 }
        Glow { id: buf4; name: "buf4"; sizeMultiplier: 0.0625 }
        Glow { id: buf5; name: "buf5"; sizeMultiplier: 0.03125 }

        passes: [
            Pass { shaders: [down]; output: buf2 },
            Pass { shaders: [blur]; output: buf3; commands: BufferInput { buffer: buf2 } },
            Pass { shaders: [blur]; output: buf4; commands: BufferInput { buffer: buf3 } },
            Pass { shaders: [blur]; output: buf5; commands: BufferInput { buffer: buf4 } },
            Pass {
                shaders: [tone]
                commands: [
                    BufferInput { buffer: buf2; sampler: "glow2" },
                    BufferInput { buffer: buf3; sampler: "glow3" },
                    BufferInput { buffer: buf4; sampler: "glow4" },
                    BufferInput { buffer: buf5; sampler: "glow5" }
                ]
            }
        ]
    }
}
