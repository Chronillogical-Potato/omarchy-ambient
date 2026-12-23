// Pure model for the unified theme and background selector: TSV parsing,
// filtering, windowing, grid geometry, scrolling and pointer scrubbing.
// Nothing here touches QML, so tests/selector-model-test.mjs runs it in node.

var CATEGORY_ORDER = ["images", "native", "parallax", "videos", "animated", "web", "amiga", "vibes"]
var SCREENSAVER_CATEGORIES = ["native", "parallax", "videos", "animated", "web", "amiga", "vibes"]
var CATEGORY_META = {
  images: { label: "Images", icon: "\u{F0E09}" },
  native: { label: "Native", icon: "\u{F01A7}" },
  parallax: { label: "Parallax", icon: "\u{F0563}" },
  videos: { label: "Videos", icon: "\u{F0567}" },
  animated: { label: "Animated", icon: "\u{F040C}" },
  web: { label: "Web", icon: "\u{F059F}" },
  amiga: { label: "Amiga", icon: "\u{F0297}" },
  vibes: { label: "Game Vibes", icon: "\u{F0B82}" }
}
// A row without a category column (older selectors) is filed by its kind.
var KIND_CATEGORY = {
  image: "images", parallax: "parallax", video: "videos", gl: "animated",
  audio: "animated", custom: "animated", native: "native", qml: "native",
  amiga: "amiga", vibes: "vibes", retro: "animated", web: "web"
}

function canBeScreensaver(item) {
  return !!item && item.kind !== "theme" && item.kind !== "image" && item.category !== "images"
}

function matchesChoice(item, choice) {
  if (!item || !choice || choice === "none" || choice === "text") return false
  return item.applied === choice || item.id === choice
}

var HERO_WIDTH = 768
var HERO_HEIGHT = 475
var AUTO_FPS = 0
// At or under this much memory no video preview runs (2.5 GiB, in kB).
var LOW_MEMORY_KB = 2621440

function splitRows(tsv) {
  var rows = String(tsv || "").split("\n")
  var out = []
  for (var i = 0; i < rows.length; i++) {
    var row = rows[i].replace(/\r$/, "")
    if (row.replace(/\s/g, "") !== "") out.push(row.split("\t"))
  }
  return out
}

function toInt(text, fallback) {
  var value = parseInt(text, 10)
  return isNaN(value) ? fallback : value
}

function truthy(text) {
  var value = String(text || "").trim().toLowerCase()
  return value === "1" || value === "true" || value === "yes" || value === "on"
}

function hexColor(text) {
  var value = String(text || "").trim()
  if (/^[0-9a-fA-F]{6}([0-9a-fA-F]{2})?$/.test(value)) value = "#" + value
  return /^#([0-9a-fA-F]{3}|[0-9a-fA-F]{6}|[0-9a-fA-F]{8})$/.test(value) ? value.toLowerCase() : ""
}

function categoryForRow(kind, category) {
  if (CATEGORY_META[category]) return category
  return KIND_CATEGORY[kind] || "animated"
}

