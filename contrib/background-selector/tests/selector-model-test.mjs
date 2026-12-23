#!/usr/bin/env node
// Unit tests for live-preview/SelectorModel.js, the pure model behind the
// unified theme and background selector. Run: node selector-model-test.mjs
import assert from "node:assert/strict"
import { createRequire } from "node:module"
import { dirname, join } from "node:path"
import { fileURLToPath } from "node:url"

const here = dirname(fileURLToPath(import.meta.url))
const M = createRequire(import.meta.url)(join(here, "../live-preview/SelectorModel.js"))

let passed = 0
const failures = []
function test(name, body) {
  try {
    body()
    passed++
    console.log("ok   " + name)
  } catch (error) {
    failures.push(name)
    console.log("FAIL " + name + "\n     " + String(error.message).split("\n").join("\n     "))
  }
}

// A ListModel as QML has it, counting what the sync does to it.
class FakeListModel {
  constructor() { this.rows = []; this.ops = { insert: 0, remove: 0, move: 0, set: 0 } }
  get count() { return this.rows.length }
  get(i) { return this.rows[i] }
  remove(i) { this.rows.splice(i, 1); this.ops.remove++ }
  insert(i, row) { this.rows.splice(i, 0, { ...row }); this.ops.insert++ }
  move(from, to, n) { this.rows.splice(to, 0, ...this.rows.splice(from, n)); this.ops.move++ }
  setProperty(i, name, value) { this.rows[i][name] = value; this.ops.set++ }
  keys() { return this.rows.map(row => row.key) }
  resetOps() { this.ops = { insert: 0, remove: 0, move: 0, set: 0 } }
}

const row = (...cols) => cols.join("\t")
const BACKGROUNDS = [
  row("image", "/w/forest.jpg", "Forest", "/c/forest.jpg", "", "/w/forest.jpg", "0", "0", "0", "0", "images"),
  row("image", "/w/dunes.png", "Dunes", "/c/dunes.jpg", "", "/w/dunes.png", "0", "0", "0", "0", "images"),
  row("parallax", "aurora-drift", "Aurora Drift", "/c/aurora.jpg", "", "aurora-drift", "0", "0", "0", "0", "parallax"),
  row("video", "/v/rain.mp4", "Rain", "", "/v/rain.mp4", "/v/rain.mp4", "0", "0", "0", "0", "videos"),
  row("video", "/v/city.mp4", "City Loop", "/c/city.jpg", "/v/city.mp4", "/v/city.mp4", "0", "0", "0", "0", "videos"),
  row("gl", "crystal-drift", "Crystal Drift", "/c/crystal.jpg", "", "crystal-drift", "0", "0", "0", "0", "animated"),
  row("audio", "neon-city", "Neon City", "/c/neon.jpg", "", "neon-city", "2", "60", "48", "1", "animated"),
  row("amiga", "amiga", "Amiga Demos", "/c/amiga.jpg", "", "amiga", "0", "0", "0", "0", "amiga"),
  row("web", "ocean", "Ocean Waves", "/c/ocean.jpg", "/s/ocean/index.html", "ocean", "-1", "30", "30", "0", "web")
].join("\n") + "\n"

const THEMES = [
  row("tokyo-night", "Tokyo Night", "/t/tokyo/preview.png", "1", "0", "dark", "#1a1b26", "#c0caf5", "#7aa2f7", "#f7768e", "#9ece6a", "#e0af68", "#bb9af7"),
  row("catppuccin-latte", "Catppuccin Latte", "/t/latte/preview.png", "0", "0", "light", "#eff1f5", "#4c4f69", "#1e66f5", "#d20f39", "#40a02b", "#df8e1d", "#8839ef"),
  row("my-custom", "My Custom", "", "0", "1", "dark", "101315", "E6EDF3", "89dceb", "ff0000", "nonsense", "00ff00", "")
].join("\n") + "\n"

// ------------------------------------------------------------ backgrounds
test("backgrounds: 11 columns parse into items with every field", () => {
  const { items } = M.parseBackgroundRows(BACKGROUNDS)
  assert.equal(items.length, 9)
  const neon = items[6]
  assert.deepEqual(neon, {
    index: 6, kind: "audio", type: "audio", id: "neon-city", path: "neon-city", name: "Neon City",
    preview: "/c/neon.jpg", media: "", applied: "neon-city", hasTuning: true,
    resSteps: 2, fpsLimit: 60, learnedFps: 48, learnedDensity: 1, category: "animated"
  })
  assert.equal(items[8].resSteps, -1)
  assert.equal(items[8].media, "/s/ocean/index.html")
  assert.deepEqual(items.map(item => item.index), [0, 1, 2, 3, 4, 5, 6, 7, 8])
})

test("backgrounds: grouped by the 6 categories in their fixed order", () => {
  const { categories, byCategory } = M.parseBackgroundRows(BACKGROUNDS)
  assert.deepEqual(categories.map(c => c.id), ["images", "parallax", "videos", "animated", "web", "amiga"])
  assert.deepEqual(categories.map(c => c.label), ["Images", "Parallax", "Videos", "Animated", "Web", "Amiga"])
  assert.deepEqual(categories.map(c => c.count), [2, 1, 2, 2, 1, 1])
  assert.deepEqual(categories.map(c => c.icon), ["\u{F0E09}", "\u{F0563}", "\u{F0567}", "\u{F040C}", "\u{F059F}", "\u{F0297}"])
  assert.deepEqual(byCategory.animated, [5, 6])
  assert.deepEqual(byCategory.amiga, [7])
  assert.deepEqual(categories[2].indices, [3, 4])
})

test("backgrounds: row order is kept inside a category even when rows interleave", () => {
  const tsv = [
    row("web", "b", "B", "p", "", "", "0", "0", "0", "0", "web"),
    row("image", "i1", "I1", "p", "", "", "0", "0", "0", "0", "images"),
    row("web", "a", "A", "p", "", "", "0", "0", "0", "0", "web"),
    row("image", "i0", "I0", "p", "", "", "0", "0", "0", "0", "images")
  ].join("\n")
  const { items, categories } = M.parseBackgroundRows(tsv)
  assert.deepEqual(categories.map(c => c.id), ["images", "web"])
  assert.deepEqual(categories[0].indices.map(i => items[i].id), ["i1", "i0"])
  assert.deepEqual(categories[1].indices.map(i => items[i].id), ["b", "a"])
})

test("backgrounds: empty categories are dropped unless asked for", () => {
  const tsv = row("web", "ocean", "Ocean", "p", "", "", "0", "0", "0", "0", "web")
  assert.deepEqual(M.parseBackgroundRows(tsv).categories.map(c => c.id), ["web"])
  const all = M.parseBackgroundRows(tsv, { keepEmpty: true }).categories
  assert.deepEqual(all.map(c => c.id), M.CATEGORY_ORDER)
  assert.deepEqual(all.map(c => c.count), [0, 0, 0, 0, 0, 1, 0, 0])
})

