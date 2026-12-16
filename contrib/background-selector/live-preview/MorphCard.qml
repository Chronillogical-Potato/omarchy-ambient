pragma ComponentBehavior: Bound
import QtQuick

// One selector card drawn by a single ShaderEffect: the photo, cover-cropped
// like Image.PreserveAspectCrop, inside a parallelogram that morphs into a
// rounded rectangle, with a dim tint and an inner stroke. No layer and no FBO,
// so a card costs one textured quad however its shape animates.
//
//   MorphCard {
//       width: 384; height: 238
//       source: poster.thumb
//       heroSource: isCurrent ? poster.full : ""
//       skew: isCurrent ? 0 : 28
//       radius: isCurrent ? 10 : 0
//       borderWidth: isCurrent ? 3 : 1
//       dimColor: Qt.rgba(0, 0, 0, isCurrent ? 0 : 0.42)
//       dpr: Screen.devicePixelRatio
//   }
//
// Until the first thumbnail decodes, the card is a plain fallbackColor shape
// with its stroke; a later source change keeps the previous picture meanwhile. A hero image cross-fades in once it is ready and is replaced by the
// thumbnail at once when it goes away, so a card never flashes empty. If the
// shader cannot load (a scene graph without shader support), a plain Rectangle
// and Image take its place, as on the software scene graph.
Item {
    id: root

    // The thumbnail, decoded asynchronously at thumbWidth x thumbHeight.
    property url source
    // An optional larger copy, decoded at heroWidth x heroHeight and faded in
    // over the thumbnail once ready. Empty to release it.
    property url heroSource
    property int thumbWidth: 384
    property int thumbHeight: 238
    property int heroWidth: 768
    property int heroHeight: 475

    // Horizontal lean in pixels: positive puts the top-left corner at x = skew,
    // negative mirrors it. 0 gives a rectangle.
    property real skew: 28
    property real radius: 0
    property real borderWidth: 1
    property color borderColor: "#ffffff"
    // Drawn over the photo; its alpha is the strength of the tint.
    property color dimColor: Qt.rgba(0, 0, 0, 0.42)
    // The card while no thumbnail is ready.
    property color fallbackColor: "#14171c"
    // Sets the width of the anti-aliased edge: one device pixel.
    property real dpr: 1.0
    property bool mipmap: false
    // How long the hero image takes to fade in, in milliseconds.
    property int heroFadeDuration: 180

    // Image.status of the thumbnail, for callers that wait for it.
    readonly property int imageStatus: thumbImg.status
    readonly property bool heroReady: heroImg.status === Image.Ready
    // False when the fallback draws the card: the shader failed to load, or the
    // scene graph has no shaders at all (the software backend leaves a
    // ShaderEffect blank without reporting an error).
    readonly property bool shaderActive: effect.status !== ShaderEffect.Error
        && root.GraphicsInfo.api !== GraphicsInfo.Software
        && root.GraphicsInfo.api !== GraphicsInfo.OpenVG

    // ShaderEffect passes a vector4d through as is, where a color's
    // conversion has varied between Qt versions: premultiply here.
    function premultiplied(c) {
        return Qt.vector4d(c.r * c.a, c.g * c.a, c.b * c.a, c.a)
    }

    Image {
        id: thumbImg
        // True where Qt (6.8+) can keep the previous picture while a new source
        // decodes: then a card whose source changes keeps showing the old one,
        // instead of dropping to fallbackColor until the new one is ready.
        property bool retains: false
        Component.onCompleted: {
            if ("retainWhileLoading" in thumbImg) {
                thumbImg.retainWhileLoading = true
                thumbImg.retains = true
            }
        }
        visible: false
        asynchronous: true
        cache: false
        source: root.source
        // Decoded to cover the size rather than fit inside it: the shader crops.
        fillMode: Image.PreserveAspectCrop
        sourceSize: Qt.size(root.thumbWidth, root.thumbHeight)
        mipmap: root.mipmap
        smooth: true
    }

    Image {
        id: heroImg
        visible: false
        asynchronous: true
        cache: false
        // An empty heroSource unloads it and releases its texture.
        source: root.heroSource
        fillMode: Image.PreserveAspectCrop
        sourceSize: Qt.size(root.heroWidth, root.heroHeight)
        mipmap: root.mipmap
        smooth: true
        onStatusChanged: {
            heroFade.stop()
            if (status === Image.Ready) {
                effect.heroMix = 0
                heroFade.start()
            } else {
                effect.heroMix = 0
            }
        }
    }

    NumberAnimation {
        id: heroFade
        target: effect
        property: "heroMix"
        from: 0
        to: 1
        duration: root.heroFadeDuration
        easing.type: Easing.OutCubic
    }

    ShaderEffect {
        id: effect
        anchors.fill: parent
        visible: root.shaderActive
        fragmentShader: Qt.resolvedUrl("shaders/morphcard.frag.qsb")
        // Qt fills qt_SubRect_src and qt_SubRect_heroSrc, so a thumbnail
        // that went into the scene graph's atlas is sampled in place instead
        // of being copied out into a texture of its own.
        supportsAtlasTextures: true
        blending: true

        // Until the hero is ready, its sampler reads the thumbnail: no sampler
        // is ever unbound, and heroMix has nothing different to blend.
        property var src: thumbImg
        property var heroSrc: root.heroReady ? heroImg : thumbImg

        property vector2d cardSize: Qt.vector2d(width, height)
        property vector2d texSize: Qt.vector2d(Math.max(1, thumbImg.implicitWidth), Math.max(1, thumbImg.implicitHeight))
        property vector2d heroTexSize: root.heroReady
            ? Qt.vector2d(Math.max(1, heroImg.implicitWidth), Math.max(1, heroImg.implicitHeight))
            : texSize
        property real skew: root.skew
        property real radius: root.radius
        property real borderWidth: root.borderWidth
        property real aa: 0.5 / Math.max(0.25, root.dpr)
        property vector4d borderColor: root.premultiplied(root.borderColor)
        property vector4d dimColor: root.premultiplied(root.dimColor)
        property vector4d bgColor: root.premultiplied(root.fallbackColor)
        property real heroMix: 0
        // Status is Loading while a new source decodes, even when the old
        // picture is retained: it still has a texture to draw then.
        property real hasTex: thumbImg.status === Image.Ready
            || (thumbImg.retains && thumbImg.status === Image.Loading && thumbImg.implicitWidth > 0) ? 1 : 0
    }

    // Without the shader: the same photo, tint and stroke, sheared by a
    // transform. Corners are not rounded inside the clip; it only has to work.
    Loader {
        anchors.fill: parent
        active: !root.shaderActive
        sourceComponent: Item {
            id: fallbackCard
            readonly property real k: Math.max(-width, Math.min(width, root.skew))
            readonly property real squeeze: width > 0 ? (width - Math.abs(k)) / width : 1
            transform: Matrix4x4 {
                matrix: Qt.matrix4x4(
                    fallbackCard.squeeze, fallbackCard.height > 0 ? -fallbackCard.k / fallbackCard.height : 0, 0, Math.max(0, fallbackCard.k),
                    0, 1, 0, 0,
                    0, 0, 1, 0,
                    0, 0, 0, 1)
            }
            Rectangle {
                anchors.fill: parent
                radius: root.radius
                color: root.fallbackColor
                clip: true
                Image {
                    anchors.fill: parent
                    source: root.heroReady ? heroImg.source : thumbImg.source
                    sourceSize: root.heroReady ? heroImg.sourceSize : thumbImg.sourceSize
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    cache: false
                    visible: status === Image.Ready
                }
                Rectangle {
                    anchors.fill: parent
                    color: root.dimColor
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: root.radius
                color: "transparent"
                border.width: root.borderWidth
                border.color: root.borderColor
            }
        }
    }
}
