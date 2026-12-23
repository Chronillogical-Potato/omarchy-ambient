import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

// The look the Omarchy scenes share: HDR glow on dark themes, almost none on
// light ones, and antialiasing that follows the view's quality.
ExtendedSceneEnvironment {
    required property ThemeColors colors
    property int quality: 2
    property real glow: 1

    clearColor: colors.background
    backgroundMode: SceneEnvironment.Color
    antialiasingMode: quality > 0 ? SceneEnvironment.MSAA : SceneEnvironment.NoAA
    antialiasingQuality: quality > 1 ? SceneEnvironment.High : SceneEnvironment.Medium
    tonemapMode: SceneEnvironment.TonemapModeLinear
    glowEnabled: true
    glowQualityHigh: quality > 1
    glowStrength: 1.0 - colors.light * 0.55
    glowIntensity: (0.8 - colors.light * 0.55) * glow
    glowBloom: 0.0
    glowHDRMinimumValue: 0.88 + colors.light * 0.45
    glowBlendMode: ExtendedSceneEnvironment.GlowBlendMode.Screen
    glowLevel: ExtendedSceneEnvironment.GlowLevel.Two | ExtendedSceneEnvironment.GlowLevel.Three
        | ExtendedSceneEnvironment.GlowLevel.Four | ExtendedSceneEnvironment.GlowLevel.Five
    vignetteEnabled: colors.light < 0.5
    vignetteStrength: 9
    vignetteRadius: 0.36
    ditheringEnabled: true
    colorAdjustmentsEnabled: true
    adjustmentSaturation: 1.2
    adjustmentContrast: 1.04
}