test("backgrounds: the screensaver accepts all non-image categories including videos, amiga and vibes", () => {
  const withVibes = BACKGROUNDS + "\n" + row("vibes", "vibes:neon-swarm", "Neon Swarm", "/p/neon.svg", "", "vibes:neon-swarm", "0", "0", "0", "0", "vibes")
  const { items, categories } = M.parseBackgroundRows(withVibes, { only: M.SCREENSAVER_CATEGORIES })
  assert.deepEqual(categories.map(c => c.id), ["parallax", "videos", "animated", "web", "amiga", "vibes"])
  assert.equal(M.canBeScreensaver(items[0]), true)
  assert.equal(M.canBeScreensaver(items[items.length - 1]), true)
  assert.equal(M.canBeScreensaver({ kind: "image", category: "images" }), false)
  assert.equal(M.matchesChoice(items[items.length - 1], "vibes:neon-swarm"), true)
  assert.equal(M.matchesChoice(items[items.length - 1], "none"), false)
})

test("backgrounds: legacy 6-column rows have no tuning and a category from the kind", () => {
  const tsv = [
    row("audio", "bars", "Bars", "/p/bars.jpg", "", "bars"),
    row("web", "aurora", "Aurora", "/p/aurora.jpg", "/s/aurora.html", "aurora"),
    row("image", "/w/a.jpg", "A", "/w/a.jpg", "", ""),
    row("video", "/v/a.mp4", "A", "/c/a.jpg", "/v/a.mp4", ""),
    row("amiga", "demo", "Demo", "/p/demo.png", "", "demo")
  ].join("\n")
  const { items, categories } = M.parseBackgroundRows(tsv)
  assert.deepEqual(items.map(item => item.category), ["animated", "web", "images", "videos", "amiga"])
  assert.equal(items[0].hasTuning, false)
  assert.equal(items[0].resSteps, 0)
  assert.equal(items[0].fpsLimit, 0)
  assert.deepEqual(categories.map(c => c.id), ["images", "videos", "animated", "web", "amiga"])
})

test("backgrounds: legacy 10-column rows keep their tuning", () => {
  const tsv = row("audio", "bars", "Bars", "/p/bars.jpg", "", "bars", "-2", "90", "75", "3")
  const item = M.parseBackgroundRows(tsv).items[0]
  assert.equal(item.hasTuning, true)
  assert.deepEqual([item.resSteps, item.fpsLimit, item.learnedFps, item.learnedDensity], [-2, 90, 75, 3])
  assert.equal(item.category, "animated")
})

test("backgrounds: malformed input never throws and never yields a broken item", () => {
  for (const input of [undefined, null, "", "\n\n", "garbage", "a\tb\tc", "\t\t\t\t", 42]) {
    const parsed = M.parseBackgroundRows(input)
    assert.deepEqual(parsed.items, [])
    assert.deepEqual(parsed.categories, [])
  }
  const mixed = "junk line\n" + row("gl", "x", "", "", "", "", "oops", "nope", "", "", "nowhere") + "\r\n\n"
  const { items } = M.parseBackgroundRows(mixed)
  assert.equal(items.length, 1)
  assert.equal(items[0].name, "x")
  assert.equal(items[0].category, "animated")
  assert.deepEqual([items[0].resSteps, items[0].fpsLimit, items[0].learnedFps], [0, 0, 0])
})

test("backgrounds: an unknown kind with an unknown category lands in animated", () => {
  assert.equal(M.parseBackgroundRows(row("hologram", "h", "H", "p")).items[0].category, "animated")
})

// ----------------------------------------------------------------- themes
test("themes: 13 columns parse into theme items with a palette", () => {
  const themes = M.parseThemeRows(THEMES)
  assert.equal(themes.length, 3)
  const { id, name, preview, active, deletable, mode, bg, fg, accent, swatches } = themes[0]
  assert.deepEqual({ id, name, preview, active, deletable, mode, bg, fg, accent, swatches }, {
    id: "tokyo-night", name: "Tokyo Night", preview: "/t/tokyo/preview.png", active: true, deletable: false,
    mode: "dark", bg: "#1a1b26", fg: "#c0caf5", accent: "#7aa2f7",
    swatches: ["#f7768e", "#9ece6a", "#e0af68", "#bb9af7"]
  })
  assert.equal(themes[1].mode, "light")
  assert.equal(themes[1].active, false)
  assert.equal(themes[0].kind, "theme")
  assert.equal(themes[0].path, "tokyo-night")
})

test("themes: colors are normalized and bad ones dropped", () => {
  const custom = M.parseThemeRows(THEMES)[2]
  assert.equal(custom.deletable, true)
  assert.equal(custom.bg, "#101315")
  assert.equal(custom.fg, "#e6edf3")
  assert.equal(custom.accent, "#89dceb")
  assert.deepEqual(custom.swatches, ["#ff0000", "#00ff00"])
  assert.equal(M.hexColor("#ABC"), "#abc")
  assert.equal(M.hexColor("red"), "")
  assert.equal(M.hexColor("url(javascript:1)"), "")
})

test("themes: short and empty input is tolerated", () => {
  assert.deepEqual(M.parseThemeRows(""), [])
  assert.deepEqual(M.parseThemeRows(null), [])
  const [bare] = M.parseThemeRows("just-a-name\n")
  assert.equal(bare.id, "just-a-name")
  assert.equal(bare.name, "just-a-name")
  assert.equal(bare.active, false)
  assert.equal(bare.deletable, false)
  assert.equal(bare.mode, "dark")
  assert.deepEqual(bare.swatches, [])
})

// ----------------------------------------------------------------- filter
test("filter: empty query matches everything and counts every category", () => {
  const { items } = M.parseBackgroundRows(BACKGROUNDS)
  const result = M.filterItems(items, "")
  assert.equal(result.total, 9)
  assert.deepEqual(result.indices, [0, 1, 2, 3, 4, 5, 6, 7, 8])
  assert.deepEqual(result.counts, { images: 2, parallax: 1, videos: 2, animated: 2, web: 1, amiga: 1 })
})

test("filter: case-insensitive substring over name, id and kind, across categories", () => {
  const { items } = M.parseBackgroundRows(BACKGROUNDS)
  const drift = M.filterItems(items, "DRIFT")
  assert.deepEqual(drift.indices.map(i => items[i].id), ["aurora-drift", "crystal-drift"])
  assert.deepEqual(drift.counts, { parallax: 1, animated: 1 })
  assert.deepEqual(M.filterItems(items, "mp4").indices, [3, 4])
  assert.deepEqual(M.filterItems(items, "video").counts, { videos: 2 })
  assert.deepEqual(M.filterItems(items, "neon city").indices, [6])
  assert.deepEqual(M.filterItems(items, "crystal drift").indices, [5])
  assert.deepEqual(M.filterItems(items, "  ocean  ").indices, [8])
})

test("filter: no match gives an empty result, and odd input is safe", () => {
  const { items } = M.parseBackgroundRows(BACKGROUNDS)
  assert.deepEqual(M.filterItems(items, "zzz"), { indices: [], counts: {}, total: 0 })
  assert.deepEqual(M.filterItems(null, "a"), { indices: [], counts: {}, total: 0 })
  assert.equal(M.filterItems(items, ".*").total, 0)
})

