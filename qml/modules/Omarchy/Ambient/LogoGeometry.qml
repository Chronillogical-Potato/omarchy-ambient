import QtQuick
import QtQuick3D.Helpers
import "logo.js" as Logo

// The Omarchy mark as beveled geometry, one unit per cell and facing +z:
// "icon" is 15 x 15, "wordmark" 81 x 19. Two texture coordinate sets come with
// it: UV0.x runs 0..1 along the strokes and UV0.y tells front (0), bevel (0.5)
// and side (1) apart; UV1 is the center of the cell.
ProceduralMesh {
    id: mesh
    property string mark: "icon"
    property real depth: 2
    property real bevel: 0.14
    // Closes every cell, for scenes that take the mark apart.
    property bool split: false
    // As few triangles as it takes and no bevel, for swarms of small copies.
    property bool plain: false

    Component.onCompleted: {
        const g = ambient.kept(["logo", mark, depth, plain ? "plain" : bevel, split ? "split" : "whole"].join("-"),
                               () => plain ? Logo.slab(mark, depth) : Logo.build(mark, depth, bevel, split));
        positions = g.positions;
        normals = g.normals;
        uv0s = g.uv0s;
        uv1s = g.uv1s;
        indexes = g.indexes;
    }
}