// kind id label poster media applied res_steps fps_limit learned_fps learned_dens category
// Rows of 6 columns (no tuning) and 10 columns (no category) are accepted too.
// options.only limits the categories; options.keepEmpty lists the empty ones.
function parseBackgroundRows(tsv, options) {
  options = options || {}
  var order = options.only || CATEGORY_ORDER
  var allowed = {}
  for (var o = 0; o < order.length; o++) allowed[order[o]] = true

  var rows = splitRows(tsv)
  var items = []
  var byCategory = {}
  for (var c = 0; c < order.length; c++) byCategory[order[c]] = []

  for (var i = 0; i < rows.length; i++) {
    var cols = rows[i]
    if (cols.length < 4 || !cols[0] || !cols[1]) continue
    var kind = cols[0].trim()
    var category = categoryForRow(kind, String(cols[10] || "").trim())
    if (!allowed[category]) continue
    var hasTuning = cols.length >= 10
    var item = {
      index: items.length,
      kind: kind,
      type: kind,
      id: cols[1],
      path: cols[1],
      name: cols[2] || cols[1],
      preview: cols[3] || "",
      media: cols[4] || "",
      applied: cols[5] || "",
      hasTuning: hasTuning,
      resSteps: hasTuning ? toInt(cols[6], 0) : 0,
      fpsLimit: hasTuning ? toInt(cols[7], AUTO_FPS) : AUTO_FPS,
      learnedFps: hasTuning ? toInt(cols[8], 0) : 0,
      learnedDensity: hasTuning ? toInt(cols[9], 0) : 0,
      category: category
    }
    byCategory[category].push(item.index)
    items.push(item)
  }

  var categories = []
  for (var k = 0; k < order.length; k++) {
    var id = order[k]
    if (!CATEGORY_META[id]) continue
    if (byCategory[id].length === 0 && !options.keepEmpty) continue
    categories.push({
      id: id, label: CATEGORY_META[id].label, icon: CATEGORY_META[id].icon,
      count: byCategory[id].length, indices: byCategory[id]
    })
  }
  return { items: items, categories: categories, byCategory: byCategory }
}

// id label preview active deletable mode bg fg accent sw1 sw2 sw3 sw4
function parseThemeRows(tsv) {
  var rows = splitRows(tsv)
  var themes = []
  for (var i = 0; i < rows.length; i++) {
    var cols = rows[i]
    if (!cols[0]) continue
    var swatches = []
    for (var s = 9; s < 13; s++) {
      var swatch = hexColor(cols[s])
      if (swatch) swatches.push(swatch)
    }
    themes.push({
      index: themes.length,
      kind: "theme",
      type: "theme",
      id: cols[0],
      path: cols[0],
      name: cols[1] || cols[0],
      preview: cols[2] || "",
      media: "",
      applied: cols[0],
      active: truthy(cols[3]),
      deletable: truthy(cols[4]),
      mode: String(cols[5] || "").trim().toLowerCase() === "light" ? "light" : "dark",
      bg: hexColor(cols[6]),
      fg: hexColor(cols[7]),
      accent: hexColor(cols[8]),
      swatches: swatches,
      category: "themes"
    })
  }
  return themes
}

// One line of `select --cache-posters` or `select --cache-theme-thumbs`:
// "<id>\t<picture path>", or "theme\t<id>\t<picture path>" where a theme's
// thumbnail comes in the same stream as the video posters.
function parsePosterLine(line) {
  var cols = String(line || "").replace(/\r$/, "").split("\t")
  if (cols.length >= 3 && cols[0] === "theme") {
    if (!cols[1] || !cols[2]) return null
    return { id: cols[1], poster: cols[2], kind: "theme" }
  }
  if (cols.length < 2 || !cols[0] || !cols[1]) return null
  return { id: cols[0], poster: cols[1], kind: "" }
}

// Sets the picture of the item a poster or thumbnail line names, by id or
// path; the index of that item, or -1 when the line names none or changes
// nothing. A "theme" line only ever lands on a theme. The picture a thumbnail
// replaces stays in `full`, for the hero to show at its own size.
function applyPosterLine(items, line) {
  var poster = parsePosterLine(line)
  if (!poster) return -1
  for (var i = 0; i < items.length; i++) {
    var item = items[i]
    if (item.id !== poster.id && item.path !== poster.id) continue
    if (poster.kind && item.kind !== poster.kind) continue
    if (item.preview === poster.poster) return -1
    if (item.kind === "theme" && item.preview && !item.full) item.full = item.preview
    item.preview = poster.poster
    return i
  }
  return -1
}

// A theme whose picture is still its full-size PNG: a thumbnail is worth asking for.
function needsThemeThumb(item) {
  return !!item && item.kind === "theme" && /\.png$/i.test(String(item.preview || ""))
}