test("filter: a directory in an id does not match, only its file name", () => {
  const { items } = M.parseBackgroundRows(BACKGROUNDS)
  assert.equal(M.filterItems(items, "/w/").total, 0)
  assert.deepEqual(M.filterItems(items, "forest.jpg").indices, [0])
})

test("filter: themes match by name and id, counted under one category", () => {
  const themes = M.parseThemeRows(THEMES)
  assert.deepEqual(M.filterItems(themes, "latte").indices, [1])
  assert.deepEqual(M.filterItems(themes, "MY CUSTOM").indices, [2])
  assert.deepEqual(M.filterItems(themes, "t").counts, { themes: 3 })
})

test("filter: indicesInCategory keeps a category's matches in order", () => {
  const { items } = M.parseBackgroundRows(BACKGROUNDS)
  const all = M.filterItems(items, "").indices
  assert.deepEqual(M.indicesInCategory(items, all, "animated"), [5, 6])
  assert.deepEqual(M.indicesInCategory(items, all, "amiga"), [7])
  assert.deepEqual(M.indicesInCategory(items, M.filterItems(items, "drift").indices, "animated"), [5])
  assert.deepEqual(M.indicesInCategory(items, all, "nope"), [])
})

test("lookup: by id, by what is applied, by category", () => {
  const { items, categories } = M.parseBackgroundRows(BACKGROUNDS)
  assert.equal(M.indexOfId(items, "ocean"), 8)
  assert.equal(M.indexOfId(items, "missing"), -1)
  assert.equal(M.indexOfApplied(items, "/v/city.mp4"), 4)
  assert.equal(M.indexOfApplied(items, ""), -1)
  assert.equal(M.indexOfApplied(items, "unknown"), -1)
  assert.equal(M.categoryIndexFor(categories, "videos"), 2)
  assert.equal(M.categoryIndexFor(categories, "themes"), -1)
  // An empty applied column falls back to the id.
  const bare = M.parseBackgroundRows([
    row("gl", "a", "A", "p", "", "", "0", "0", "0", "0", "animated"),
    row("gl", "b", "B", "p", "", "", "0", "0", "0", "0", "animated")
  ].join("\n")).items
  assert.equal(M.indexOfApplied(bare, "b"), 1)
  assert.equal(M.indexOfApplied(bare, ""), -1)
})

test("tuning: parallax, gl, ASCII and web scenes are tunable, the rest are not", () => {
  const { items } = M.parseBackgroundRows(BACKGROUNDS)
  assert.deepEqual(items.filter(M.tunable).map(i => i.kind), ["parallax", "gl", "audio", "web"])
  assert.equal(M.tunable(null), false)
  assert.equal(M.tunable(M.parseThemeRows(THEMES)[0]), false)
})

// ---------------------------------------------------------------- posters
test("posters: a --cache-posters line patches one item in place", () => {
  const { items } = M.parseBackgroundRows(BACKGROUNDS)
  const before = items.map(item => item.preview)
  assert.equal(items[3].preview, "")
  assert.equal(M.applyPosterLine(items, "/v/rain.mp4\t/c/rain.jpg"), 3)
  assert.equal(items[3].preview, "/c/rain.jpg")
  before[3] = "/c/rain.jpg"
  assert.deepEqual(items.map(item => item.preview), before)
  assert.equal(M.applyPosterLine(items, "/v/rain.mp4\t/c/rain.jpg"), -1)
  assert.equal(M.applyPosterLine(items, "/v/unknown.mp4\t/c/x.jpg"), -1)
  assert.equal(M.applyPosterLine(items, "no tab here"), -1)
  assert.equal(M.applyPosterLine(items, ""), -1)
  assert.deepEqual(M.parsePosterLine("id\t/p.jpg\r"), { id: "id", poster: "/p.jpg", kind: "" })
})

test("posters: a theme thumbnail line lands on its theme and keeps the full picture", () => {
  const themes = M.parseThemeRows(THEMES)
  assert.equal(M.needsThemeThumb(themes[0]), true)
  assert.equal(M.needsThemeThumb(themes[2]), false)
  // --cache-theme-thumbs: "<id>\t<path>".
  assert.equal(M.applyPosterLine(themes, "tokyo-night\t/c/thumbs/tokyo-night.jpg"), 0)
  assert.equal(themes[0].preview, "/c/thumbs/tokyo-night.jpg")
  assert.equal(themes[0].full, "/t/tokyo/preview.png")
  assert.equal(M.needsThemeThumb(themes[0]), false)
  // --cache-posters: "theme\t<id>\t<path>".
  assert.deepEqual(M.parsePosterLine("theme\tcatppuccin-latte\t/c/thumbs/latte.jpg\r"),
    { id: "catppuccin-latte", poster: "/c/thumbs/latte.jpg", kind: "theme" })
  assert.equal(M.applyPosterLine(themes, "theme\tcatppuccin-latte\t/c/thumbs/latte.jpg"), 1)
  assert.equal(themes[1].preview, "/c/thumbs/latte.jpg")
  assert.equal(themes[1].full, "/t/latte/preview.png")
  // A second thumbnail never takes the place of the full picture.
  assert.equal(M.applyPosterLine(themes, "catppuccin-latte\t/c/thumbs/latte-2.jpg"), 1)
  assert.equal(themes[1].full, "/t/latte/preview.png")
  // A theme with no picture gets one and has no full picture to keep.
  assert.equal(M.applyPosterLine(themes, "theme\tmy-custom\t/c/thumbs/my-custom.jpg"), 2)
  assert.equal(themes[2].full, undefined)
  assert.equal(M.applyPosterLine(themes, "theme\tmy-custom\t/c/thumbs/my-custom.jpg"), -1)
  assert.equal(M.parsePosterLine("theme\t\t/c/x.jpg"), null)
  assert.equal(M.parsePosterLine("theme\tid\t"), null)
})

test("posters: a theme line never lands on a background of the same id", () => {
  const { items } = M.parseBackgroundRows(BACKGROUNDS)
  const before = items.map(i => i.preview)
  assert.equal(M.applyPosterLine(items, "theme\tneon-city\t/c/thumbs/neon-city.jpg"), -1)
  assert.equal(M.applyPosterLine(items, "theme\t/v/rain.mp4\t/c/rain.jpg"), -1)
  assert.deepEqual(items.map(i => i.preview), before)
  assert.equal(items.some(i => i.full !== undefined), false)
  // A video poster keeps no "full": the hero shows the poster itself.
  assert.equal(M.applyPosterLine(items, "/v/rain.mp4\t/c/rain.jpg"), 3)
  assert.equal(items[3].full, undefined)
  assert.equal(M.needsThemeThumb(items[0]), false)
  assert.equal(M.needsThemeThumb(null), false)
})

