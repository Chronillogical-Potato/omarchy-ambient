import QtQuick
import QtQuick3D

// How far the mark's outline is, in the frame of LogoMask: 0.5 + cells / 8 in
// every channel, below 0.5 inside. For tubes, rims and marching into the mark.
Texture {
    property string mark: "icon"
    source: Qt.resolvedUrl(mark + "-sdf.png")
    generateMipmaps: false
    minFilter: Texture.Linear
    magFilter: Texture.Linear
    mipFilter: Texture.None
    tilingModeHorizontal: Texture.ClampToEdge
    tilingModeVertical: Texture.ClampToEdge
}