// The item at a position of the visible list, as a number an int property
// takes: the fallback where the list is empty, stale or the position is past it.
function indexAtPos(indices, pos, fallback) {
  var value = indices && pos >= 0 && pos < indices.length ? indices[pos] : undefined
  return typeof value === "number" && isFinite(value) ? value : fallback
}

function itemMatches(item, needles) {
  if (!item) return false
  if (needles.length === 0) return true
  var id = String(item.id || "").split("/").pop().toLowerCase()
  var hay = String(item.name || "").toLowerCase() + "\n" + id + "\n" + id.replace(/[-_.]+/g, " ")
    + "\n" + String(item.kind || "").toLowerCase()
  for (var i = 0; i < needles.length; i++) {
    if (hay.indexOf(needles[i]) === -1) return false
  }
  return true
}

// Every item that has each word of the query in its name, id or kind,
// whatever its category, with how many matched in each category.
function filterItems(items, query) {
  var needles = String(query || "").toLowerCase().split(/\s+/).filter(function(word) { return word !== "" })
  var indices = []
  var counts = {}
  var list = Array.isArray(items) ? items : []
  for (var i = 0; i < list.length; i++) {
    if (!itemMatches(list[i], needles)) continue
    indices.push(i)
    var category = list[i].category || ""
    counts[category] = (counts[category] || 0) + 1
  }
  return { indices: indices, counts: counts, total: indices.length }
}

// The matches of one category, in order.
function indicesInCategory(items, indices, category) {
  var out = []
  for (var i = 0; i < indices.length; i++) {
    if (items[indices[i]] && items[indices[i]].category === category) out.push(indices[i])
  }
  return out
}

function indexOfId(items, id) {
  for (var i = 0; i < items.length; i++) {
    if (items[i].id === id) return i
  }
  return -1
}

// The item that is applied right now: the one whose applied value, or id
// where it has none, is what `select --current-choice` printed. When current
// is a file path (e.g. /usr/share/omarchy/themes/.../3-foo.webp) and the theme
// directory holds a copy at ~/.local/state/omarchy/current/theme/backgrounds/,
// fall back to matching by basename inside images/videos.
function indexOfApplied(items, current) {
  if (!current || current === "none" || current === "text") return -1
  for (var i = 0; i < items.length; i++) {
    if ((items[i].applied || items[i].id) === current) return i
  }
  var exact = indexOfId(items, current)
  if (exact !== -1) return exact
  if (String(current).indexOf("/") !== -1) {
    var base = String(current).split("/").pop()
    if (base) {
      for (var j = 0; j < items.length; j++) {
        var cat = items[j].category
        if (cat !== "images" && cat !== "videos") continue
        var cand = String(items[j].applied || items[j].id || "")
        if (cand.indexOf("/") !== -1 && cand.split("/").pop() === base) return j
      }
    }
  }
  return -1
}

function categoryIndexFor(categories, id) {
  for (var i = 0; i < categories.length; i++) {
    if (categories[i].id === id) return i
  }
  return -1
}

function windowEntry(indices, pos, selectedPos) {
  return { key: indices[pos], itemIndex: indices[pos], pos: pos, rel: pos - selectedPos }
}

function clampPos(count, pos) {
  return Math.max(0, Math.min(Math.max(0, count - 1), pos))
}

// The slices around the selected one: the carousel never holds more than
// 2 * radius + 1 delegates, however long the list.
function carouselWindow(indices, selectedPos, radius) {
  var out = []
  if (!indices || indices.length === 0) return out
  var center = clampPos(indices.length, selectedPos)
  for (var pos = Math.max(0, center - radius); pos < Math.min(indices.length, center + radius + 1); pos++)
    out.push(windowEntry(indices, pos, center))
  return out
}