// -------------------------------------------------------------- selection
test("selection: a position of the visible list is always a number", () => {
  assert.equal(M.indexAtPos([4, 7, 9], 0, 2), 4)
  assert.equal(M.indexAtPos([4, 7, 9], 2, 2), 9)
  // Empty or stale lists, and positions past them, give the fallback: an int
  // property never sees undefined.
  assert.equal(M.indexAtPos([], 0, 2), 2)
  assert.equal(M.indexAtPos([4], 1, 2), 2)
  assert.equal(M.indexAtPos([4], -1, 2), 2)
  assert.equal(M.indexAtPos(undefined, 0, 0), 0)
  assert.equal(M.indexAtPos(null, 0, 0), 0)
  assert.equal(M.indexAtPos([undefined], 0, 5), 5)
  assert.equal(M.indexAtPos([NaN], 0, 5), 5)
  assert.equal(M.indexAtPos(["3"], 0, 5), 5)
  assert.equal(M.indexAtPos([4, 7], undefined, 5), 5)
})

// ---------------------------------------------------------------- windows
const range = n => Array.from({ length: n }, (_, i) => i)

test("carousel window: radius around the selection, clipped at the ends", () => {
  const indices = range(100).map(i => i + 1000)
  const mid = M.carouselWindow(indices, 50, 7)
  assert.equal(mid.length, 15)
  assert.deepEqual(mid[0], { key: 1043, itemIndex: 1043, pos: 43, rel: -7 })
  assert.deepEqual(mid[7], { key: 1050, itemIndex: 1050, pos: 50, rel: 0 })
  assert.deepEqual(mid[14], { key: 1057, itemIndex: 1057, pos: 57, rel: 7 })
  assert.deepEqual(M.carouselWindow(indices, 0, 7).map(e => e.rel), range(8))
  assert.deepEqual(M.carouselWindow(indices, 99, 7).map(e => e.rel), range(8).map(i => i - 7))
  assert.deepEqual(M.carouselWindow(indices, 500, 2).map(e => e.pos), [97, 98, 99])
  assert.deepEqual(M.carouselWindow([], 0, 7), [])
  assert.deepEqual(M.carouselWindow([4], 0, 7), [{ key: 4, itemIndex: 4, pos: 0, rel: 0 }])
})

test("carousel window: never more than 2 * radius + 1 delegates", () => {
  const indices = range(5000)
  for (const pos of [0, 1, 7, 2500, 4998, 4999]) assert.ok(M.carouselWindow(indices, pos, 7).length <= 15)
})

test("grid window: rows in view plus the buffer, as [first, last)", () => {
  const layout = M.gridLayout(1920, 1080)
  assert.deepEqual(M.gridWindow(100, 5, layout.rowPitch, 0, layout.viewportH, 1), { first: 0, last: 25 })
  assert.deepEqual(M.gridWindow(100, 5, layout.rowPitch, 0, layout.viewportH, 0), { first: 0, last: 20 })
  assert.deepEqual(M.gridWindow(100, 5, layout.rowPitch, layout.rowPitch * 3, layout.viewportH, 1), { first: 10, last: 40 })
  assert.deepEqual(M.gridWindow(7, 5, layout.rowPitch, 0, layout.viewportH, 1), { first: 0, last: 7 })
  assert.deepEqual(M.gridWindow(0, 5, layout.rowPitch, 0, layout.viewportH, 1), { first: 0, last: 0 })
  assert.deepEqual(M.gridWindow(100, 5, layout.rowPitch, 1e9, layout.viewportH, 1), { first: 90, last: 100 })
  assert.deepEqual(M.gridWindow(100, 5, layout.rowPitch, -500, layout.viewportH, 0).first, 0)
})

test("grid window: a long list still makes only a screenful of delegates", () => {
  const layout = M.gridLayout(1920, 1080)
  for (const scrollY of [0, 1234, 50000, 123456]) {
    const w = M.gridWindow(5000, layout.cols, layout.rowPitch, scrollY, layout.viewportH, 1)
    assert.ok(w.last - w.first <= layout.cols * (Math.ceil(layout.viewportH / layout.rowPitch) + 3))
    assert.ok(w.last > w.first)
  }
})

test("union window: carousel and grid together, each item once, in order", () => {
  const indices = range(200)
  const union = M.unionWindow(indices, 100, 7, { first: 0, last: 25 })
  assert.deepEqual(union.map(e => e.pos), [...range(25), ...range(15).map(i => i + 93)])
  assert.equal(new Set(union.map(e => e.key)).size, union.length)
  assert.equal(union.find(e => e.pos === 100).rel, 0)
  assert.equal(union[0].rel, -100)
  const overlap = M.unionWindow(indices, 10, 7, { first: 0, last: 25 })
  assert.deepEqual(overlap.map(e => e.pos), range(25))
})

test("union window: either side alone equals its own window", () => {
  const indices = range(60).map(i => i * 2)
  assert.deepEqual(M.unionWindow(indices, 30, 7, null), M.carouselWindow(indices, 30, 7))
  const grid = M.unionWindow(indices, 30, -1, { first: 10, last: 20 })
  assert.deepEqual(grid.map(e => e.pos), range(10).map(i => i + 10))
  assert.deepEqual(grid.map(e => e.itemIndex), range(10).map(i => (i + 10) * 2))
  assert.deepEqual(M.unionWindow([], 0, 7, { first: 0, last: 10 }), [])
  assert.deepEqual(M.unionWindow(indices, 0, -1, null), [])
  assert.deepEqual(M.unionWindow(indices, 0, -1, { first: 50, last: 500 }).length, 10)
})

test("sync: moving the selection one step makes one delegate and drops one", () => {
  const model = new FakeListModel()
  const indices = range(100)
  M.syncWindowModel(model, M.carouselWindow(indices, 50, 7))
  assert.deepEqual(model.keys(), range(15).map(i => i + 43))
  model.resetOps()
  const kept = model.rows.slice(1)
  const stats = M.syncWindowModel(model, M.carouselWindow(indices, 51, 7))
  assert.deepEqual(model.keys(), range(15).map(i => i + 44))
  assert.deepEqual([stats.inserted, stats.removed, stats.moved], [1, 1, 0])
  assert.deepEqual([model.ops.insert, model.ops.remove, model.ops.move], [1, 1, 0])
  // The 14 that stay are the very same rows: no delegate was made again.
  kept.forEach((rowObject, i) => assert.equal(model.rows[i], rowObject))
  assert.deepEqual(model.rows.map(r => r.rel), range(15).map(i => i - 7))
})

test("sync: scrolling the grid a row recreates only that row", () => {
  const model = new FakeListModel()
  const indices = range(500)
  const layout = M.gridLayout(1920, 1080)
  const at = y => M.unionWindow(indices, 0, -1, M.gridWindow(500, layout.cols, layout.rowPitch, y, layout.viewportH, 1))
  M.syncWindowModel(model, at(layout.rowPitch * 10))
  const before = new Map(model.rows.map(r => [r.key, r]))
  model.resetOps()
  const stats = M.syncWindowModel(model, at(layout.rowPitch * 11))
  assert.deepEqual([stats.inserted, stats.removed, stats.moved], [layout.cols, layout.cols, 0])
  let survivors = 0
  for (const r of model.rows) if (before.get(r.key) === r) survivors++
  assert.equal(survivors, model.count - layout.cols)
  // Nothing about a surviving tile changed, so nothing was written to it.
  assert.equal(model.ops.set, 0)
})

