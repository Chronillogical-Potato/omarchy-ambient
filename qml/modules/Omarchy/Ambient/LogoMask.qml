import QtQuick
import QtQuick3D

// The mark as a texture for shaders, with 5 empty cells on every side (25 x 25
// cells for the icon, 91 x 29 for the wordmark). Red is the mark, green a tight
// glow around it and blue a wide one.
Texture {
    property string mark: "icon"
    source: Qt.resolvedUrl(mark + "-mask.png")
    generateMipmaps: true
    mipFilter: Texture.Linear
    tilingModeHorizontal: Texture.ClampToEdge
    tilingModeVertical: Texture.ClampToEdge
}
