#!/usr/bin/env python3
"""Write the three Zonda HH scenes from the sources in this folder.

    python3 generate.py [folder]     (default: the folder that holds them all)

The same car, game and cameras run on three roads: part R is the neon circuit of
omarchy-zonda-hh, V the bridge of omarchy-zonda-bifrost and T the race through Tokyo of
omarchy-zonda-tokyo. U is what the circuit shares with Tokyo, D what the bridge does,
and Q what is not a race. A file in bifrost/ or tokyo/ stands for the one of the same
name here, or is only for that road.

`@common` and `@track` stand for common.glsl and for its track functions.
Text between /*X*/ and /*x*/ is kept only in the shaders that ask for part X:
a shader without `discard`, or without the wet reflections, is cheaper on
tile-based GPUs. Edit these files, never the generated shaders.
"""
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent
OUT = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else HERE.parent.parent
PARTS = "BCPNFSMRVTUDQ"
# scene: the parts it keeps, and where its own sources are
ROADS = {
    "omarchy-zonda-hh": ("RUQ", None),
    "omarchy-zonda-bifrost": ("VDQ", HERE / "bifrost"),
    "omarchy-zonda-tokyo": ("TUD", HERE / "tokyo"),
}
# Shared shaders that a road has no use for.
WITHOUT = {"omarchy-zonda-tokyo": ["gate.vert", "gate.frag"]}
WHOLE = ["scene.qml", "track.js"]
COPIED = ["car.js", "Hud.qml", "flame.frag", "glass.vert"]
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
norse = (HERE / "bifrost" / "norse.glsl").read_text()
blade = (HERE / "bifrost" / "blade.glsl").read_text()
street = (HERE / "tokyo" / "street.glsl").read_text()
word = (HERE / "tokyo" / "word.glsl").read_text()
haze = (HERE / "tokyo" / "haze.glsl").read_text()
place = (HERE / "tokyo" / "place.glsl").read_text()
for road, (part, own) in ROADS.items():
    folder = OUT / road
    folder.mkdir(parents=True, exist_ok=True)
    sources = {f.name: f for ending in ("*.vert", "*.frag") for f in HERE.glob(ending)}
    if own:
        sources |= {f.name: f for ending in ("*.vert", "*.frag") for f in own.glob(ending)}
        for extra in [*own.glob("*.js"), *own.glob("*.qml")]:
            (folder / extra.name).write_text(extra.read_text())
        for image in own.glob("*.png"):
            (folder / image.name).write_bytes(image.read_bytes())
        for name in COPIED:
            (folder / name).write_text((HERE.parent / name).read_text())
    for name in WHOLE:
        (folder / name).write_text(cut((HERE / name).read_text(), part))
    for source in sources.values():
        if source.name in WITHOUT.get(road, []):
            continue
        text = source.read_text().replace("@common\n", common).replace("@track\n", track).replace("@norse\n", norse).replace("@blade\n", blade).replace("@street\n", street).replace("@place\n", place).replace("@word\n", word).replace("@haze\n", haze)
        for name, keep in CUTS.get(source.name, {source.name: ""}).items():
            (folder / name).write_text(cut(text, keep + part))