test("sync: a morph adds the other view's cards and keeps every existing one", () => {
  const model = new FakeListModel()
  const indices = range(300)
  const layout = M.gridLayout(1920, 1080)
  const carousel = M.carouselWindow(indices, 150, 7)
  M.syncWindowModel(model, carousel)
  const carouselRows = model.rows.slice()
  model.resetOps()

  // To tiles: the grid is scrolled to the selection's row, the union is shown.
  const scrollY = M.clampScrollY(M.scrollYForRow(0, Math.floor(150 / layout.cols), layout), M.rowsFor(300, layout.cols), layout)
  const grid = M.gridWindow(300, layout.cols, layout.rowPitch, scrollY, layout.viewportH, 1)
  const union = M.unionWindow(indices, 150, 7, grid)
  let stats = M.syncWindowModel(model, union)
  assert.equal(stats.removed, 0)
  assert.equal(model.ops.remove, 0)
  carouselRows.forEach(r => assert.ok(model.rows.includes(r)))
  assert.deepEqual(model.keys(), union.map(e => e.key))

  // Morph done: only the grid stays, and its cards are the union's.
  const unionRows = new Map(model.rows.map(r => [r.key, r]))
  model.resetOps()
  stats = M.syncWindowModel(model, M.unionWindow(indices, 150, -1, grid))
  assert.equal(stats.inserted, 0)
  assert.equal(model.ops.insert, 0)
  model.rows.forEach(r => assert.equal(unionRows.get(r.key), r))

  // And back: the carousel's cards return without touching the grid's.
  const gridRows = model.rows.slice()
  model.resetOps()
  stats = M.syncWindowModel(model, union)
  assert.equal(stats.removed, 0)
  gridRows.forEach(r => assert.ok(model.rows.includes(r)))
  assert.deepEqual(model.keys(), union.map(e => e.key))
})

test("sync: syncing the same window twice does nothing at all", () => {
  const model = new FakeListModel()
  const entries = M.carouselWindow(range(40), 20, 7)
  M.syncWindowModel(model, entries)
  model.resetOps()
  assert.deepEqual(M.syncWindowModel(model, entries), { inserted: 0, removed: 0, moved: 0, updated: 0 })
  assert.deepEqual(model.ops, { insert: 0, remove: 0, move: 0, set: 0 })
})

test("sync: a filter that reorders and drops items ends in the wanted order", () => {
  const model = new FakeListModel()
  M.syncWindowModel(model, M.carouselWindow([1, 2, 3, 4, 5, 6], 2, 7))
  const three = model.rows.find(r => r.key === 3)
  M.syncWindowModel(model, M.carouselWindow([6, 3, 9], 1, 7))
  assert.deepEqual(model.keys(), [6, 3, 9])
  assert.equal(model.rows[1], three)
  assert.deepEqual(model.rows.map(r => [r.pos, r.rel]), [[0, -1], [1, 0], [2, 1]])
  M.syncWindowModel(model, [])
  assert.equal(model.count, 0)
})

test("sync: rows carry exactly the four roles the delegates require", () => {
  const model = new FakeListModel()
  M.syncWindowModel(model, M.carouselWindow([7, 8], 0, 3))
  assert.deepEqual(Object.keys(model.rows[0]).sort(), ["itemIndex", "key", "pos", "rel"])
})

// --------------------------------------------------------------- geometry
test("grid layout: 5 columns of hero-shaped tiles on 1080p", () => {
  const l = M.gridLayout(1920, 1080)
  assert.equal(l.cols, 5)
  assert.equal(l.tileW, 332)
  assert.equal(l.tileH, Math.round(332 * 475 / 768))
  assert.equal(l.rowPitch, l.tileH + l.labelH + l.gap)
  // Centered: the same margin on both sides, to a pixel.
  const used = l.cols * l.tileW + (l.cols - 1) * l.gap
  assert.ok(Math.abs(l.gridLeft * 2 + used - 1920) <= 1)
  assert.equal(l.viewportTop + l.viewportH, 1080 - 96)
})

test("grid layout: 6 columns on 1440p, 3 on small screens, never outside 3..6", () => {
  assert.equal(M.gridLayout(2560, 1440).cols, 6)
  assert.equal(M.gridLayout(3840, 2160).cols, 6)
  assert.equal(M.gridLayout(1366, 768).cols, 3)
  assert.equal(M.gridLayout(1280, 720).cols, 3)
  assert.equal(M.gridLayout(1600, 900).cols, 4)
  for (let w = 320; w <= 7680; w += 80) {
    const l = M.gridLayout(w, Math.round(w * 9 / 16))
    assert.ok(l.cols >= 3 && l.cols <= 6, "cols at " + w)
    assert.ok(l.tileW >= 1 && l.tileH >= 1)
    assert.ok(Math.abs(l.tileW / l.tileH - 768 / 475) < 0.05 || l.tileW < 60, "aspect at " + w)
    assert.ok(l.gridLeft >= 0, "left at " + w)
    assert.ok(l.gridLeft + l.cols * l.tileW + (l.cols - 1) * l.gap <= w, "fits at " + w)
  }
})

test("grid layout: 1440p tiles and options", () => {
  const l = M.gridLayout(2560, 1440)
  assert.equal(l.gap, 20)
  assert.equal(l.tileW, 367)
  assert.equal(l.tileH, 227)
  const custom = M.gridLayout(1920, 1080, { top: 92, bottom: 96, labelH: 30 })
  assert.equal(custom.viewportTop, 92)
  assert.equal(custom.viewportH, 1080 - 92 - 96)
  assert.equal(custom.rowPitch, custom.tileH + 30 + custom.gap)
  assert.doesNotThrow(() => M.gridLayout(0, 0))
})

test("grid rect: rows and columns, a tile and a gap apart", () => {
  const l = M.gridLayout(1920, 1080)
  assert.deepEqual(M.gridRect(0, l), { x: l.gridLeft, y: 0, width: l.tileW, height: l.tileH, row: 0, col: 0 })
  const last = M.gridRect(4, l)
  assert.equal(last.x, l.gridLeft + 4 * (l.tileW + l.gap))
  assert.equal(last.x + last.width, 1920 - l.gridLeft)
  const wrapped = M.gridRect(5, l)
  assert.deepEqual([wrapped.row, wrapped.col, wrapped.x, wrapped.y], [1, 0, l.gridLeft, l.rowPitch])
  assert.equal(M.gridRect(13, l).y, 2 * l.rowPitch)
  assert.equal(M.rowsFor(0, 5), 0)
  assert.equal(M.rowsFor(5, 5), 1)
  assert.equal(M.rowsFor(6, 5), 2)
})