// The positions the grid shows, as [first, last): the rows in view plus
// bufferRows above and below.
function gridWindow(count, cols, rowPitch, scrollY, viewportH, bufferRows) {
  if (count <= 0 || cols <= 0 || rowPitch <= 0) return { first: 0, last: 0 }
  var buffer = Math.max(0, bufferRows || 0)
  var rows = Math.ceil(count / cols)
  // A scroll past either end still shows the rows at that end, with their buffer.
  var topRow = Math.max(0, Math.min(rows - 1, Math.floor(scrollY / rowPitch)))
  var bottomRow = Math.max(topRow, Math.min(rows - 1, Math.floor((scrollY + Math.max(0, viewportH) - 1) / rowPitch)))
  return { first: Math.max(0, topRow - buffer) * cols, last: Math.min(count, (Math.min(rows - 1, bottomRow + buffer) + 1) * cols) }
}

// What a morph between the two views needs: the carousel's slices and the
// grid's tiles at once, each item once, in list order. A negative radius
// leaves the carousel out; no range leaves the grid out.
function unionWindow(indices, selectedPos, radius, range) {
  var out = []
  if (!indices || indices.length === 0) return out
  var center = clampPos(indices.length, selectedPos)
  var cFirst = radius >= 0 ? Math.max(0, center - radius) : 0
  var cLast = radius >= 0 ? Math.min(indices.length, center + radius + 1) : 0
  var gFirst = range ? Math.max(0, range.first) : 0
  var gLast = range ? Math.min(indices.length, range.last) : 0
  for (var pos = 0; pos < indices.length; pos++) {
    if ((pos >= cFirst && pos < cLast) || (pos >= gFirst && pos < gLast)) out.push(windowEntry(indices, pos, center))
    // Both ranges are behind: the rest of a long list is not walked.
    else if (pos >= cLast && pos >= gLast) break
  }
  return out
}

// Makes a ListModel hold exactly the given entries, in order, touching only
// what differs: a delegate whose key stays is moved or updated, never made
// again, so its decoded image survives a scroll, a selection or a morph.
function syncWindowModel(model, entries) {
  var stats = { inserted: 0, removed: 0, moved: 0, updated: 0 }
  var wanted = {}
  var i
  for (i = 0; i < entries.length; i++) wanted[entries[i].key] = true
  for (i = model.count - 1; i >= 0; i--) {
    if (!wanted[model.get(i).key]) { model.remove(i); stats.removed++ }
  }
  for (i = 0; i < entries.length; i++) {
    var entry = entries[i]
    var at = i
    while (at < model.count && model.get(at).key !== entry.key) at++
    if (at === model.count) {
      model.insert(i, { key: entry.key, itemIndex: entry.itemIndex, pos: entry.pos, rel: entry.rel })
      stats.inserted++
      continue
    }
    if (at !== i) { model.move(at, i, 1); stats.moved++ }
    var row = model.get(i)
    var changed = false
    if (row.itemIndex !== entry.itemIndex) { model.setProperty(i, "itemIndex", entry.itemIndex); changed = true }
    if (row.pos !== entry.pos) { model.setProperty(i, "pos", entry.pos); changed = true }
    if (row.rel !== entry.rel) { model.setProperty(i, "rel", entry.rel); changed = true }
    if (changed) stats.updated++
  }
  return stats
}

// The tile grid for a panel: 3 to 6 columns of hero-shaped tiles (5 on a
// 1080p screen), centered, under the tab strip and over the hints bar.
function gridLayout(panelW, panelH, options) {
  options = options || {}
  var w = Math.max(1, panelW), h = Math.max(1, panelH)
  var margin = Math.max(32, Math.round(w * 0.05))
  var gap = w >= 2400 ? 20 : 16
  var labelH = options.labelH === undefined ? 26 : options.labelH
  var top = options.top === undefined ? 112 : options.top
  var bottom = options.bottom === undefined ? 96 : options.bottom
  var available = Math.max(1, w - 2 * margin)
  var cols = Math.max(3, Math.min(6, Math.floor((available + gap) / (330 + gap))))
  var tileW = Math.max(1, Math.floor((available - (cols - 1) * gap) / cols))
  var tileH = Math.max(1, Math.round(tileW * HERO_HEIGHT / HERO_WIDTH))
  return {
    cols: cols, tileW: tileW, tileH: tileH, gap: gap, labelH: labelH,
    rowPitch: tileH + labelH + gap,
    gridLeft: Math.round((w - (cols * tileW + (cols - 1) * gap)) / 2),
    viewportTop: top,
    viewportH: Math.max(tileH + labelH, h - top - bottom)
  }
}

