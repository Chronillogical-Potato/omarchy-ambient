#!/usr/bin/env python3
"""Write the scene's shaders from the sources in this folder.

    python3 generate.py [folder]     (default: the scene's own folder)

`@common` and `@track` stand for common.glsl and for its track functions.
Text between /*X*/ and /*x*/ is kept only in the shaders that ask for part X:
a shader without `discard`, or without the wet reflections, is cheaper on
tile-based GPUs. Edit these files, never the generated shaders.
"""
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent
OUT = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else HERE.parent
PARTS = "BCPNFSM"
# source: {shader: the parts it keeps}
CUTS = {
    "sky.frag": {"sky.frag": "S", "wet.frag": "M"},
    "car.frag": {
        "body.frag": "BCN", "skin.frag": "BN", "part.frag": "PN",
        "body-wet.frag": "BCF", "skin-wet.frag": "BF", "part-wet.frag": "PF",
    },
    "solid.vert": {"body.vert": "B", "solid.vert": ""},
    "road.frag": {"road.frag": "N", "far.frag": "F"},
}

common = (HERE / "common.glsl").read_text()


def between(start, end):
    first = common.index(start)
    return common[first:common.index(end, first)]


def cut(text, keep):
    # N and F go first: they hold other parts.
    for part in "NF" + PARTS:
        text = re.sub(
            rf"/\*{part}\*/(.*?)/\*{part.lower()}\*/",
            lambda found: found.group(1) if part in keep else "",
            text, flags=re.S)
    return text


track = between("// Whole numbers", "float hash2(") + between("// The track.", "// Rings of light")
for source in sorted(HERE.glob("*.vert")) + sorted(HERE.glob("*.frag")):
    text = source.read_text().replace("@common\n", common).replace("@track\n", track)
    for name, keep in CUTS.get(source.name, {source.name: ""}).items():
        (OUT / name).write_text(cut(text, keep))