test("carousel rect: the hero in the middle, slices overlapping to both sides", () => {
  const g = { width: 1920, heroW: 768, heroH: 475, sliceW: 108, sliceH: 432, spacing: -30 }
  assert.deepEqual(M.carouselRect(0, g), { x: 576, y: 0, width: 768, height: 475 })
  assert.deepEqual(M.carouselRect(1, g), { x: 576 + 768 - 30, y: 21.5, width: 108, height: 432 })
  assert.equal(M.carouselRect(2, g).x, 576 + 768 - 30 + 78)
  assert.equal(M.carouselRect(-1, g).x, 576 - 78)
  assert.equal(M.carouselRect(-3, g).x, 576 - 3 * 78)
  // Halfway through a move a slice is halfway between its two places.
  const half = M.carouselRectAt(0.5, g)
  assert.equal(half.width, (768 + 108) / 2)
  assert.equal(half.x, (576 + 576 + 768 - 30) / 2)
  assert.deepEqual(M.carouselRectAt(-2, g), M.carouselRect(-2, g))
  assert.deepEqual(M.lerpRect({ x: 0, y: 0, width: 10, height: 10 }, { x: 10, y: 20, width: 30, height: 40 }, 0.5),
    { x: 5, y: 10, width: 20, height: 25 })
})

// ----------------------------------------------------------------- scroll
test("scroll: clamped between the top and the last row's bottom", () => {
  const l = M.gridLayout(1920, 1080)
  const rows = 20
  const max = rows * l.rowPitch - l.gap - l.viewportH
  assert.equal(M.maxScrollY(rows, l), max)
  assert.equal(M.clampScrollY(-50, rows, l), 0)
  assert.equal(M.clampScrollY(100, rows, l), 100)
  assert.equal(M.clampScrollY(1e9, rows, l), max)
  assert.equal(M.clampScrollY(NaN, rows, l), 0)
  assert.equal(M.clampScrollY(undefined, rows, l), 0)
  // Everything fits: there is nowhere to scroll.
  assert.equal(M.clampScrollY(500, 2, l), 0)
  assert.equal(M.clampScrollY(500, 0, l), 0)
})

test("scroll: a row out of view is brought in by the shortest way", () => {
  const l = M.gridLayout(1920, 1080)
  assert.equal(M.scrollYForRow(0, 0, l), 0)
  assert.equal(M.scrollYForRow(0, 2, l), 0)
  // Below the viewport: its bottom meets the viewport's bottom.
  const down = M.scrollYForRow(0, 6, l)
  assert.equal(down, 7 * l.rowPitch - l.gap - l.viewportH)
  assert.ok(6 * l.rowPitch >= down && 7 * l.rowPitch - l.gap <= down + l.viewportH)
  // Above it: its top meets the viewport's top.
  assert.equal(M.scrollYForRow(5 * l.rowPitch, 2, l), 2 * l.rowPitch)
  // Already whole: untouched.
  assert.equal(M.scrollYForRow(down, 6, l), down)
  assert.equal(M.scrollYForRow(down, 5, l), down)
})

test("scroll: every row can be reached and shown whole", () => {
  for (const [w, h] of [[1920, 1080], [2560, 1440], [1366, 768]]) {
    const l = M.gridLayout(w, h)
    const rows = 37
    let y = 0
    for (const r of [...range(rows), ...range(rows).reverse()]) {
      y = M.clampScrollY(M.scrollYForRow(y, r, l), rows, l)
      assert.ok(r * l.rowPitch >= y - 1e-9, "top of row " + r)
      assert.ok(r * l.rowPitch + l.tileH + l.labelH <= y + l.viewportH + 1e-9, "bottom of row " + r)
    }
  }
})

test("scroll: the indicator spans the track and hides when all fits", () => {
  const l = M.gridLayout(1920, 1080)
  assert.deepEqual(M.scrollIndicator(0, 2, l, l.viewportH), { visible: false, y: 0, height: 0 })
  const top = M.scrollIndicator(0, 20, l, l.viewportH)
  assert.equal(top.visible, true)
  assert.equal(top.y, 0)
  assert.ok(top.height >= 24 && top.height < l.viewportH)
  const bottom = M.scrollIndicator(M.maxScrollY(20, l), 20, l, l.viewportH)
  assert.equal(bottom.y + bottom.height, l.viewportH)
  const mid = M.scrollIndicator(M.maxScrollY(20, l) / 2, 20, l, l.viewportH)
  assert.ok(mid.y > top.y && mid.y < bottom.y)
  assert.ok(M.scrollIndicator(0, 5000, l, l.viewportH).height >= 24)
})

test("grid keys: arrows walk the grid and stop at its edges", () => {
  assert.equal(M.gridMove(0, 12, 5, 1, 0), 1)
  assert.equal(M.gridMove(4, 12, 5, 1, 0), 5)
  assert.equal(M.gridMove(0, 12, 5, -1, 0), 0)
  assert.equal(M.gridMove(11, 12, 5, 1, 0), 11)
  assert.equal(M.gridMove(2, 12, 5, 0, 1), 7)
  assert.equal(M.gridMove(7, 12, 5, 0, -1), 2)
  assert.equal(M.gridMove(2, 12, 5, 0, -1), 2)
  // Down from above a short last row lands on its last tile.
  assert.equal(M.gridMove(8, 12, 5, 0, 1), 11)
  assert.equal(M.gridMove(11, 12, 5, 0, 1), 11)
  assert.equal(M.gridMove(0, 0, 5, 1, 0), 0)
  assert.equal(M.gridMove(99, 12, 5, 0, 0), 11)
})

// ------------------------------------------------------------------ scrub
test("scrub: the anchor spreads the items between the pointer and the margins", () => {
  const anchor = M.createScrubAnchor(21, 10, 960, 1920)
  assert.deepEqual(anchor, { anchorX: 960, anchorPos: 10, leftPitch: 92, rightPitch: 92 })
  // Few items: the pitch stops at its maximum.
  assert.equal(M.createScrubAnchor(3, 1, 960, 1920).leftPitch, 96)
  // Many items: it stops at its minimum.
  assert.equal(M.createScrubAnchor(500, 250, 960, 1920).rightPitch, 32)
  // Nothing to one side: the default pitch.
  const first = M.createScrubAnchor(10, 0, 100, 1920)
  assert.equal(first.leftPitch, 96)
  assert.equal(first.rightPitch, 96)
  // A selection past the list is brought back into it.
  assert.equal(M.createScrubAnchor(5, 99, 100, 1920).anchorPos, 4)
  assert.equal(M.createScrubAnchor(0, 0, 100, 1920).anchorPos, 0)
})

test("scrub: the pointer walks the list one pitch at a time, both ways", () => {
  const anchor = M.createScrubAnchor(21, 10, 960, 1920)
  assert.equal(M.scrubPosition(21, 10, anchor, 960), 10)
  assert.equal(M.scrubPosition(21, 10, anchor, 960 + 92), 11)
  assert.equal(M.scrubPosition(21, 10, anchor, 960 + 92 * 3), 13)
  assert.equal(M.scrubPosition(21, 10, anchor, 960 - 92 * 4), 6)
  assert.equal(M.scrubPosition(21, 10, anchor, 99999), 20)
  assert.equal(M.scrubPosition(21, 10, anchor, -99999), 0)
})