function rowsFor(count, cols) {
  return count > 0 && cols > 0 ? Math.ceil(count / cols) : 0
}

// Where the tile at a position sits, in the grid's own unscrolled space.
function gridRect(pos, layout) {
  var row = Math.floor(pos / layout.cols), col = pos % layout.cols
  return {
    x: layout.gridLeft + col * (layout.tileW + layout.gap),
    y: row * layout.rowPitch,
    width: layout.tileW, height: layout.tileH, row: row, col: col
  }
}

function maxScrollY(totalRows, layout) {
  if (totalRows <= 0) return 0
  return Math.max(0, totalRows * layout.rowPitch - layout.gap - layout.viewportH)
}

function clampScrollY(scrollY, totalRows, layout) {
  return Math.max(0, Math.min(maxScrollY(totalRows, layout), scrollY || 0))
}

// The nearest scroll that shows the whole row; the same one when it already does.
function scrollYForRow(scrollY, row, layout) {
  var top = row * layout.rowPitch
  var bottom = top + layout.rowPitch - layout.gap
  if (top < scrollY) return top
  if (bottom > scrollY + layout.viewportH) return bottom - layout.viewportH
  return scrollY
}

// An arrow key in the grid. Left and right run on through the rows; up and
// down keep the column and stop at the first and last row.
function gridMove(pos, count, cols, dx, dy) {
  if (count <= 0) return 0
  var next = clampPos(count, pos)
  if (dx) next = clampPos(count, next + dx)
  if (dy) {
    var target = next + dy * cols
    if (target < 0) target = next
    else if (target >= count) target = Math.floor(next / cols) < rowsFor(count, cols) - 1 ? count - 1 : next
    next = target
  }
  return next
}

// The scroll indicator's thumb; nothing to draw when everything fits.
function scrollIndicator(scrollY, totalRows, layout, trackH) {
  var max = maxScrollY(totalRows, layout)
  if (max <= 0 || trackH <= 0) return { visible: false, y: 0, height: 0 }
  var content = max + layout.viewportH
  var height = Math.max(24, Math.round(trackH * layout.viewportH / content))
  return { visible: true, y: Math.round((trackH - height) * clampScrollY(scrollY, totalRows, layout) / max), height: height }
}

// Where a slice sits in the carousel, rel slices from the selected one, which
// takes the hero box in the middle of a band of the given width.
function carouselRect(rel, geometry) {
  var g = geometry
  var step = g.sliceW + g.spacing
  var heroX = Math.round((g.width - g.heroW) / 2)
  if (rel === 0) return { x: heroX, y: 0, width: g.heroW, height: g.heroH }
  return {
    x: rel < 0 ? heroX + rel * step : heroX + g.heroW + g.spacing + (rel - 1) * step,
    y: (g.heroH - g.sliceH) / 2,
    width: g.sliceW, height: g.sliceH
  }
}

// The same for a slice on its way between two places: rel is a fraction while
// the selection moves, so every slice slides and grows with it.
function carouselRectAt(rel, geometry) {
  var low = Math.floor(rel)
  if (low === rel) return carouselRect(rel, geometry)
  return lerpRect(carouselRect(low, geometry), carouselRect(low + 1, geometry), rel - low)
}

function lerp(a, b, t) {
  return a + (b - a) * t
}

function lerpRect(a, b, t) {
  return { x: lerp(a.x, b.x, t), y: lerp(a.y, b.y, t), width: lerp(a.width, b.width, t), height: lerp(a.height, b.height, t) }
}

var SCRUB_EDGE_MARGIN = 40
var SCRUB_MIN_PITCH = 32
var SCRUB_MAX_PITCH = 96
var SCRUB_HYSTERESIS = 6

