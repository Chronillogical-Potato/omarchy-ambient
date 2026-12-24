.pragma library
// Extruded ribbon and architectural hall builders for Worldline.

function ribbon(segs, sides) {
    // Closed tubular extrusion: u around cross-section (0..1), v along time Z (0..1).
    var pos = [], nrm = [], uv0 = [], idx = [];
    var V = Qt.vector3d, U = Qt.vector2d;
    for (var j = 0; j <= segs; ++j) {
        var v = j / segs;
        for (var i = 0; i <= sides; ++i) {
            var u = i / sides;
            pos.push(V(u, v, 0));
            nrm.push(V(0, 1, 0));
            uv0.push(U(u, v));
            if (i > 0 && j > 0) {
                var b = j * (sides + 1) + i;
                var a = b - sides - 1;
                idx.push(a - 1, a, b, a - 1, b, b - 1);
            }
        }
    }
    return { positions: pos, normals: nrm, uv0s: uv0, indexes: idx };
}

function floor(nx, nz) {
    var pos = [], nrm = [], uv0 = [], idx = [];
    var V = Qt.vector3d, U = Qt.vector2d;
    for (var j = 0; j <= nz; ++j) {
        var v = j / nz;
        for (var i = 0; i <= nx; ++i) {
            var u = i / nx;
            pos.push(V(u * 2.0 - 1.0, 0, v * 2.0 - 1.0));
            nrm.push(V(0, 1, 0));
            uv0.push(U(u, v));
            if (i > 0 && j > 0) {
                var b = j * (nx + 1) + i;
                var a = b - nx - 1;
                idx.push(a - 1, a, b, a - 1, b, b - 1);
            }
        }
    }
    return { positions: pos, normals: nrm, uv0s: uv0, indexes: idx };
}

function build(segs) {
    return {
        tube: ribbon(segs, 10),
        floor: floor(36, 48)
    };
}
