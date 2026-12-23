import QtQuick
import QtQuick3D

// Every lit cell of the marks, one per pixel, for shaders that build them out
// of many small things: red is the column and green the row, both times 255,
// and blue is 0 past the end of the list. Row 0 holds the icon's 95 cells and
// row 1 the wordmark's 738.
Texture {
    readonly property int iconCount: 95
    readonly property int wordmarkCount: 738
    source: Qt.resolvedUrl("cells.png")
    generateMipmaps: false
    minFilter: Texture.Nearest
    magFilter: Texture.Nearest
    mipFilter: Texture.None
    tilingModeHorizontal: Texture.ClampToEdge
    tilingModeVertical: Texture.ClampToEdge
}