// Anchor horizontal pointer scrubbing on the first move in the carousel band.
// Left maps linearly to 0 at the left margin and right to count - 1 at the
// right margin, with per-item pitch clamped to SCRUB_MIN_PITCH..SCRUB_MAX_PITCH.
function createScrubAnchor(count, selectedPos, currX, panelWidth) {
  var anchorPos = Math.max(0, Math.min(Math.max(0, count - 1), selectedPos))
  var viewLeft = SCRUB_EDGE_MARGIN
  var viewRight = Math.max(viewLeft, panelWidth - SCRUB_EDGE_MARGIN)
  var leftCount = anchorPos
  var rightCount = Math.max(0, count - 1 - anchorPos)
  return {
    anchorX: currX,
    anchorPos: anchorPos,
    leftPitch: leftCount > 0 ? Math.max(SCRUB_MIN_PITCH, Math.min(SCRUB_MAX_PITCH, Math.max(0, currX - viewLeft) / leftCount)) : SCRUB_MAX_PITCH,
    rightPitch: rightCount > 0 ? Math.max(SCRUB_MIN_PITCH, Math.min(SCRUB_MAX_PITCH, Math.max(0, viewRight - currX) / rightCount)) : SCRUB_MAX_PITCH
  }
}

// Map pointer reading-order X to a position in [0, count - 1] around anchor,
// with SCRUB_HYSTERESIS px around boundaries so jitter never flaps neighbors.
function scrubPosition(count, selectedPos, anchor, currX) {
  if (count <= 0 || selectedPos < 0 || selectedPos >= count || !anchor) return selectedPos
  function centerOf(pos) {
    return pos >= anchor.anchorPos
      ? anchor.anchorX + (pos - anchor.anchorPos) * anchor.rightPitch
      : anchor.anchorX - (anchor.anchorPos - pos) * anchor.leftPitch
  }
  var leftBound = selectedPos > 0 ? (centerOf(selectedPos - 1) + centerOf(selectedPos)) / 2 : -Infinity
  var rightBound = selectedPos < count - 1 ? (centerOf(selectedPos) + centerOf(selectedPos + 1)) / 2 : Infinity
  if (currX >= leftBound - SCRUB_HYSTERESIS && currX <= rightBound + SCRUB_HYSTERESIS) return selectedPos
  var raw = currX >= anchor.anchorX
    ? anchor.anchorPos + Math.round((currX - anchor.anchorX) / anchor.rightPitch)
    : anchor.anchorPos - Math.round((anchor.anchorX - currX) / anchor.leftPitch)
  return Math.max(0, Math.min(count - 1, raw))
}

// What to select once the item at deletedIndex is gone: the next one shown,
// else the one before it. indices limits the choice to what a filter shows.
// index is where that item sits once the deleted one is out of the list.
function replacementSelection(items, deletedIndex, indices) {
  var list = Array.isArray(items) ? items : []
  var shown = indices
  if (!shown) {
    shown = []
    for (var i = 0; i < list.length; i++) shown.push(i)
  }
  var at = shown.indexOf(deletedIndex)
  if (at === -1 || shown.length < 2) return { id: "", index: -1 }
  var pick = at + 1 < shown.length ? shown[at + 1] : shown[at - 1]
  return { id: list[pick].id, index: pick > deletedIndex ? pick - 1 : pick }
}

function normalizeViewMode(text, fallback) {
  var value = String(text || "").trim()
  if (value === "carousel" || value === "tiles") return value
  return fallback === "tiles" ? "tiles" : "carousel"
}

// Which live preview the selected item gets, and how long the selection must
// rest first. Both carousel and tiles preview over the selected card while
// nothing is moving: "web" is `select --preview-web`, "video" is
// `select --preview-video`, "cells" the ASCII stream painted natively.
var TUNABLE_KINDS = { parallax: true, gl: true, audio: true, web: true }

// The kinds whose resolution and frame rate limit the selector can set.
function tunable(item) {
  return !!item && TUNABLE_KINDS[item.kind] === true
}