test("scrub: jitter at a boundary does not flap between neighbors", () => {
  const anchor = M.createScrubAnchor(21, 10, 960, 1920)
  const boundary = 960 + 46
  // From 10, just past the boundary stays on 10 until the hysteresis is passed.
  assert.equal(M.scrubPosition(21, 10, anchor, boundary + 5), 10)
  assert.equal(M.scrubPosition(21, 10, anchor, boundary + 7), 11)
  // From 11, coming back just short of it stays on 11.
  assert.equal(M.scrubPosition(21, 11, anchor, boundary - 5), 11)
  assert.equal(M.scrubPosition(21, 11, anchor, boundary - 7), 10)
  let pos = 10, flips = 0
  for (const dx of [3, -3, 5, -5, 4, -4, 5, -2]) {
    const next = M.scrubPosition(21, pos, anchor, boundary + dx)
    if (next !== pos) flips++
    pos = next
  }
  assert.equal(flips, 0)
})

test("scrub: bad input returns the selection unchanged", () => {
  const anchor = M.createScrubAnchor(5, 2, 300, 800)
  assert.equal(M.scrubPosition(0, 0, anchor, 100), 0)
  assert.equal(M.scrubPosition(5, -1, anchor, 100), -1)
  assert.equal(M.scrubPosition(5, 9, anchor, 100), 9)
  assert.equal(M.scrubPosition(5, 2, null, 100), 2)
})

// --------------------------------------------------------- theme deletion
test("delete: the next theme takes the deleted one's place, else the previous", () => {
  const themes = M.parseThemeRows(THEMES)
  assert.deepEqual(M.replacementSelection(themes, 0), { id: "catppuccin-latte", index: 0 })
  assert.deepEqual(M.replacementSelection(themes, 1), { id: "my-custom", index: 1 })
  assert.deepEqual(M.replacementSelection(themes, 2), { id: "catppuccin-latte", index: 1 })
})

test("delete: the index is right in the list once the theme is gone", () => {
  const themes = M.parseThemeRows(THEMES)
  for (let deleted = 0; deleted < themes.length; deleted++) {
    const pick = M.replacementSelection(themes, deleted)
    const after = themes.filter((_, i) => i !== deleted)
    assert.equal(after[pick.index].id, pick.id)
  }
})

test("delete: under a filter the replacement is one the filter shows", () => {
  const themes = M.parseThemeRows(THEMES)
  const shown = M.filterItems(themes, "t").indices
  assert.deepEqual(shown, [0, 1, 2])
  assert.deepEqual(M.replacementSelection(themes, 2, [0, 2]), { id: "tokyo-night", index: 0 })
  assert.deepEqual(M.replacementSelection(themes, 0, [0, 2]), { id: "my-custom", index: 1 })
})

test("delete: the last theme, or one not shown, leaves nothing to select", () => {
  const themes = M.parseThemeRows(THEMES)
  assert.deepEqual(M.replacementSelection(themes.slice(0, 1), 0), { id: "", index: -1 })
  assert.deepEqual(M.replacementSelection(themes, 7), { id: "", index: -1 })
  assert.deepEqual(M.replacementSelection(themes, 1, [0, 2]), { id: "", index: -1 })
  assert.deepEqual(M.replacementSelection([], 0), { id: "", index: -1 })
  assert.deepEqual(M.replacementSelection(null, 0), { id: "", index: -1 })
})

// ------------------------------------------------------ view and previews
test("view mode: only the two views are accepted from the state file", () => {
  assert.equal(M.normalizeViewMode("tiles\n"), "tiles")
  assert.equal(M.normalizeViewMode(" carousel "), "carousel")
  assert.equal(M.normalizeViewMode(""), "carousel")
  assert.equal(M.normalizeViewMode("grid"), "carousel")
  assert.equal(M.normalizeViewMode(undefined, "tiles"), "tiles")
  assert.equal(M.normalizeViewMode("../../etc", "nonsense"), "carousel")
})

const rest = { opened: true, viewMode: "carousel", morphing: false, catSwapping: false, filterFocused: false, memTotalKb: 16000000 }
const item = id => M.parseBackgroundRows(BACKGROUNDS).items.find(i => i.id === id)

test("preview plan: each kind gets its previewer and settle time", () => {
  assert.deepEqual(M.previewPlan(item("crystal-drift"), rest), { mode: "web", settleMs: 180 })
  assert.deepEqual(M.previewPlan(item("aurora-drift"), rest), { mode: "web", settleMs: 180 })
  assert.deepEqual(M.previewPlan(item("ocean"), rest), { mode: "web", settleMs: 400 })
  assert.deepEqual(M.previewPlan(item("/v/city.mp4"), rest), { mode: "video", settleMs: 400 })
  assert.deepEqual(M.previewPlan(item("neon-city"), rest), { mode: "cells", settleMs: 0 })
  assert.equal(M.previewPlan(item("/w/forest.jpg"), rest).mode, "none")
  assert.equal(M.previewPlan(item("amiga"), rest).mode, "none")
  assert.equal(M.previewPlan(M.parseThemeRows(THEMES)[0], rest).mode, "none")
})

test("preview plan: tiles matches carousel at rest, pauses while scrolling or off-screen", () => {
  const tilesRest = { ...rest, viewMode: "tiles", scrolling: false, selectedInView: true }
  assert.deepEqual(M.previewPlan(item("crystal-drift"), tilesRest), { mode: "web", settleMs: 180 })
  assert.deepEqual(M.previewPlan(item("aurora-drift"), tilesRest), { mode: "web", settleMs: 180 })
  assert.deepEqual(M.previewPlan(item("ocean"), tilesRest), { mode: "web", settleMs: 400 })
  assert.deepEqual(M.previewPlan(item("/v/city.mp4"), tilesRest), { mode: "video", settleMs: 400 })
  assert.deepEqual(M.previewPlan(item("neon-city"), tilesRest), { mode: "cells", settleMs: 0 })
  assert.equal(M.previewPlan(item("/w/forest.jpg"), tilesRest).mode, "none")
  assert.equal(M.previewPlan(item("amiga"), tilesRest).mode, "none")
  for (const id of ["crystal-drift", "ocean", "/v/city.mp4", "neon-city"]) {
    assert.equal(M.previewPlan(item(id), { ...tilesRest, scrolling: true }).mode, "none")
    assert.equal(M.previewPlan(item(id), { ...tilesRest, selectedInView: false }).mode, "none")
    assert.equal(M.previewPlan(item(id), { ...tilesRest, morphing: true }).mode, "none")
    assert.equal(M.previewPlan(item(id), { ...tilesRest, catSwapping: true }).mode, "none")
    assert.equal(M.previewPlan(item(id), { ...tilesRest, filterFocused: true }).mode, "none")
    assert.equal(M.previewPlan(item(id), { ...tilesRest, opened: false }).mode, "none")
  }
})

test("preview plan: nothing previews mid-morph, mid-swap, while filtering or unknown view", () => {
  for (const id of ["crystal-drift", "ocean", "/v/city.mp4", "neon-city"]) {
    assert.equal(M.previewPlan(item(id), { ...rest, viewMode: "unknown" }).mode, "none")
    assert.equal(M.previewPlan(item(id), { ...rest, morphing: true }).mode, "none")
    assert.equal(M.previewPlan(item(id), { ...rest, catSwapping: true }).mode, "none")
    assert.equal(M.previewPlan(item(id), { ...rest, filterFocused: true }).mode, "none")
    assert.equal(M.previewPlan(item(id), { ...rest, opened: false }).mode, "none")
  }
  assert.equal(M.previewPlan(null, rest).mode, "none")
  assert.equal(M.previewPlan(item("ocean"), undefined).mode, "none")
})

