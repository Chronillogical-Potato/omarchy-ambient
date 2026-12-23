import QtQuick
import QtQuick3D

// Deep space in the theme's colors, all around the camera: clouds, veins of
// light and stars. On light themes it is a pale sky with the same clouds.
Model {
    id: nebula
    required property ThemeColors colors
    property real time: 0
    // Extra light, 0..1, for explosions.
    property real flash: 0

    source: "#Sphere"
    depthBias: 1e6
    scale: Qt.vector3d(40, 40, 40)
    materials: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.FrontFaceCulling
        depthDrawMode: Material.NeverDepthDraw
        property real time: nebula.time
        property real light: nebula.colors.light
        property real blast: nebula.flash
        property color sky: nebula.colors.background
        property color hueA: nebula.colors.accent
        property color hueB: nebula.colors.magenta
        property color hueC: nebula.colors.cyan
        vertexShader: "nebula.vert"
        fragmentShader: "nebula.frag"
    }
}