function previewPlan(item, state) {
  var none = { mode: "none", settleMs: 0 }
  state = state || {}
  if (!item || !state.opened) return none
  if (state.viewMode !== "carousel" && state.viewMode !== "tiles") return none
  if (state.morphing || state.catSwapping || state.filterFocused) return none
  if (state.viewMode === "tiles" && (state.scrolling || state.selectedInView === false)) return none
  if (item.kind === "audio") return { mode: "cells", settleMs: 0 }
  if (item.kind === "gl" || item.kind === "parallax") return { mode: "web", settleMs: 180 }
  if (item.kind === "qml") {
    if (item.media && state.memTotalKb > LOW_MEMORY_KB) return { mode: "video", settleMs: 400 }
    return { mode: "web", settleMs: 250 }
  }
  if (item.kind === "web") return { mode: "web", settleMs: 400 }
  if ((item.kind === "video" || item.kind === "custom") && item.media && state.memTotalKb > LOW_MEMORY_KB) return { mode: "video", settleMs: 400 }
  return none
}

// Whether the ASCII daemon should be alive: while the selected item in
// carousel or tiles is an ASCII scene, and never beside a previewer that has
// yet to end. It outlives the moments previewPlan pauses for (a category swap,
// scrolling, the filter), so walking a run of ASCII scenes does not restart it.
function cellsDaemonWanted(item, state) {
  state = state || {}
  var viewOk = state.viewMode === "carousel" || state.viewMode === "tiles"
  return !!item && item.kind === "audio" && !!state.opened && viewOk && !state.previewBusy
}

// The tile's opacity from where it sits against the grid's viewport: 1 inside,
// fading to 0 as it leaves by either edge, 0 once no part of it is in view.
function gridShown(gridY, tileH, layout) {
  var inside = Math.min(gridY + tileH - layout.viewportTop, layout.viewportTop + layout.viewportH - gridY)
  return Math.max(0, Math.min(1, inside / Math.max(1, tileH * 0.5)))
}

if (typeof module !== "undefined") {
  module.exports = {
    CATEGORY_ORDER: CATEGORY_ORDER,
    SCREENSAVER_CATEGORIES: SCREENSAVER_CATEGORIES,
    CATEGORY_META: CATEGORY_META,
    HERO_WIDTH: HERO_WIDTH,
    HERO_HEIGHT: HERO_HEIGHT,
    LOW_MEMORY_KB: LOW_MEMORY_KB,
    hexColor: hexColor,
    parseBackgroundRows: parseBackgroundRows,
    parseThemeRows: parseThemeRows,
    parsePosterLine: parsePosterLine,
    applyPosterLine: applyPosterLine,
    needsThemeThumb: needsThemeThumb,
    indexAtPos: indexAtPos,
    filterItems: filterItems,
    indicesInCategory: indicesInCategory,
    indexOfId: indexOfId,
    indexOfApplied: indexOfApplied,
    categoryIndexFor: categoryIndexFor,
    carouselWindow: carouselWindow,
    gridWindow: gridWindow,
    unionWindow: unionWindow,
    syncWindowModel: syncWindowModel,
    gridLayout: gridLayout,
    rowsFor: rowsFor,
    gridRect: gridRect,
    maxScrollY: maxScrollY,
    clampScrollY: clampScrollY,
    scrollYForRow: scrollYForRow,
    gridMove: gridMove,
    scrollIndicator: scrollIndicator,
    carouselRect: carouselRect,
    carouselRectAt: carouselRectAt,
    lerp: lerp,
    lerpRect: lerpRect,
    createScrubAnchor: createScrubAnchor,
    scrubPosition: scrubPosition,
    replacementSelection: replacementSelection,
    normalizeViewMode: normalizeViewMode,
    tunable: tunable,
    canBeScreensaver: canBeScreensaver,
    matchesChoice: matchesChoice,
    previewPlan: previewPlan,
    cellsDaemonWanted: cellsDaemonWanted,
    gridShown: gridShown
  }
}