test("preview plan: no video preview at 2.5 GiB of memory or less", () => {
  const video = item("/v/city.mp4")
  assert.equal(M.LOW_MEMORY_KB, 2621440)
  assert.equal(M.previewPlan(video, { ...rest, memTotalKb: 2621440 }).mode, "none")
  assert.equal(M.previewPlan(video, { ...rest, memTotalKb: 2621441 }).mode, "video")
  assert.equal(M.previewPlan(video, { ...rest, viewMode: "tiles", memTotalKb: 2621440 }).mode, "none")
  assert.equal(M.previewPlan(video, { ...rest, viewMode: "tiles", memTotalKb: 2621441 }).mode, "video")
  assert.equal(M.previewPlan(video, { ...rest, memTotalKb: 0 }).mode, "none")
  assert.equal(M.previewPlan(video, { ...rest, memTotalKb: undefined }).mode, "none")
  // Other previews do not depend on it.
  assert.equal(M.previewPlan(item("ocean"), { ...rest, memTotalKb: 1000000 }).mode, "web")
  // A video with nothing to play has nothing to preview.
  assert.equal(M.previewPlan({ kind: "video", media: "" }, rest).mode, "none")
})

test("cells daemon: alive on a selected ASCII scene in carousel or tiles", () => {
  const state = { opened: true, viewMode: "carousel", previewBusy: false }
  assert.equal(M.cellsDaemonWanted(item("neon-city"), state), true)
  assert.equal(M.cellsDaemonWanted(item("neon-city"), { ...state, viewMode: "tiles" }), true)
  // A GL scene in the same category has its own previewer: no daemon beside it.
  assert.equal(item("crystal-drift").category, item("neon-city").category)
  for (const id of ["crystal-drift", "aurora-drift", "ocean", "/v/city.mp4", "/w/forest.jpg", "amiga"])
    assert.equal(M.cellsDaemonWanted(item(id), state), false, id)
  assert.equal(M.cellsDaemonWanted(item("neon-city"), { ...state, viewMode: "unknown" }), false)
  assert.equal(M.cellsDaemonWanted(item("neon-city"), { ...state, opened: false }), false)
  // It waits for a previewer that has not ended yet.
  assert.equal(M.cellsDaemonWanted(item("neon-city"), { ...state, previewBusy: true }), false)
  assert.equal(M.cellsDaemonWanted(null, state), false)
  assert.equal(M.cellsDaemonWanted(item("neon-city"), undefined), false)
  assert.equal(M.cellsDaemonWanted(M.parseThemeRows(THEMES)[0], state), false)
})

test("cells daemon: never wanted together with an external previewer", () => {
  for (const it of M.parseBackgroundRows(BACKGROUNDS).items) {
    const plan = M.previewPlan(it, rest)
    const external = plan.mode === "web" || plan.mode === "video"
    assert.equal(external && M.cellsDaemonWanted(it, { opened: true, viewMode: "carousel" }), false, it.id)
    // Whatever the plan pauses for, a cells preview has its daemon.
    if (plan.mode === "cells") assert.equal(M.cellsDaemonWanted(it, { opened: true, viewMode: "carousel" }), true)
  }
})

test("grid: the selector's bar clears the desktop's and no tile reaches it", () => {
  // BackgroundSwitcher.qml: barY 48, barH 40, the grid 18 under the bar.
  const barY = 48, barH = 40
  const l = M.gridLayout(1920, 1080, { top: barY + barH + 18, bottom: 96 })
  assert.equal(l.viewportTop, 106)
  assert.equal(l.viewportH, 1080 - 106 - 96)
  assert.ok(l.viewportTop - (barY + barH) >= 16)
  // Inside the viewport a tile is whole.
  assert.equal(M.gridShown(l.viewportTop, l.tileH, l), 1)
  assert.equal(M.gridShown(l.viewportTop + l.viewportH - l.tileH, l.tileH, l), 1)
  // Leaving by the top it fades, and is gone once wholly above.
  const half = M.gridShown(l.viewportTop - l.tileH * 0.75, l.tileH, l)
  assert.ok(half > 0 && half < 1)
  assert.equal(M.gridShown(l.viewportTop - l.tileH, l.tileH, l), 0)
  assert.equal(M.gridShown(l.viewportTop - l.rowPitch, l.tileH, l), 0)
  // And the same by the bottom.
  assert.equal(M.gridShown(l.viewportTop + l.viewportH, l.tileH, l), 0)
  assert.ok(M.gridShown(l.viewportTop + l.viewportH - 10, l.tileH, l) < 1)
  assert.doesNotThrow(() => M.gridShown(0, 0, l))
})

test("lookup: indexOfApplied matches copied theme image/video paths by basename and ignores none/text", () => {
  const { items } = M.parseBackgroundRows(BACKGROUNDS)
  assert.equal(M.indexOfApplied(items, "/usr/share/omarchy/themes/tokyo-night/backgrounds/dunes.png"), 1)
  assert.equal(M.indexOfApplied(items, "/home/u/.config/omarchy/themes/tokyo-night/backgrounds/loops/city.mp4"), 4)
  assert.equal(M.indexOfApplied(items, "none"), -1)
  assert.equal(M.indexOfApplied(items, "text"), -1)
})

test("custom run and qml kinds: land in their own tabs, non-tunable, screensaver-eligible, clean preview plan", () => {
  const tsv = [
    row("custom", "my-cube", "My 3D Cube", "/p/cube.png", "", "my-cube", "0", "0", "0", "0", "animated"),
    row("custom", "my-preview-cube", "Preview Cube", "/p/cube.png", "/s/cube/preview.webm", "my-preview-cube", "0", "0", "0", "0", "animated"),
    row("qml", "orbit-qml", "Orbit QML", "/p/orbit.png", "", "orbit-qml", "0", "0", "0", "0", "native")
  ].join("\n")
  const { items, categories } = M.parseBackgroundRows(tsv)
  assert.deepEqual(categories.map(c => c.id), ["native", "animated"])
  assert.equal(M.parseBackgroundRows(row("qml", "q", "Q", "p")).items[0].category, "native")
  assert.equal(items.length, 3)
  assert.equal(M.tunable(items[0]), false)
  assert.equal(M.tunable(items[2]), false)
  assert.equal(M.canBeScreensaver(items[0]), true)
  assert.equal(M.canBeScreensaver(items[2]), true)
  assert.equal(M.previewPlan(items[0], rest).mode, "none")
  assert.deepEqual(M.previewPlan(items[1], rest), { mode: "video", settleMs: 400 })
  assert.deepEqual(M.previewPlan(items[2], rest), { mode: "web", settleMs: 250 })
  assert.equal(M.cellsDaemonWanted(items[0], { opened: true, viewMode: "carousel" }), false)
  assert.equal(M.cellsDaemonWanted(items[2], { opened: true, viewMode: "carousel" }), false)
})

console.log("\n" + passed + " passed, " + failures.length + " failed")
if (failures.length) {
  console.log("failed: " + failures.join("; "))
  process.exit(1)
}
