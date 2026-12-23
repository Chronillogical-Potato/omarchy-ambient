pragma ComponentBehavior: Bound
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import QtQuick
import QtQuick.Window
import "PreviewGrid.js" as PreviewGrid
import "SelectorModel.js" as SelectorModel
import Qt.labs.folderlistmodel
import qs.Commons
import qs.Ui

// One selector for backgrounds, screensavers and themes, in two views of the
// same cards: a carousel of slanted slices and a grid of tiles. Every card is
// one MorphCard that is moved and reshaped between the two, so switching views
// makes no card again and decodes no image twice.
Item {
  id: root

  // ------------------------------------------------------------------ state
  readonly property string home: Quickshell.env("HOME")
  readonly property string stateHome: Quickshell.env("XDG_STATE_HOME") || home + "/.local/state"
  readonly property string cacheHome: Quickshell.env("XDG_CACHE_HOME") || home + "/.cache"
  readonly property string viewStateDir: stateHome + "/omarchy/ambient-selector"
  readonly property string snapshotDir: cacheHome + "/omarchy/ambient-selector"

  property bool opened: false

  // Plugin context (set by Service.qml): own IPC target + plugin dir for bins.
  property string ipcTarget: "avillagran.ambient-selector"
  property string pluginDir: ""
  // The lists as they were when the selector last closed, kept by Service.qml:
  // an open draws them at once and replaces them only if the fresh list differs.
  property string cachedBgTsv: ""
  property string cachedThemeTsv: ""
  property string cachedTab: ""
  property string cachedChoice: ""
  property string cachedSsTab: ""
  property string cachedSsChoice: ""
  property bool currentResolved: false
  property double openedAt: 0
  // The lists as shown now, for Service.qml to keep.
  property string bgTsv: ""
  property string themeTsv: ""

  // "backgrounds" or "themes". Backgrounds also chooses for the screensaver,
  // which takes only the categories a screensaver can run.
  property string selectorMode: "backgrounds"
  property bool pickingScreensaver: false
  readonly property bool backgroundsMode: selectorMode === "backgrounds"
  readonly property bool themesMode: selectorMode === "themes"

  // { id, label, icon, count, indices } for each category that has items.
  property var categories: []
  property int categoryIndex: 0
  readonly property string activeCategoryId: backgroundsMode && categories[categoryIndex] ? categories[categoryIndex].id : ""
  property string currentTab: ""
  property bool amigaLoop: true
  property bool amigaMute: false

  property var currentItems: []
  // Bumped when currentItems is changed in place or replaced.
  property int itemsRev: 0
  property int selectedIndex: 0
  property int appliedIndex: -1
  property bool itemsLoaded: false
  property bool ingesting: false
  // The user moved the selection: a late answer about what is applied no
  // longer moves it.
  property bool userNavigated: false
  // rev is itemsRev: naming it makes a binding follow changes made in place.
  function itemAt(rev, index) { return root.currentItems[index] || null }
  readonly property var selectedItem: root.itemAt(root.itemsRev, root.selectedIndex)

  // --------------------------------------------------------------- filter
  property string filterText: ""
  // Keys are typed into the filter instead of running shortcuts.
  property bool filterFocused: false
  function filtered(rev, text) { return SelectorModel.filterItems(root.currentItems, text) }
  readonly property var filterResult: root.filtered(root.itemsRev, root.filterText)
  // What the cards show: the matches, of the open category in backgrounds.
  readonly property var visibleIndices: root.backgroundsMode
    ? SelectorModel.indicesInCategory(root.currentItems, root.filterResult.indices, root.activeCategoryId)
    : root.filterResult.indices
  readonly property int visibleCount: visibleIndices.length
  readonly property int selectedPos: Math.max(0, visibleIndices.indexOf(selectedIndex))
  onVisibleIndicesChanged: {
    root.scrubAnchor = null
    if (root.ingesting) return
    root.fixSelection()
    root.queueSync()
  }
  onSelectedPosChanged: { if (!root.ingesting) { root.revealSelected(); root.queueSync() } }

  function setFilter(text) {
    if (text === root.filterText) return
    root.filterText = text
    // A filter that leaves the open category empty moves to one with matches.
    if (root.backgroundsMode && text && root.visibleCount === 0) {
      for (var i = 0; i < root.categories.length; i++) {
        if (root.filterResult.counts[root.categories[i].id] > 0) { root.setCategory(i); break }
      }
    }
    root.jumpScroll(0)
    root.revealSelected()
  }
  function clearFilter() {
    root.filterFocused = false
    root.setFilter("")
  }
  // Reads the list itself: visibleCount may still be the old one while the
  // list is changing, and selectedIndex is an int that takes no undefined.
  function fixSelection() {
    var indices = root.visibleIndices
    if (!indices || indices.length === 0 || indices.indexOf(root.selectedIndex) !== -1) return
    root.selectedIndex = indices.indexOf(root.appliedIndex) !== -1 ? root.appliedIndex
      : SelectorModel.indexAtPos(indices, 0, root.selectedIndex)
  }
  function selectPos(pos) {
    root.selectedIndex = SelectorModel.indexAtPos(root.visibleIndices, pos, root.selectedIndex)
  }

  // ------------------------------------------------------ view and morph
  // "carousel" or "tiles": what the user asked for. morph follows it, 0 in the
  // carousel and 1 in the grid, and every card lies between the two by it.
  property string viewMode: "carousel"
  property real morph: 0
  readonly property real morphGoal: viewMode === "tiles" ? 1 : 0
  readonly property bool morphing: morph !== morphGoal
  onMorphingChanged: root.queueSync()

  NumberAnimation {
    id: morphAnim
    target: root
    property: "morph"
  }
  // A morph to the grid waits for the previewer to go, but not for long.
  Timer {
    id: morphGate
    interval: 90
    onTriggered: root.startMorph()
  }
  // Starts from wherever morph is, so a second toggle mid-flight turns back.
  function startMorph() {
    morphGate.stop()
    morphAnim.stop()
    if (root.morph === root.morphGoal) return
    root.syncWindow()
    morphAnim.from = root.morph
    morphAnim.to = root.morphGoal
    morphAnim.duration = Style.duration(root.morphGoal === 1 ? 280 : 300)
    morphAnim.easing.type = root.morphGoal === 1 ? Easing.OutCubic : Easing.OutExpo
    morphAnim.start()
  }
  function setViewMode(mode, instant) {
    mode = SelectorModel.normalizeViewMode(mode, "carousel")
    if (mode === root.viewMode && !instant) return
    // From here no preview is wanted: the previewer is told to end and the
    // live window hides before a single card moves.
    root.viewMode = mode
    root.scrubAnchor = null
    if (mode === "tiles") root.revealSelected(true)
    if (instant) {
      morphGate.stop()
      morphAnim.stop()
      root.morph = root.morphGoal
      root.syncWindow()
      return
    }
    if (root.previewBusy) morphGate.restart()
    else root.startMorph()
  }
  function toggleViewMode() {
    root.setViewMode(root.viewMode === "tiles" ? "carousel" : "tiles")
    Quickshell.execDetached(["sh", "-c", 'mkdir -p "$1" && printf %s "$3" > "$1/$2"', "sh",
      root.viewStateDir, "view-" + root.selectorMode, root.viewMode])
  }
  FileView { id: viewFile; blockLoading: true; printErrors: false }
  function loadViewMode() {
    viewFile.path = root.viewStateDir + "/view-" + root.selectorMode
    viewFile.reload()
    root.setViewMode(SelectorModel.normalizeViewMode(viewFile.text(), "carousel"), true)
  }

  // ---------------------------------------------------------- geometry
  readonly property real panelW: panel.width
  readonly property real panelH: panel.height
  onPanelWChanged: if (root.opened && root.itemsLoaded && panelW > 0 && panelH > 0) { root.revealSelected(true); root.queueSync() }
  onPanelHChanged: if (root.opened && root.itemsLoaded && panelW > 0 && panelH > 0) { root.revealSelected(true); root.queueSync() }
  readonly property int catCount: backgroundsMode ? categories.length : 0
  // Under the desktop's own bar, which shows through the scrim: this window
  // ignores exclusive zones, so the bar's strip is not kept clear for it.
  readonly property int barY: 48
  readonly property int barH: 40
  readonly property int headerH: 34
  readonly property int catSpacing: 8
  readonly property int labelH: 28
  readonly property int tabGap: 6
  // The hero keeps Omarchy's image picker proportions and shrinks only where
  // the screen cannot hold it with every category header.
  readonly property real heroScale: Math.max(0.5, Math.min(1,
    (panelH - 2 * 96 - catCount * (headerH + catSpacing) - labelH - 12) / SelectorModel.HERO_HEIGHT,
    panelW * 0.56 / SelectorModel.HERO_WIDTH))
  readonly property int expandedWidth: Math.round(SelectorModel.HERO_WIDTH * heroScale)
  readonly property int expandedHeight: Math.round(SelectorModel.HERO_HEIGHT * heroScale)
  readonly property int sliceWidth: Math.round(108 * heroScale)
  readonly property int sliceHeight: Math.round(432 * heroScale)
  readonly property int sliceSpacing: -Math.round(30 * heroScale)
  readonly property int skewOffset: Math.round(28 * heroScale)
  readonly property int carouselRadius: 7
  readonly property var carGeo: ({
    width: panelW, heroW: expandedWidth, heroH: expandedHeight,
    sliceW: sliceWidth, sliceH: sliceHeight, spacing: sliceSpacing
  })
  // Carousel: the headers stacked, the open one with its band of slices under it.
  readonly property int bandH: 6 + expandedHeight + labelH
  readonly property int stackH: catCount * headerH + Math.max(0, catCount - 1) * catSpacing + bandH
  readonly property int stackTop: Math.round((panelH - stackH) / 2)
  readonly property int carouselTop: stackTop + (catCount > 0 ? categoryIndex * (headerH + catSpacing) + headerH : 0) + 6
  readonly property rect heroRect: Qt.rect(Math.round((panelW - expandedWidth) / 2), carouselTop, expandedWidth, expandedHeight)
  // Tiles: the headers in a strip on the top bar, the grid under it.
  readonly property var layout: SelectorModel.gridLayout(panelW, panelH, { top: barY + barH + 18, bottom: 96 })
  readonly property int tabW: Math.min(136, Math.max(108,
    Math.floor((panelW - 2 * layout.gridLeft - 360 - Math.max(0, catCount - 1) * tabGap) / Math.max(1, catCount))))
  readonly property int totalRows: SelectorModel.rowsFor(visibleCount, layout.cols)
  readonly property int tabsLeft: Math.round((panelW - (catCount * tabW + Math.max(0, catCount - 1) * tabGap)) / 2)

  // The grid scrolls by this, with no Flickable: cards place themselves.
  property real scrollTarget: 0
  property bool scrollAnimated: true
  property real scrollY: scrollTarget
  Behavior on scrollY {
    enabled: root.scrollAnimated
    NumberAnimation { duration: Style.duration(200); easing.type: Easing.OutCubic }
  }
  readonly property var gridRange: SelectorModel.gridWindow(visibleCount, layout.cols, layout.rowPitch, scrollY, layout.viewportH, 1)
  readonly property int gridFirst: gridRange.first
  readonly property int gridLast: gridRange.last
  onGridFirstChanged: root.queueSync()
  onGridLastChanged: root.queueSync()
  readonly property var scrollThumb: SelectorModel.scrollIndicator(scrollY, totalRows, layout, layout.viewportH)
  // Active card preview box: hero slice in carousel, selected tile in tiles.
  readonly property var selectedGridR: SelectorModel.gridRect(Math.max(0, root.selectedPos), root.layout)
  readonly property real selectedTileY: root.layout.viewportTop + selectedGridR.y - root.scrollY
  readonly property bool gridScrolling: Math.abs(root.scrollY - root.scrollTarget) > 0.5
  readonly property bool selectedTileInView: root.visibleCount > 0 && root.selectedPos >= 0
    && selectedTileY >= root.layout.viewportTop - 1
    && selectedTileY + selectedGridR.height <= root.layout.viewportTop + root.layout.viewportH + 1
  readonly property rect previewRect: root.viewMode === "tiles"
    ? Qt.rect(Math.round(selectedGridR.x), Math.round(selectedTileY), Math.round(selectedGridR.width), Math.round(selectedGridR.height))
    : root.heroRect
  // In tiles mode inset external previewers by the 3px selection stroke so the
  // tile's accent border remains visible framing the live video/GL/web preview.
  readonly property rect externalPreviewRect: root.viewMode === "tiles" && previewRect.width > 12 && previewRect.height > 12
    ? Qt.rect(previewRect.x + 3, previewRect.y + 3, previewRect.width - 6, previewRect.height - 6)
    : previewRect
  readonly property int previewSkew: root.viewMode === "tiles" ? 0 : root.skewOffset

  function jumpScroll(y) {
    root.scrollAnimated = false
    root.scrollTarget = SelectorModel.clampScrollY(y, root.totalRows, root.layout)
    root.scrollAnimated = true
  }
  function scrollBy(rows) {
    root.scrollTarget = SelectorModel.clampScrollY(root.scrollTarget + rows * root.layout.rowPitch, root.totalRows, root.layout)
  }
  function revealSelected(instant) {
    if (root.viewMode !== "tiles" || root.visibleCount === 0) return
    var row = Math.floor(root.selectedPos / root.layout.cols)
    var y = SelectorModel.clampScrollY(SelectorModel.scrollYForRow(root.scrollTarget, row, root.layout), root.totalRows, root.layout)
    if (instant) root.jumpScroll(y); else root.scrollTarget = y
  }

  // ------------------------------------------------------- card window
  // The cards that exist: the slices around the selection, the tiles in view,
  // or both while one view turns into the other.
  ListModel { id: windowModel }
  property bool syncQueued: false
  function queueSync() {
    if (root.syncQueued) return
    root.syncQueued = true
    Qt.callLater(root.syncWindow)
  }
  function syncWindow() {
    root.syncQueued = false
    if (!root.opened) { windowModel.clear(); return }
    var carousel = root.viewMode === "carousel" || root.morph < 1
    var grid = root.viewMode === "tiles" || root.morph > 0
    SelectorModel.syncWindowModel(windowModel, SelectorModel.unionWindow(root.visibleIndices, root.selectedPos,
      carousel ? root.carouselRadius : -1, grid ? { first: root.gridFirst, last: root.gridLast } : null))
  }

  // ------------------------------------------------------ live effects
  // live ascii/audio effect previews — one daemon serves the selected slice
  property var fxCells: ({})
  property real fxVolume: 0
  property int receivedWindow: 0
  property int paintWindow: 0
  property real receivedFps: 0
  property real paintFps: 0
  property double measuredAt: Date.now()
  Timer {
    interval:1000;repeat:true;running:root.opened
    onTriggered: {
      var now=Date.now(),elapsed=Math.max(1,now-root.measuredAt)
      root.receivedFps=root.receivedWindow*1000/elapsed
      root.paintFps=root.paintWindow*1000/elapsed
      root.receivedWindow=0;root.paintWindow=0;root.measuredAt=now
    }
  }
  property var pixelGrid: ({})
  property var activePreviewCanvas: null
  property bool fxDaemonUp: false
  // The ASCII daemon runs only while the carousel's selected slice is an
  // ASCII scene, and never beside the web or video previewer: one preview
  // process at most. A GL scene in the same category has its own previewer.
  readonly property bool fxWanted: SelectorModel.cellsDaemonWanted(root.selectedItem, {
    opened: root.opened && root.itemsLoaded && root.backgroundsMode && root.visibleCount > 0,
    viewMode: root.viewMode, previewBusy: root.previewBusy
  })
  property int fxFramesRcvd: 0
  property string fxLastErr: ""
  property int fxLinesSeen: 0
  property int fxSubCount: 0
  property int fxTick: 0
  property int fxVisCount: 0

  // Live previews repaint every cell from JavaScript, so a slow machine trades
  // grid and frame rate for smoothness. A fast one never leaves the first level.
  // cols is a target: the slice decides the rows and the exact grid.
  readonly property var previewLevels: [
    { cols: 232, fps: 30 },
    { cols: 174, fps: 30 },
    { cols: 116, fps: 30 },
    { cols: 116, fps: 20 },
    { cols: 87, fps: 20 }
  ]
  readonly property int previewPaintBudgetMs: 40
  // A native frame is cheap to paint at any size, so what counts is the share
  // of a core the frame rate adds up to: a slow machine still has to step down.
  readonly property real previewNativeShare: 0.35
  readonly property real previewBudgetMs: root.previewNative
    ? root.previewNativeShare * 1000 / root.previewLevels[root.previewLevel].fps
    : root.previewPaintBudgetMs
  property bool previewNative: false
  readonly property int previewSettlePaints: 6
  readonly property int previewSamplePaints: 12
  // The finest level is only for native painting; Canvas starts one below.
  property int previewLevel: 1
  // The finest level that has run within budget; a level that failed is not retried.
  property int previewCeiling: 0
  property real previewPaintMs: 0
  property var previewPaints: []
  // Set once the native painter fails to load, so no slice tries it again.
  property bool nativePreviewUnavailable: false
  // The live preview is painted in its own small surface over the selected
  // slice: a frame then redraws that rectangle, not the whole carousel window.
  property var liveNative: null
  property rect liveNativeRect: Qt.rect(0, 0, 0, 0)
  // The daemon's output read natively: frames reach the native view without
  // a line parser and a JavaScript call each. Without the module, fxDaemon runs.
  property var fxStream: null
  property bool useFallbackDaemon: false
  readonly property var fxStreamCommand: useFallbackDaemon
    ? [root.scriptPath("bin/select"), "--preview-daemon"]
    : [root.scriptPath("bin/preview-daemon"), "--preview-daemon", "--ambient-preview"]
  readonly property bool fxRunning: fxStream ? fxStream.running : fxDaemon.running
  readonly property int fxProcessId: fxStream ? fxStream.processId : fxDaemon.processId
  function fxWrite(text) { if (fxStream) fxStream.write(text); else fxDaemon.write(text) }
  function fxStreamRunning(running) {
    root.fxDaemonUp = running
    if (!running) root.fxCells = ({})
  }
  Component.onCompleted: {
    try {
      var stream = Qt.createQmlObject('import QtQuick; import "' + Qt.resolvedUrl("native/AmbientCells")
        + '" as Native; Native.PreviewStream {}', root, "ambient-stream")
      stream.command = Qt.binding(function() { return root.fxStreamCommand })
      stream.sink = Qt.binding(function() { return root.nativeSink ? root.nativeSink.nativeView : null })
      stream.sinkEffect = Qt.binding(function() { return root.nativeSink ? root.nativeSink.fxName : "" })
      stream.runningChanged.connect(function() { root.fxStreamRunning(stream.running) })
      stream.startFailed.connect(function() {
        if (!root.useFallbackDaemon) {
          root.useFallbackDaemon = true
          stream.running = Qt.binding(function() { return root.fxWanted })
        }
      })
      stream.line.connect(root.fxLine)
      stream.frame.connect(root.fxFrame)
      root.fxStream = stream
      stream.running = Qt.binding(function() { return root.fxWanted })
    } catch (error) {
      root.fxStream = null
    }
  }
  Component.onDestruction: {
    if (root.fxStream) {
      root.fxStream.running = false
      root.fxStream.sink = null
    }
    if (root.liveNative) {
      root.liveNative.destroy()
      root.liveNative = null
    }
    root.activePreviewCanvas = null
  }
  function sharedNativeView() {
    if (root.liveNative || root.nativePreviewUnavailable) return root.liveNative
    try {
      root.liveNative = Qt.createQmlObject('import QtQuick; import "' + Qt.resolvedUrl("native/AmbientCells")
        + '" as Native; Native.CellPreview { anchors.fill: parent }', livePreviewHost, "ambient-cells")
      root.liveNative.skew = Qt.binding(function() { return root.previewSkew })
      // The slice's own stroke is under the live window: the native view
      // draws it again along its slanted edge, with no Shape over it.
      if (root.liveNative.borderWidth !== undefined) {
        root.liveNative.borderColor = Qt.binding(function() { return root.selectedBorder })
        root.liveNative.borderWidth = 3
      }
      root.previewNative = true
      root.liveNative.painted.connect(function(ms) {
        root.paintWindow += 1
        root.notePreviewPaint(ms)
      })
    } catch (error) {
      if (root.liveNative) { root.liveNative.destroy(); root.liveNative = null }
      root.nativePreviewUnavailable = true
    }
    return root.liveNative
  }
  readonly property var _cellAlphaSet: ({
    "matrix-reactive": true, "eye-reactive": true, "tunnel-reactive": true,
    "neon-city": true, "vector-highway": true, "circuit-run": true, "sunset-drive": true,
    "live-terminal": true, "data-globe": true, "aquarium": true, "jellyfish": true,
    "cockpit": true, "sand-clock": true, "sand-clock-chladni": true, "sand-clock-dunes": true,
    "sand-clock-galaxy": true, "sand-clock-ferrofluid": true, "sand-clock-excavation": true,
    "sand-clock-zen": true, "sand-clock-foundry": true, "sand-clock-swarm": true,
    "sand-clock-shore": true, "sand-clock-glass": true, "sand-clock-dust-devil": true,
    "sand-clock-spectrum": true, "sand-clock-mandala": true, "event-horizon": true,
    "supernova": true, "solar-system": true, "abyss": true, "load-canyon": true,
    "neon-avenue": true, "packet-grid": true, "silicon": true
  })
  function cellAlpha(name) {
    return root._cellAlphaSet[name] ? 1 : 0.78 + Math.min(1, root.fxVolume * 3) * 0.22
  }
  // What the open carousel really costs: this shell and the preview daemon, as
  // a share of one core. Where /proc can be read this picks the level; paint
  // time alone misses the render thread and the daemon, most of the bill.
  readonly property real previewCpuBudget: 0.5
  property real previewCpu: -1
  property var previewCpuLast: null
  property int previewCpuSettle: 0
  FileView { id: shellStat; path: "/proc/self/stat"; blockLoading: true }
  // A video preview is a decoder with its frames: with 2.5 GiB of memory or
  // less none runs, and a video shows its poster.
  property int memTotalKb: 0
  FileView {
    id: memInfo; path: "/proc/meminfo"; blockLoading: true
    onLoaded: {
      const total = /^MemTotal:\s+(\d+)\s*kB/m.exec(String(memInfo.text() || ""))
      if (total) root.memTotalKb = Number(total[1])
    }
  }
  FileView { id: daemonChildren; blockLoading: true
    path: root.fxProcessId ? "/proc/" + root.fxProcessId + "/task/" + root.fxProcessId + "/children" : "" }
  FileView { id: daemonStat; blockLoading: true }
  function statTicks(text) {
    var fields = String(text || "").slice(String(text || "").lastIndexOf(")") + 2).split(" ")
    return fields.length > 13 ? Number(fields[11]) + Number(fields[12]) : NaN
  }
  function samplePreviewCpu() {
    shellStat.reload()
    var ticks = statTicks(shellStat.text())
    if (root.fxProcessId > 0) {
      daemonStat.path = "/proc/" + root.fxProcessId + "/stat"
      daemonStat.reload()
      var selfTicks = statTicks(daemonStat.text())
      if (!isNaN(selfTicks)) ticks += selfTicks
      daemonChildren.reload()
      var children = String(daemonChildren.text() || "").trim().split(" ").filter(function(pid) { return pid !== "" })
      for (var i = 0; i < children.length; i++) {
        daemonStat.path = "/proc/" + children[i] + "/stat"
        daemonStat.reload()
        var childTicks = statTicks(daemonStat.text())
        if (!isNaN(childTicks)) ticks += childTicks
      }
    }
    var now = Date.now(), last = root.previewCpuLast
    root.previewCpuLast = {at: now, ticks: ticks}
    if (!last || isNaN(ticks) || isNaN(last.ticks) || now <= last.at) return
    root.previewCpu = (ticks - last.ticks) / 100 / ((now - last.at) / 1000)
    if (root.previewCpuSettle > 0) { root.previewCpuSettle -= 1; return }
    if (root.previewCpu > root.previewCpuBudget && root.previewLevel < root.previewLevels.length - 1) {
      root.previewLevel += 1
      root.previewCeiling = root.previewLevel
      root.previewCpuSettle = 2
    } else if (root.previewCpu * 2 < root.previewCpuBudget && root.previewLevel > root.previewCeiling) {
      root.previewLevel -= 1
      root.previewCpuSettle = 2
    }
  }
  Timer {
    interval: 2000; repeat: true
    running: root.opened && root.fxDaemonUp
    onRunningChanged: if (running) { root.previewCpuLast = null; root.previewCpuSettle = 1 }
    onTriggered: root.samplePreviewCpu()
  }

  function notePreviewPaint(ms) {
    root.previewPaints.push(ms)
    // Native glyphs are rasterized on first use, so its first frames run slow.
    var settle = root.previewNative ? root.previewSettlePaints * 3 : root.previewSettlePaints
    var paints = root.previewPaints.slice(settle)
    if (paints.length < root.previewSamplePaints) return
    paints.sort(function(a, b) { return a - b })
    root.previewPaintMs = paints[Math.floor(paints.length / 2)]
    root.previewPaints = []
    // Once the real CPU share is known it decides; paint time only reports.
    if (root.previewCpu >= 0) return
    // Native painting costs about the same at any grid on a dense screen, so
    // below 174x50 it only steps down when frames are actually being dropped.
    var keepingUp = root.paintFps >= root.previewLevels[root.previewLevel].fps * 0.8
    var floor = root.previewNative && keepingUp ? 1 : root.previewLevels.length - 1
    if (root.previewPaintMs > root.previewBudgetMs && root.previewLevel < floor) {
      root.previewLevel += 1
      root.previewCeiling = root.previewLevel
    } else if (root.previewNative && root.previewLevel > root.previewCeiling) {
      // Native cost is mostly filling the view, not the cells: with half the
      // budget left the finer grid fits, and if not it steps back once for good.
      var up = root.previewLevels[root.previewLevel - 1]
      if (root.previewPaintMs < root.previewNativeShare * 1000 / up.fps * 0.5) root.previewLevel -= 1
    }
  }

  // The live view whose native painter takes raw daemon lines for its effect.
  property var nativeSink: null
  // A frame the native stream gave the sink; the rest of what fxLine does for one.
  function fxFrame(volume) {
    root.fxLinesSeen += 1
    root.fxLastErr = ""
    root.fxFramesRcvd += 1
    root.receivedWindow += 1
    root.fxVolume = volume
    if (root.nativeSink) root.nativeSink.frameTaken()
  }

  function fxLine(line) {
    root.fxLinesSeen += 1
    var sink = root.nativeSink
    // The native view takes runs or plain cells; the Canvas only plain cells.
    if (sink && sink.fxName && (line.startsWith('{"fx":"' + sink.fxName + '","runs":"')
        || line.startsWith('{"fx":"' + sink.fxName + '","cells":"'))) {
      root.fxLastErr = ""
      root.fxFramesRcvd += 1
      root.receivedWindow += 1
      var at = line.lastIndexOf('"volume":')
      root.fxVolume = at > 0 ? (parseFloat(line.slice(at + 9)) || 0) : 0
      sink.takeLine(line)
      return
    }
    var d
    try { d = JSON.parse(line) } catch (e) {
      root.fxLastErr = line.substring(0, 60)
      return
    }
    if (d.cells !== undefined && d.fx !== undefined) {
      root.fxLastErr = ""
      root.fxFramesRcvd += 1
      root.receivedWindow += 1
      root.fxVolume = d.volume || 0
      // fresh object every frame — reassigning the same map reference would
      // not trigger change notifications
      var m = {}
      for (var k in root.fxCells) m[k] = root.fxCells[k]
      m[d.fx] = d.cells
      root.fxCells = m
    }
  }

  function fxSub(fx, cols, rows, fps, runs) {
    root.fxSubCount += 1
    if (!root.fxRunning) return
    // Runs carry the same cells in about a third of the text; older daemons ignore the format.
    var sub = { cmd: "sub", fx: fx, cols: cols, rows: rows, fps: fps }
    if (runs) sub.format = "runs"
    root.fxWrite(JSON.stringify(sub) + "\n")
  }

  function fxUnsub(fx) {
    if (!root.fxRunning) return
    root.fxWrite(JSON.stringify({ cmd: "unsub", fx: fx }) + "\n")
  }

  signal runTest(var cmd, string returnTab, string returnId, bool returnScreensaver)

  // What is applied now, as `select --current-choice` names it.
  property string originalPath: ""
  property string activeBgChoice: ""
  property string activeSsChoice: ""
  property string activeBgTab: ""
  property string activeSsTab: ""
  property string requestedTab: ""
  property string requestedItemId: ""

  // An item to select once the next list has it: what takes a deleted
  // theme's place.
  property string keepSelectionId: ""

  // Visual language copied 1:1 from the Omarchy image picker.
  property bool showLabels: true
  property color dimColor: Color.background || "#101315"
  property color foreground: (Color.imagePicker && Color.imagePicker.text) || Color.foreground || "#e6edf3"
  property color scrim: (Color.imagePicker && Color.imagePicker.scrim) || "#90101315"
  property color selectedBorder: (Color.imagePicker && Color.imagePicker.selectedBorder) || Color.accent || "#89dceb"
  property color unselectedBorder: (Color.imagePicker && Color.imagePicker.unselectedBorder) || "#557b8b92"

  onOpenedChanged: { root.receivedWindow=0; root.paintWindow=0; root.measuredAt=Date.now(); if (!opened) root.resetSelection() }

  function fileUrl(path) {
    if (!path) return ""
    if (path.indexOf("://") !== -1) return path
    if (path.charAt(0) !== "/") return ""
    return "file://" + path
  }

  function resetSelection() {
    morphGate.stop()
    morphAnim.stop()
    swapAnim.stop()
    previewDelay.stop()
    root.previewQueued = false
    previewProc.running = false
    posterProc.running = false
    root.itemsLoaded = false
    root.currentItems = []
    root.itemsRev += 1
    root.categories = []
    root.selectedIndex = 0
    root.appliedIndex = -1
    root.categoryIndex = 0
    root.pendingCategory = -1
    root.catSwapping = false
    root.bandOpen = 1
    root.filterText = ""
    root.filterFocused = false
    root.deleteConfirmOpen = false
    root.scrubAnchor = null
    root.shownTsv = ""
    root.requestedItemId = ""
    root.nativeSink = null
    root.nativeSettled = false
    if (root.liveNative) {
      root.liveNative.destroy()
      root.liveNative = null
    }
    root.activePreviewCanvas = null
    root.liveNativeRect = Qt.rect(0, 0, 0, 0)
    root.tuningOverrides = ({})
    windowModel.clear()
  }

  function scriptPath(name) {
    return root.pluginDir + "/" + name
  }

  // -------------------------------------------------------- open, lists
  // The single IpcHandler for the whole plugin lives in Service.qml (target
  // = plugin id); it delegates here. mode is "backgrounds", "themes" or ""
  // for the mode last shown.
  function toggleMode(mode, screensaver, tab, selectId, explicitTarget) {
    var hasExplicit = explicitTarget !== undefined ? !!explicitTarget : (mode !== "")
    mode = mode || root.selectorMode
    tab = String(tab || "")
    selectId = String(selectId || "")
    if (!root.opened) root.open(mode, screensaver, tab, selectId, hasExplicit)
    else if (mode === root.selectorMode && !!screensaver === root.pickingScreensaver && (!tab || tab === root.activeCategoryId)) root.close(true)
    else root.showMode(mode, screensaver, tab, selectId, hasExplicit)
  }
  function openMode(mode, screensaver, tab, selectId, explicitTarget) {
    var hasExplicit = explicitTarget !== undefined ? !!explicitTarget : (mode !== "")
    mode = mode || root.selectorMode
    tab = String(tab || "")
    selectId = String(selectId || "")
    if (!root.opened) root.open(mode, screensaver, tab, selectId, hasExplicit)
    else root.showMode(mode, screensaver, tab, selectId, hasExplicit)
  }
  function toggle() { root.toggleMode("", root.pickingScreensaver, "", "", false) }

  function open(mode, screensaver, tab, selectId, explicitTarget) {
    root.opened = true
    root.showMode(mode || root.selectorMode, screensaver, tab || "", selectId || "", explicitTarget)
    loadFallbackTimer.restart()
  }

  // Draws the mode from what is at hand (the list kept in memory, else the
  // snapshot on disk) and asks for the fresh one behind it.
  function showMode(mode, screensaver, tab, selectId, explicitTarget) {
    if (root.resolutionChanged) Quickshell.execDetached([root.scriptPath("bin/select"),"--tune-revert"])
    root.resolutionChanged = false
    resolutionApplyTimer.stop()
    root.resetSelection()
    root.selectorMode = mode === "themes" ? "themes" : "backgrounds"
    root.pickingScreensaver = root.backgroundsMode && !!screensaver
    root.requestedTab = root.backgroundsMode ? String(tab || "") : ""
    root.requestedItemId = root.backgroundsMode ? String(selectId || "") : ""
    root.userNavigated = false
    root.posterAsked = false
    root.currentResolved = false
    root.openedAt = Date.now()
    // Seed active choice/tab synchronously from fresh in-memory cache first,
    // falling back to cached current-state.tsv only on cold shell starts so
    // frame 0 opens directly on the active background/screensaver without
    // flashing a stale pre-apply file value.
    if (root.backgroundsMode) {
      if (!root.activeBgChoice && root.cachedChoice) root.activeBgChoice = root.cachedChoice
      if (!root.activeBgTab && root.cachedTab) root.activeBgTab = root.cachedTab
      if (!root.activeSsChoice && root.cachedSsChoice) root.activeSsChoice = root.cachedSsChoice
      if (!root.activeSsTab && root.cachedSsTab) root.activeSsTab = root.cachedSsTab
      if (!root.activeBgChoice || !root.activeSsChoice) {
        currentStateFile.reload()
        var csLines = String(currentStateFile.text() || "").replace(/\r/g, "").split("\n")
        var cBg = (csLines[0] || "").split("\t")
        var cSs = (csLines[1] || "").split("\t")
        if (!root.activeBgChoice && (cBg[0] || "").trim()) root.activeBgChoice = cBg[0].trim()
        if (!root.activeBgTab && (cBg[1] || "").trim()) root.activeBgTab = cBg[1].trim()
        if (!root.activeSsChoice && (cSs[0] || "").trim()) root.activeSsChoice = cSs[0].trim()
        if (!root.activeSsTab && (cSs[1] || "").trim()) root.activeSsTab = cSs[1].trim()
      }
    }
    root.originalPath = root.pickingScreensaver
      ? (root.activeSsChoice || root.cachedSsChoice)
      : (root.activeBgChoice || root.originalPath || root.cachedChoice)
    root.currentTab = root.requestedTab || (root.pickingScreensaver
      ? (root.activeSsTab || root.cachedSsTab)
      : (root.activeBgTab || root.currentTab || root.cachedTab))
    root.loadViewMode()
    var known = root.themesMode ? (root.themeTsv || root.cachedThemeTsv) : (root.bgTsv || root.cachedBgTsv)
    if (!known) {
      var snap = root.themesMode ? themeSnapshotFile : bgSnapshotFile
      snap.reload()
      known = String(snap.text() || "")
    }
    if (known) root.ingest(root.selectorMode, known)
    root.refreshList()
    if (root.backgroundsMode) {
      if (!explicitTarget && !root.requestedTab && !screensaver) pickingForRead.running = true
      fpsCounterRead.running = true
      energySaverRead.running = true
      freezeRead.running = true
      qualityRead.running = true
      root.askModels()
      newerRead.running = true
      currentBothProc.running = true
    } else {
      themeBackgroundRead.running = true
      root.currentResolved = true
    }
    Qt.callLater(() => { if (root.opened) keyHandler.forceActiveFocus() })
  }
  FileView { id: bgSnapshotFile; path: root.snapshotDir + "/snapshot-backgrounds.tsv"; blockLoading: true; printErrors: false }
  FileView { id: themeSnapshotFile; path: root.snapshotDir + "/snapshot-themes.tsv"; blockLoading: true; printErrors: false }
  FileView { id: currentStateFile; path: root.snapshotDir + "/current-state.tsv"; blockLoading: true; printErrors: false }

  // Even with nothing to list, the panel has to show and take Escape.
  Timer {
    id: loadFallbackTimer
    interval: 1500
    onTriggered: if (root.opened && !root.itemsLoaded) root.itemsLoaded = true
  }

  property string listMode: ""
  property bool listAgain: false
  function refreshList() {
    if (listProc.running) { root.listAgain = true; return }
    root.listMode = root.selectorMode
    listProc.command = root.themesMode
      ? [root.scriptPath("bin/select"), "--list-themes", "--tsv"]
      : [root.scriptPath("bin/select"), "--preview-list", "all", "--tuning",
         root.pickingScreensaver ? "--for-screensaver" : "--for-background"]
    listProc.running = true
  }
  Process {
    id: listProc
    stdout: StdioCollector {
      onStreamFinished: {
        if (!root.opened || root.listMode !== root.selectorMode) return
        // A selector that printed nothing leaves what is shown alone.
        if (this.text.trim() === "" && root.itemsLoaded && root.currentItems.length > 0) return
        root.ingest(root.listMode, this.text)
      }
    }
    onExited: {
      if (!root.opened) return
      if (root.listAgain || root.listMode !== root.selectorMode) {
        root.listAgain = false
        Qt.callLater(root.refreshList)
      } else if (!root.itemsLoaded) {
        root.itemsLoaded = true
      }
    }
  }

  // The text the cards were last built from, and for which target.
  property string shownTsv: ""
  property bool shownForScreensaver: false
  function ingest(mode, tsv) {
    if (mode !== root.selectorMode) return
    var keepId = root.keepSelectionId || (root.userNavigated && root.selectedItem ? root.selectedItem.id : root.requestedItemId)
    root.keepSelectionId = ""
    if (root.itemsLoaded && tsv === root.shownTsv && root.shownForScreensaver === root.pickingScreensaver) return
    var keepCategory = root.activeCategoryId
    var items, cats = []
    if (mode === "themes") {
      items = SelectorModel.parseThemeRows(tsv)
    } else {
      var parsed = SelectorModel.parseBackgroundRows(tsv, root.pickingScreensaver ? { only: SelectorModel.SCREENSAVER_CATEGORIES } : {})
      items = parsed.items
      cats = parsed.categories
    }
    var applied = -1
    if (mode === "themes") {
      for (var t = 0; t < items.length; t++) { if (items[t].active) { applied = t; break } }
    } else {
      applied = SelectorModel.indexOfApplied(items, root.originalPath)
    }
    var selected = keepId ? SelectorModel.indexOfId(items, keepId) : -1
    var category = -1
    if (mode === "backgrounds" && root.requestedTab && !root.userNavigated) {
      category = SelectorModel.categoryIndexFor(cats, root.requestedTab)
      if (category !== -1 && selected === -1) {
        if (applied !== -1 && items[applied].category === root.requestedTab) selected = applied
        else selected = SelectorModel.indexAtPos(cats[category].indices, 0, 0)
      }
    }
    if (selected === -1) selected = applied
    if (category === -1) {
      category = SelectorModel.categoryIndexFor(cats, selected !== -1 ? items[selected].category
        : (root.userNavigated ? keepCategory : root.currentTab || keepCategory))
    }
    if (category === -1) category = 0
    if (selected === -1) selected = SelectorModel.indexAtPos(cats.length > 0 ? cats[category].indices : null, 0, 0)

    root.ingesting = true
    root.shownTsv = tsv
    root.shownForScreensaver = root.pickingScreensaver
    root.appliedIndex = applied
    root.categoryIndex = category
    root.categories = cats
    root.currentItems = items
    root.selectedIndex = selected
    root.itemsRev += 1
    root.ingesting = false
    root.itemsLoaded = true
    if (mode === "themes") root.themeTsv = tsv; else root.bgTsv = tsv
    root.fixSelection()
    root.revealSelected(true)
    root.syncWindow()
    root.askPosters()
    Qt.callLater(() => { if (root.opened) keyHandler.forceActiveFocus() })
  }

  // Selects what is applied (or the explicitly requested section tab/item),
  // once the selector has reported both active choices, unless the user moved.
  function selectCurrentItem() {
    if (!root.itemsLoaded || !root.backgroundsMode || root.currentItems.length === 0) return
    var applied = SelectorModel.indexOfApplied(root.currentItems, root.originalPath)
    root.appliedIndex = applied
    if (root.userNavigated) return
    var nextCat = root.categoryIndex
    var nextSel = root.selectedIndex
    if (root.requestedItemId) {
      var reqIdx = SelectorModel.indexOfId(root.currentItems, root.requestedItemId)
      if (reqIdx !== -1) {
        var reqItemCat = SelectorModel.categoryIndexFor(root.categories, root.currentItems[reqIdx].category)
        if (reqItemCat !== -1) nextCat = reqItemCat
        nextSel = reqIdx
      }
    } else if (root.requestedTab) {
      var reqCat = SelectorModel.categoryIndexFor(root.categories, root.requestedTab)
      if (reqCat !== -1) {
        nextCat = reqCat
        if (applied !== -1 && root.currentItems[applied].category === root.requestedTab) {
          nextSel = applied
        } else {
          nextSel = SelectorModel.indexAtPos(root.categories[reqCat].indices, 0, nextSel)
        }
      }
    } else if (applied !== -1) {
      var category = SelectorModel.categoryIndexFor(root.categories, root.currentItems[applied].category)
      if (category !== -1) nextCat = category
      nextSel = applied
    } else if (root.currentTab) {
      var tab = SelectorModel.categoryIndexFor(root.categories, root.currentTab)
      if (tab !== -1) nextCat = tab
    }
    root.ingesting = true
    root.categoryIndex = nextCat
    root.selectedIndex = nextSel
    root.ingesting = false
    root.fixSelection()
    root.revealSelected(true)
    root.syncWindow()
  }

  // Videos without a poster yet get one made in the background, and themes
  // still showing their full-size PNG get a small JPEG: each arrives as a
  // line and is set on its card in place, with nothing else redrawn.
  property bool posterAsked: false
  function askPosters() {
    if (root.posterAsked || posterProc.running) return
    for (var i = 0; i < root.currentItems.length; i++) {
      var item = root.currentItems[i]
      if (root.themesMode ? SelectorModel.needsThemeThumb(item) : ((item.kind === "video" || item.kind === "qml") && !item.preview)) {
        root.posterAsked = true
        posterProc.command = [root.scriptPath("bin/select"), root.themesMode ? "--cache-theme-thumbs" : "--cache-posters"]
        posterProc.running = true
        return
      }
    }
  }
  Process {
    id: posterProc
    stdout: SplitParser {
      onRead: function(line) {
        if (SelectorModel.applyPosterLine(root.currentItems, line) !== -1) root.itemsRev += 1
      }
    }
  }

  // ------------------------------------------------------- categories
  // A category change closes the band, swaps, and opens it again.
  property bool catSwapping: false
  property int pendingCategory: -1
  property real bandOpen: 1
  SequentialAnimation {
    id: swapAnim
    NumberAnimation { target: root; property: "bandOpen"; to: 0; duration: Style.duration(120); easing.type: Easing.OutCubic }
    ScriptAction { script: root.commitCategory() }
    NumberAnimation { target: root; property: "bandOpen"; to: 1; duration: Style.duration(200); easing.type: Easing.OutCubic }
    ScriptAction { script: root.catSwapping = false }
  }
  function commitCategory() {
    var idx = root.pendingCategory
    root.pendingCategory = -1
    if (idx >= 0 && idx < root.categories.length) root.setCategory(idx)
  }
  function setCategory(idx) {
    root.categoryIndex = idx
    root.jumpScroll(0)
    root.fixSelection()
    root.revealSelected(true)
    root.syncWindow()
  }
  function switchCategory(idx) {
    if (idx < 0 || idx >= root.categories.length) return
    if (idx === (root.pendingCategory >= 0 ? root.pendingCategory : root.categoryIndex)) return
    root.userNavigated = true
    root.flushResolution()
    root.pendingCategory = idx
    swapAnim.restart()
    root.catSwapping = true
  }
  function stepCategory(dir) {
    var count = root.categories.length
    if (count < 2) return
    var from = root.pendingCategory >= 0 ? root.pendingCategory : root.categoryIndex
    root.switchCategory((from + dir + count) % count)
  }

  // --------------------------------------------------------- selection
  function select(index) {
    if (index < 0 || index >= root.currentItems.length) return
    root.userNavigated = true
    var item = root.currentItems[index]
    var category = SelectorModel.categoryIndexFor(root.categories, item.category)
    if (root.backgroundsMode && category !== -1 && category !== root.categoryIndex) root.setCategory(category)
    root.selectedIndex = index
  }
  // dx moves along the list; dy moves a row in the grid.
  function moveItem(dx, dy) {
    if (root.catSwapping || root.visibleCount === 0) return
    root.scrubAnchor = null
    root.scrubSeen = false
    var count = root.visibleCount
    var pos = root.viewMode === "tiles"
      ? SelectorModel.gridMove(root.selectedPos, count, root.layout.cols, dx, dy || 0)
      : (root.selectedPos + dx + count) % count
    root.userNavigated = true
    root.selectPos(pos)
  }

  function amigaActive() { return root.backgroundsMode && !!root.selectedItem && root.selectedItem.kind === "amiga" }
  function audioActive() { return root.backgroundsMode && root.tunable(root.selectedItem) }

  function toggleAmigaLoop() {
    if (!root.amigaActive()) return
    Quickshell.execDetached([root.home + "/.config/omarchy/plugins/io.github.avillagran.omarchy-amiga/bin/omarchy-amiga", "toggle-loop"])
    root.amigaLoop = !root.amigaLoop
  }

  function toggleAmigaMute() {
    if (!root.amigaActive()) return
    Quickshell.execDetached([root.home + "/.config/omarchy/plugins/io.github.avillagran.omarchy-amiga/bin/omarchy-amiga", "toggle-mute"])
    root.amigaMute = !root.amigaMute
  }

  // The arrows change how fine the selected scene is drawn. A background shows
  // it right away behind the carousel; Escape puts everything back.
  readonly property int maxResolutionSteps: 4
  property int resolutionSteps: 0
  property string resolutionItem: ""
  property bool resolutionChanged: false
  property var tuningOverrides: ({})
  readonly property int minFps: 20
  readonly property int maxFps: 240
  readonly property int fpsStep: 10
  // 0 is auto: the renderer climbs to what this machine affords, up to the
  // display's rate, and learns how fine a grid it can draw there.
  readonly property int autoFps: 0
  property int fpsLimit: autoFps
  property int learnedFps: 0
  property int learnedDensity: 0
  readonly property string resolutionLabel: resolutionSteps !== 0 ? (resolutionSteps > 0 ? "+" : "") + resolutionSteps
    : "auto" + (fpsLimit === autoFps && learnedDensity > 0 ? " (+" + learnedDensity + ")" : "")
  readonly property string fpsLabel: fpsLimit !== autoFps ? fpsLimit + " fps"
    : "auto" + (learnedFps > 0 ? " (" + learnedFps + " fps)" : "")
  property bool fpsCounter: false
  property bool energySaver: true
  // ASCII, HTML, GL and parallax scenes take the same resolution and frame
  // rate limit: the others draw at a lower scale where ASCII ones draw a
  // coarser grid.
  function tunable(item) { return root.backgroundsMode && SelectorModel.tunable(item) }
  function toggleFpsCounter() {
    root.fpsCounter=!root.fpsCounter
    Quickshell.execDetached([root.scriptPath("bin/select"),"--fps-counter"])
  }
  function toggleEnergySaver() {
    root.energySaver=!root.energySaver
    Quickshell.execDetached([root.scriptPath("bin/select"),"--energy-saver",root.energySaver ? "on" : "off"])
  }
  // Whether a background stops when windows leave only a strip of it.
  property bool freeze: false
  function toggleFreeze() {
    root.freeze=!root.freeze
    Quickshell.execDetached([root.scriptPath("bin/select"),"--freeze",root.freeze ? "on" : "off"])
  }
  // The detail of the native scenes. The running one starts again to take it, so
  // it is told only once the key rests.
  readonly property var qualities: ["auto", "high", "medium", "low"]
  property string quality: "auto"
  function nextQuality() {
    root.quality=root.qualities[(root.qualities.indexOf(root.quality)+1)%root.qualities.length]
    qualityApplyTimer.restart()
  }
  Timer {
    id: qualityApplyTimer
    interval: 600
    onTriggered: Quickshell.execDetached([root.scriptPath("bin/select"),"--quality",root.quality])
  }
  // A newer release, when there is one (omarchy-ambient update check).
  property string newer: ""
  Process {
    id: newerRead
    command: [root.scriptPath("bin/select"),"--newer",root.pluginDir.split("/").pop().replace(/^v/, "")]
    stdout: StdioCollector { onStreamFinished: root.newer=/^[0-9.]+$/.test(this.text.trim()) ? this.text.trim() : "" }
  }
  // The native scenes' models, made ahead of the first time one is picked. Done
  // already, the command ends at once.
  property bool modelsAsked: false
  function askModels() {
    if (root.modelsAsked) return
    root.modelsAsked=true
    Quickshell.execDetached([root.scriptPath("bin/select"),"--models"])
  }
  // Whether applying a theme brings its background along.
  property bool themeBackground: true
  function toggleThemeBackground() {
    root.themeBackground=!root.themeBackground
    Quickshell.execDetached([root.scriptPath("bin/select"),"--theme-background",root.themeBackground ? "on" : "off"])
  }
  function stepResolution(delta) {
    const item=root.currentItems[root.selectedIndex]
    if (!root.tunable(item)) return
    const next=Math.max(-root.maxResolutionSteps,Math.min(root.maxResolutionSteps,root.resolutionSteps+delta))
    if (next === root.resolutionSteps) return
    root.resolutionSteps=next
    root.resolutionItem=item.path
    root.tuningOverrides[item.path]={ resSteps: root.resolutionSteps, fpsLimit: root.fpsLimit }
    resolutionApplyTimer.restart()
  }
  function stepFpsLimit(delta) {
    const item=root.currentItems[root.selectedIndex]
    if (!root.tunable(item)) return
    // From auto the steps start at what auto reached; below the minimum is auto again.
    const from=root.fpsLimit === root.autoFps ? (root.learnedFps || root.minFps) : root.fpsLimit
    const wanted=from+delta
    const next=root.fpsLimit !== root.autoFps && wanted < root.minFps ? root.autoFps
      : Math.max(root.minFps,Math.min(root.maxFps,wanted))
    if (next === root.fpsLimit) return
    root.fpsLimit=next
    root.resolutionItem=item.path
    root.tuningOverrides[item.path]={ resSteps: root.resolutionSteps, fpsLimit: root.fpsLimit }
    resolutionApplyTimer.restart()
  }
  function sendTuning() {
    root.resolutionChanged=true
    Quickshell.execDetached([root.scriptPath("bin/select"),"--tune",root.resolutionItem,String(root.resolutionSteps),String(root.fpsLimit)])
  }
  function flushResolution() {
    if (!resolutionApplyTimer.running) return
    resolutionApplyTimer.stop()
    root.sendTuning()
  }
  function readResolution() {
    root.flushResolution()
    const item=root.currentItems[root.selectedIndex]
    root.resolutionSteps=0
    root.fpsLimit=root.autoFps
    root.learnedFps=0
    root.learnedDensity=0
    if (!root.tunable(item)) return
    const ov=root.tuningOverrides[item.path]
    if (ov) {
      root.resolutionSteps=ov.resSteps
      root.fpsLimit=ov.fpsLimit
      root.learnedFps=item.learnedFps || 0
      root.learnedDensity=item.learnedDensity || 0
      return
    }
    if (item.hasTuning) {
      root.resolutionSteps=item.resSteps
      root.fpsLimit=item.fpsLimit
      root.learnedFps=item.learnedFps
      root.learnedDensity=item.learnedDensity
      return
    }
    resolutionRead.command=[root.scriptPath("bin/select"),"--tune-get",item.path]
    resolutionRead.running=true
  }
  onSelectedIndexChanged: if (!root.ingesting) readResolution()
  onCurrentItemsChanged: if (!root.ingesting) readResolution()
  onIngestingChanged: if (!root.ingesting) readResolution()

  function close(restore) {
    if (!restore) { root.applyCurrent(); return }
    resolutionApplyTimer.stop()
    if (root.resolutionChanged) Quickshell.execDetached([root.scriptPath("bin/select"),"--tune-revert"])
    root.resolutionChanged=false
    root.tuningOverrides=({})
    root.opened=false
  }
  function applyAs(asScreensaver, closeAfter) {
    const item = root.currentItems[root.selectedIndex]
    if (!item) {
      if (closeAfter) root.opened = false
      return
    }
    if (asScreensaver && !SelectorModel.canBeScreensaver(item)) return
    const pending = resolutionApplyTimer.running && root.resolutionItem === item.path
    resolutionApplyTimer.stop()
    root.resolutionChanged = false
    const flag = asScreensaver ? "--apply-ss" : "--apply-bg"
    Quickshell.execDetached([root.scriptPath("bin/select"), flag, item.category, item.id]
      .concat(pending ? [String(root.resolutionSteps), String(root.fpsLimit)] : []))
    const choiceId = item.applied || item.id
    if (asScreensaver) {
      root.activeSsChoice = choiceId
      root.activeSsTab = item.category
      if (root.pickingScreensaver) {
        root.originalPath = choiceId
        root.currentTab = item.category
        root.appliedIndex = root.selectedIndex
      }
    } else {
      root.activeBgChoice = choiceId
      root.activeBgTab = item.category
      if (!root.pickingScreensaver) {
        root.originalPath = choiceId
        root.currentTab = item.category
        root.appliedIndex = root.selectedIndex
      }
    }
    if (closeAfter) root.opened = false
  }
  function testFocused() {
    const item = root.currentItems[root.selectedIndex]
    if (!item || !SelectorModel.canBeScreensaver(item)) return
    const returnTab = root.activeCategoryId || item.category || ""
    const returnId = item.id || ""
    const returnSs = root.pickingScreensaver
    resolutionApplyTimer.stop()
    if (root.resolutionChanged) Quickshell.execDetached([root.scriptPath("bin/select"), "--tune-revert"])
    root.resolutionChanged = false
    root.opened = false
    root.runTest([root.scriptPath("bin/select"), "--test-item", item.category, item.id], returnTab, returnId, returnSs)
  }
  function testScreensaver() {
    const item = root.currentItems[root.selectedIndex]
    const returnTab = root.activeCategoryId || (item ? item.category : "") || ""
    const returnId = item ? (item.id || "") : ""
    const returnSs = root.pickingScreensaver
    resolutionApplyTimer.stop()
    if (root.resolutionChanged) Quickshell.execDetached([root.scriptPath("bin/select"), "--tune-revert"])
    root.resolutionChanged = false
    root.opened = false
    root.runTest([root.scriptPath("bin/select"), "--test-screensaver"], returnTab, returnId, returnSs)
  }
  function applyCurrent() {
    const item=root.currentItems[root.selectedIndex]
    if (root.themesMode) {
      if (item) Quickshell.execDetached([root.scriptPath("bin/select"),"--apply-theme",item.id,root.themeBackground ? "on" : "off"])
      root.opened=false
      return
    }
    root.applyAs(root.pickingScreensaver, true)
  }

  // ------------------------------------------------------ theme delete
  property bool deleteConfirmOpen: false
  property string pendingDeleteId: ""
  property string pendingDeleteName: ""
  function requestDelete() {
    const item = root.selectedItem
    if (!root.themesMode || !item || !item.deletable) return
    root.pendingDeleteId = item.id
    root.pendingDeleteName = item.name
    root.deleteConfirmOpen = true
  }
  function cancelDelete() {
    root.deleteConfirmOpen = false
    root.pendingDeleteId = ""
  }
  function confirmDelete() {
    root.deleteConfirmOpen = false
    const index = SelectorModel.indexOfId(root.currentItems, root.pendingDeleteId)
    if (index === -1 || deleteProc.running) return
    root.keepSelectionId = SelectorModel.replacementSelection(root.currentItems, index, root.visibleIndices).id
    deleteProc.command = [root.scriptPath("bin/select"), "--delete-theme", root.pendingDeleteId]
    deleteProc.running = true
    root.pendingDeleteId = ""
  }
  Process {
    id: deleteProc
    onExited: if (root.opened && root.themesMode) root.refreshList()
  }

  // ------------------------------------------------------------------ procs
  // Live ascii/audio effect daemon, where the native stream is missing. One
  // instance while the carousel shows ASCII scenes; the selected slice
  // subscribes to its effect and paints the frames it streams.
  Process {
    id: fxDaemon
    command: [root.scriptPath("bin/select"),"--preview-daemon"]
    stdinEnabled: true
    running: root.fxWanted && !root.fxStream
    onRunningChanged: {
      if (root.fxStream) return
      if (running) {
        root.fxDaemonUp = true
      } else {
        root.fxDaemonUp = false
        root.fxCells = ({})
      }
    }
    stdout: SplitParser {
      onRead: function(line) { root.fxLine(line) }
    }
  }

  // ----------------------------------------------------- preview director
  // One live preview at most, and only over the carousel's selected slice
  // while nothing moves. SelectorModel.previewPlan names it: "cells" is the
  // ASCII stream painted in the live window below; "web" and "video" are a
  // process of their own (omarchy-ambient preview) that draws in a box over
  // the slice, cut to its slant. It starts once the selection has rested,
  // ends the moment the selection moves, the view turns to tiles or the
  // selector closes (it ends with its stdin, so not even a crashed shell
  // leaves it behind), and the poster stays under it.
  //
  // One at a time: a previewer takes a moment to end after it is asked to,
  // and the next one starts only once it has, so a run through the scenes
  // never holds two. One that ends by itself (3: too little free memory)
  // leaves its poster showing.
  readonly property var previewPlan: SelectorModel.previewPlan(root.selectedItem, {
    opened: root.opened && root.itemsLoaded && root.backgroundsMode && !root.deleteConfirmOpen && root.visibleCount > 0,
    viewMode: root.viewMode, morphing: root.morphing, catSwapping: root.catSwapping,
    filterFocused: root.filterFocused, memTotalKb: root.memTotalKb,
    scrolling: root.viewMode === "tiles" && root.gridScrolling,
    selectedInView: root.viewMode !== "tiles" || root.selectedTileInView
  })
  readonly property bool cellsPreview: previewPlan.mode === "cells"
  // The live view is built only once the painter is known and its first level
  // is chosen: its session string depends on previewLevel, and a level changed
  // while the view is still being built is a binding loop on that string.
  property bool nativeSettled: false
  onCellsPreviewChanged: {
    if (!root.cellsPreview) { root.nativeSettled = false; return }
    // Native painting starts at the finest level; Canvas stays one below.
    if (root.sharedNativeView() && root.previewLevel === 1 && root.previewPaints.length === 0) root.previewLevel = 0
    root.nativeSettled = true
  }
  // "<mode>\t<what to preview>\t<x,y,w,h>\t<skew>", or "" when no process is wanted.
  readonly property string externalWanted: {
    if (previewPlan.mode !== "web" && previewPlan.mode !== "video") return ""
    const target = previewPlan.mode === "video" ? root.selectedItem.media : root.selectedItem.id
    if (!target) return ""
    const box = root.externalPreviewRect
    return previewPlan.mode + "\t" + target + "\t" + [box.x, box.y, box.width, box.height].join(",") + "\t" + root.previewSkew
  }
  // A previewer was started and has not ended yet.
  property bool previewBusy: false
  // The selection settled on a scene while the last previewer was still ending.
  property bool previewQueued: false
  onExternalWantedChanged: {
    root.previewQueued = false
    previewProc.running = false
    if (root.externalWanted) {
      previewDelay.interval = root.previewPlan.settleMs
      previewDelay.restart()
    } else {
      previewDelay.stop()
    }
  }
  function startPreview() {
    if (!root.externalWanted || !panel.screen) return
    if (root.previewBusy) { root.previewQueued = true; return }
    root.previewQueued = false
    const wanted = root.externalWanted.split("\t")
    previewProc.command = [root.scriptPath("bin/select"), wanted[0] === "video" ? "--preview-video" : "--preview-web",
      wanted[1], panel.screen.name, wanted[2], wanted[3]]
    root.previewBusy = true
    previewProc.running = true
  }
  function previewEnded() {
    root.previewBusy = false
    // The grid was waiting for this.
    if (morphGate.running) root.startMorph()
    // Once the Process is done telling that it ended.
    if (root.previewQueued) Qt.callLater(root.startQueuedPreview)
  }
  function startQueuedPreview() {
    if (root.previewQueued) root.startPreview()
  }
  Timer {
    id: previewDelay
    onTriggered: root.startPreview()
  }
  Process {
    id: previewProc
    stdinEnabled: true
    stdout: SplitParser {
      // A click on the live scene is a click on its slice.
      onRead: function(line) { if (line === "click" && root.externalWanted) root.applyCurrent() }
    }
    onExited: root.previewEnded()
    // A command that could not start never exits.
    onRunningChanged: if (!running && root.previewBusy) root.previewEnded()
  }

  // the live view may outlive the daemon's startup race — a heartbeat lets it
  // subscribe again
  Timer {
    interval: 800
    repeat: true
    running: root.fxWanted
    onTriggered: root.fxTick += 1
  }

  Timer {
    id: resolutionApplyTimer
    interval: 300
    onTriggered: root.sendTuning()
  }

  Process {
    id: pickingForRead
    command: [root.scriptPath("bin/select"),"--picking-for"]
    stdout: StdioCollector {
      onStreamFinished: {
        // What the selector will apply to decides, whatever opened the panel.
        const screensaver = this.text.trim()==="screensaver"
        if (!root.opened || !root.backgroundsMode || screensaver === root.pickingScreensaver) return
        root.pickingScreensaver = screensaver
        if (screensaver) {
          root.originalPath = root.activeSsChoice
          if (!root.requestedTab) root.currentTab = root.activeSsTab
        }
        if (root.shownTsv) root.ingest("backgrounds", root.shownTsv)
        currentBothProc.running = true
      }
    }
  }

  Process {
    id: fpsCounterRead
    command: [root.scriptPath("bin/select"),"--fps-counter-get"]
    stdout: StdioCollector {
      onStreamFinished: root.fpsCounter=this.text.trim()==="1"
    }
  }

  Process {
    id: themeBackgroundRead
    command: [root.scriptPath("bin/select"),"--theme-background-get"]
    stdout: StdioCollector {
      onStreamFinished: root.themeBackground=this.text.trim()!=="0"
    }
  }

  Process {
    id: qualityRead
    command: [root.scriptPath("bin/select"),"--quality-get"]
    stdout: StdioCollector {
      onStreamFinished: if (!qualityApplyTimer.running) root.quality=root.qualities.includes(this.text.trim()) ? this.text.trim() : "auto"
    }
  }

  Process {
    id: freezeRead
    command: [root.scriptPath("bin/select"),"--freeze-get"]
    stdout: StdioCollector {
      onStreamFinished: root.freeze=this.text.trim()==="1"
    }
  }

  Process {
    id: energySaverRead
    command: [root.scriptPath("bin/select"),"--energy-saver-get"]
    stdout: StdioCollector {
      onStreamFinished: root.energySaver=this.text.trim()!=="0"
    }
  }

  Process {
    id: resolutionRead
    stdout: StdioCollector {
      onStreamFinished: {
        if (resolutionApplyTimer.running) return
        const tuning=this.text.trim().split(" ")
        root.resolutionSteps=parseInt(tuning[0])||0
        const fps=parseInt(tuning[1])
        root.fpsLimit=isNaN(fps) ? root.autoFps : fps
        root.learnedFps=parseInt(tuning[2])||0
        root.learnedDensity=parseInt(tuning[3])||0
      }
    }
  }

  Process {
    id: currentBothProc
    command: [root.scriptPath("bin/select"),"--current-both"]
    stdout: StdioCollector {
      onStreamFinished: {
        if (!root.opened || !root.backgroundsMode) return
        const lines = this.text.replace(/\r/g, "").split("\n")
        const bgParts = (lines[0] || "").split("\t")
        const ssParts = (lines[1] || "").split("\t")
        root.activeBgChoice = (bgParts[0] || "").trim()
        root.activeBgTab = (bgParts[1] || "").trim()
        root.activeSsChoice = (ssParts[0] || "").trim()
        root.activeSsTab = (ssParts[1] || "").trim()
        root.originalPath = root.pickingScreensaver ? root.activeSsChoice : root.activeBgChoice
        if (!root.requestedTab) {
          const tab = root.pickingScreensaver ? root.activeSsTab : root.activeBgTab
          if (SelectorModel.CATEGORY_META[tab]) root.currentTab = tab
        }
        root.currentResolved = true
        root.selectCurrentItem()
      }
    }
  }

  Process {
    id: readAmigaLoopProc
    command: ["cat", root.home + "/.local/state/omarchy/amiga/loop"]
    running: root.opened && root.amigaActive()
    stdout: StdioCollector { onStreamFinished: root.amigaLoop = this.text.trim() !== "off" }
  }

  Process {
    id: readAmigaMuteProc
    command: ["cat", root.home + "/.local/state/omarchy/amiga/mute"]
    running: root.opened && root.amigaActive()
    stdout: StdioCollector { onStreamFinished: root.amigaMute = this.text.trim() === "on" }
  }

  // Live refresh: re-list when the open category's source dir changes (the
  // user added or removed something while the panel is still open).
  readonly property string watchDir: {
    if (root.themesMode) return home + "/.config/omarchy/themes"
    const cat = root.activeCategoryId
    // A scene dropped into ~/Wallpapers/Web shows up while the selector is open.
    if (cat === "web") return Quickshell.env("OMARCHY_AMBIENT_WEB_DIR") || home + "/Wallpapers/Web"
    if (cat === "amiga") return home + "/.local/share/omarchy-ambient/amiga/demos"
    if (cat === "vibes") return home + "/Games/vibes"
    if (cat === "parallax") return home + "/Wallpapers/Animated"
    if (cat === "videos") return home + "/Wallpapers/Videos"
    if (cat === "images") return home + "/Wallpapers/Images"
    return home + "/.config/omarchy/animated"
  }

  FolderListModel {
    id: dirWatcher
    folder: root.opened ? "file://" + root.watchDir : ""
    showDirs: true
    showFiles: true
    onCountChanged: if (root.opened) dirRefreshTimer.restart()
  }

  Timer {
    id: dirRefreshTimer
    interval: 500
    repeat: false
    onTriggered: {
      if (root.opened && root.itemsLoaded && !root.catSwapping) root.refreshList()
    }
  }

  // ----------------------------------------------------------- keyboard
  // Pointer scrubbing over the carousel band, anchored on its first move.
  property var scrubAnchor: null
  property bool scrubSeen: false
  property real scrubStartX: 0

  function handleKey(event) {
    const key = event.key, mods = event.modifiers
    const shift = !!(mods & Qt.ShiftModifier)
    if (key === Qt.Key_Escape) {
      if (root.filterText || root.filterFocused) root.clearFilter(); else root.close(true)
      return true
    }
    if (key === Qt.Key_Return || key === Qt.Key_Enter) { root.applyCurrent(); return true }
    if (key === Qt.Key_Tab || key === Qt.Key_Backtab) { root.toggleViewMode(); return true }
    if (key === Qt.Key_Left) { root.moveItem(-1, 0); return true }
    if (key === Qt.Key_Right) { root.moveItem(1, 0); return true }
    if (key === Qt.Key_Up || key === Qt.Key_Down) {
      const down = key === Qt.Key_Down ? 1 : -1
      // The carousel's categories are stacked, so up and down walk them; with
      // one category, or with Shift, they set how fine the scene is drawn.
      if (shift) root.stepResolution(-down)
      else if (root.viewMode === "tiles") root.moveItem(0, down)
      else if (root.catCount > 1) root.stepCategory(down)
      else root.stepResolution(-down)
      return true
    }
    if (key === Qt.Key_PageUp) { root.stepCategory(-1); return true }
    if (key === Qt.Key_PageDown) { root.stepCategory(1); return true }
    if (key === Qt.Key_Home || key === Qt.Key_End) {
      if (root.visibleCount > 0) {
        root.userNavigated = true
        root.selectPos(key === Qt.Key_Home ? 0 : root.visibleCount - 1)
      }
      return true
    }
    if (key === Qt.Key_Delete) { root.requestDelete(); return true }
    if (mods & (Qt.AltModifier | Qt.MetaModifier)) return false
    if (key === Qt.Key_Backspace) {
      if (!root.filterText) root.filterFocused = false
      else if (mods & Qt.ControlModifier) root.setFilter(root.filterText.replace(/\s+$/, "").replace(/\S+$/, ""))
      else root.setFilter(root.filterText.slice(0, -1))
      return true
    }
    if (key === Qt.Key_U && mods === Qt.ControlModifier) { root.setFilter(""); return true }
    if (mods & Qt.ControlModifier) return false
    if (key === Qt.Key_Slash && !root.filterFocused) { root.filterFocused = true; return true }

    const text = event.text
    const printable = !!text && text.length === 1 && text >= " " && text !== "\x7f"
    // Before anything is typed; "/" first filters for a name that starts with b.
    if (root.themesMode && key === Qt.Key_B && !root.filterFocused && !root.filterText) {
      if (!event.isAutoRepeat) root.toggleThemeBackground()
      return true
    }
    // Themes filter as soon as a letter is typed; backgrounds after "/".
    if (root.filterFocused || (root.themesMode && printable && /[^\s\/+\-=_*]/.test(text))) {
      if (!printable) return false
      root.filterFocused = true
      root.setFilter(root.filterText + text)
      return true
    }

    if (key === Qt.Key_G) { root.toggleViewMode(); return true }
    if (!root.backgroundsMode) return false
    if (key === Qt.Key_S) { if (!event.isAutoRepeat) root.applyAs(true, false); return true }
    if (key === Qt.Key_B) { if (!event.isAutoRepeat) root.applyAs(false, false); return true }
    if (key === Qt.Key_T) {
      if (!event.isAutoRepeat) {
        if (shift) root.testScreensaver()
        else root.testFocused()
      }
      return true
    }
    if (key >= Qt.Key_1 && key <= Qt.Key_9) { root.switchCategory(key - Qt.Key_1); return true }
    if (key === Qt.Key_F) { if (!event.isAutoRepeat) root.toggleFpsCounter(); return true }
    if (key === Qt.Key_E) { if (!event.isAutoRepeat) root.toggleEnergySaver(); return true }
    if (key === Qt.Key_R) { if (!event.isAutoRepeat) root.toggleFreeze(); return true }
    if (key === Qt.Key_Q) { if (!event.isAutoRepeat) root.nextQuality(); return true }
    if (root.amigaActive() && key === Qt.Key_L) { root.toggleAmigaLoop(); return true }
    if (root.amigaActive() && key === Qt.Key_M) { root.toggleAmigaMute(); return true }
    if (key === Qt.Key_Plus || key === Qt.Key_Equal || key === Qt.Key_Asterisk) {
      // Shift on + and - types another key on many layouts.
      root.stepFpsLimit(root.fpsStep * (key === Qt.Key_Asterisk || shift ? 2 : 1))
      return true
    }
    if (key === Qt.Key_Minus || key === Qt.Key_Underscore) {
      root.stepFpsLimit(-root.fpsStep * (key === Qt.Key_Underscore || shift ? 2 : 1))
      return true
    }
    return false
  }

  // The keys that do something right now, for the bar at the bottom.
  readonly property var hints: {
    const fg = root.foreground, on = root.selectedBorder, off = Util.alpha(root.foreground, 0.45)
    const tiles = root.viewMode === "tiles", many = root.catCount > 1
    const list = [{ text: tiles ? "← → ↑ ↓ item" : "← → item", color: fg }]
    if (many) list.push({ text: tiles ? "pgup pgdn category" : "↑ ↓ category", color: fg })
    list.push({ text: root.pickingScreensaver ? "⏎ screensaver" : "⏎ apply", color: on, bold: true })
    if (root.backgroundsMode) {
      list.push({ text: "B background", color: fg })
      const ssOk = SelectorModel.canBeScreensaver(root.selectedItem)
      list.push({ text: "S screensaver", color: ssOk ? fg : off })
      list.push({ text: "t test", color: ssOk ? fg : off })
      list.push({ text: "T ss test", color: fg })
    }
    if (root.themesMode) list.push({ text: "B background " + (root.themeBackground ? "on" : "off"), color: root.themeBackground ? on : off })
    list.push({ text: "tab " + (tiles ? "carousel" : "tiles"), color: fg })
    list.push({ text: root.themesMode ? "type to filter" : "/ filter", color: root.filterFocused || root.filterText ? on : fg })
    if (root.themesMode && root.selectedItem && root.selectedItem.deletable === true) list.push({ text: "del delete", color: fg })
    if (root.audioActive()) {
      list.push({ text: (!tiles && !many ? "↑ ↓" : "shift ↑ ↓") + " resolution " + root.resolutionLabel, color: fg })
      list.push({ text: "+ − limit " + root.fpsLabel + " · shift ×2", color: fg })
    }
    if (root.backgroundsMode) {
      list.push({ text: "F fps " + (root.fpsCounter ? "on" : "off"), color: root.fpsCounter ? on : off })
      list.push({ text: "E energy " + (root.energySaver ? "on" : "off"), color: root.energySaver ? on : off })
      list.push({ text: "R freeze " + (root.freeze ? "on" : "off"), color: root.freeze ? on : off })
      list.push({ text: "Q quality " + root.quality, color: root.quality === "auto" ? off : on })
    }
    if (root.amigaActive()) {
      list.push({ text: "L loop " + (root.amigaLoop ? "on" : "off"), color: root.amigaLoop ? on : off })
      list.push({ text: "M mute " + (root.amigaMute ? "on" : "off"), color: root.amigaMute ? off : on })
    }
    list.push({ text: "esc " + (root.filterText || root.filterFocused ? "clear" : "cancel"), color: fg })
    return list
  }

  // ------------------------------------------------------------------ layer
  PanelWindow {
    id: livePreviewWindow
    screen: panel.screen
    // Shown once the selected effect has drawn a frame: until then the slice
    // keeps its poster, so switching never shows the desktop through it. It
    // hides the moment the director stops wanting it, before any card moves.
    visible: root.opened && root.cellsPreview && !!root.liveNative && !!root.nativeSink && root.nativeSink.lastCells !== ""
      && root.liveNativeRect.width > 0
    color: "transparent"
    anchors { top: true; left: true }
    margins { left: root.liveNativeRect.x; top: root.liveNativeRect.y }
    implicitWidth: Math.max(1, root.liveNativeRect.width)
    implicitHeight: Math.max(1, root.liveNativeRect.height)
    WlrLayershell.namespace: "omarchy-ambient-selector-live"
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
    exclusionMode: ExclusionMode.Ignore
    // Clicks go through to the carousel underneath.
    mask: Region {}
    // The native view draws the slice's stroke itself, along its slant.
    Item { id: livePreviewHost; anchors.fill: parent }
  }

  PanelWindow {
    id: panel
    visible: root.opened
    color: "transparent"

    anchors { top: true; bottom: true; left: true; right: true }

    WlrLayershell.namespace: "omarchy-ambient-selector"
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: root.opened && root.itemsLoaded ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None
    exclusionMode: ExclusionMode.Ignore

    Rectangle {
      anchors.fill: parent
      visible: root.opened && root.itemsLoaded
      color: root.scrim

      MouseArea {
        anchors.fill: parent
        onClicked: root.close(true)
        // The wheel scrolls the grid by rows and walks the carousel by items.
        property real wheelRest: 0
        onWheel: function(wheel) {
          wheelRest += wheel.angleDelta.y
          const steps = wheelRest > 0 ? Math.floor(wheelRest / 120) : Math.ceil(wheelRest / 120)
          if (steps === 0) return
          wheelRest -= steps * 120
          if (root.viewMode === "tiles") root.scrollBy(-steps)
          else root.moveItem(-steps, 0)
        }
      }
    }

    // keyboard capture: ImagePicker-style priority handling
    Item {
      id: keyHandler
      focus: true
      Keys.priority: Keys.BeforeItem
      Keys.onPressed: function(event) {
        // While the dialog asks, no key reaches the selector behind it.
        if (root.deleteConfirmOpen) { deleteConfirm.handleKey(event); event.accepted = true }
        else event.accepted = root.handleKey(event)
      }
    }

    // ------------------------------------------------------------ selector
    Item {
      id: stage
      anchors.fill: parent
      visible: root.opened && root.itemsLoaded

      // ---- top bar: what is being chosen, the filter, the view toggle
      Row {
        x: root.layout.gridLeft
        y: root.barY
        height: root.barH
        spacing: 12

        Text {
          anchors.verticalCenter: parent.verticalCenter
          text: root.themesMode ? "Themes" : (root.pickingScreensaver ? "Screensaver" : "Backgrounds")
          color: root.foreground
          font.family: Style.fontFamily
          font.pixelSize: Style.font.heading
          font.bold: true
          style: Text.Outline
          styleColor: Util.alpha(root.dimColor, 0.7)
        }
        Rectangle {
          anchors.verticalCenter: parent.verticalCenter
          visible: root.filterFocused || root.filterText !== ""
          width: filterLabel.implicitWidth + 24
          height: 26
          radius: 13
          color: Util.alpha(root.dimColor, 0.85)
          border.width: 1
          border.color: root.filterFocused ? root.selectedBorder : Util.alpha(root.foreground, 0.2)
          Text {
            id: filterLabel
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: "/ " + root.filterText + (root.filterFocused ? "▏" : "") + "   " + root.filterResult.total
            color: root.filterResult.total > 0 ? root.foreground : Util.alpha(root.foreground, 0.5)
            font.family: Style.fontFamily
            font.pixelSize: Style.font.body
          }
        }
      }

      Rectangle {
        id: viewToggle
        x: root.panelW - root.layout.gridLeft - width
        y: root.barY + (root.barH - height) / 2
        width: viewToggleLabel.implicitWidth + 28
        height: 30
        radius: 15
        color: Util.alpha(root.dimColor, viewToggleArea.containsMouse ? 1 : 0.85)
        border.width: 1
        border.color: Util.alpha(root.foreground, viewToggleArea.containsMouse ? 0.35 : 0.12)
        Text {
          id: viewToggleLabel
          anchors.centerIn: parent
          // The view a press turns to: nf-md-view_grid, nf-md-view_carousel.
          text: root.viewMode === "tiles" ? "\u{F056B}  Carousel" : "\u{F0570}  Tiles"
          color: root.foreground
          font.family: Style.fontFamily
          font.pixelSize: Style.font.body
        }
        MouseArea {
          id: viewToggleArea
          anchors.fill: parent
          hoverEnabled: true
          cursorShape: Qt.PointingHandCursor
          onClicked: root.toggleViewMode()
        }
      }

      // ---- category headers: stacked in the carousel, a tab strip over the grid
      Repeater {
        model: root.backgroundsMode ? root.categories : []

        delegate: Item {
          id: tab
          required property int index
          required property var modelData
          readonly property bool active: root.categoryIndex === index
          readonly property int matches: root.filterText ? (root.filterResult.counts[modelData.id] || 0) : modelData.count
          // Under the open category its band of slices pushes the rest down.
          property real carY: root.stackTop + index * (root.headerH + root.catSpacing) + (index > root.categoryIndex ? root.bandH : 0)
          Behavior on carY { NumberAnimation { duration: Style.duration(220); easing.type: Easing.OutCubic } }

          width: root.tabW
          height: root.headerH
          x: SelectorModel.lerp((root.panelW - width) / 2, root.tabsLeft + index * (root.tabW + root.tabGap), root.morph)
          y: SelectorModel.lerp(carY, root.barY + (root.barH - height) / 2, root.morph)
          opacity: active || matches > 0 ? 1 : 0.4

          Rectangle {
            anchors.fill: parent
            radius: height / 2
            opacity: Math.max(tab.active ? 0.92 : 0.72, root.morph)
            color: Util.alpha(tab.active ? root.selectedBorder : root.dimColor, tab.active ? 0.24 : 0.78)
            border.width: 1
            border.color: tab.active ? root.selectedBorder : Util.alpha(root.foreground, 0.16)
          }
          Row {
            anchors.centerIn: parent
            spacing: 7
            Text {
              anchors.verticalCenter: parent.verticalCenter
              text: tab.modelData.icon
              color: tab.active ? root.selectedBorder : Util.alpha(root.foreground, 0.6)
              font.family: Style.fontFamily
              font.pixelSize: Style.font.heading
              style: Text.Outline
              styleColor: Util.alpha(root.dimColor, 0.7)
            }
            Text {
              anchors.verticalCenter: parent.verticalCenter
              text: tab.modelData.label
              color: tab.active ? root.selectedBorder : Util.alpha(root.foreground, 0.6)
              font.family: Style.fontFamily
              font.pixelSize: tab.active ? Style.font.heading : Style.font.title
              font.bold: tab.active
              style: Text.Outline
              styleColor: Util.alpha(root.dimColor, 0.7)
              Behavior on color { ColorAnimation { duration: Style.duration(200) } }
            }
            Text {
              anchors.verticalCenter: parent.verticalCenter
              text: tab.matches
              color: Util.alpha(root.foreground, root.filterText && tab.matches > 0 ? 0.9 : 0.45)
              font.family: Style.fontFamily
              font.pixelSize: Style.font.caption
            }
          }
          MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: root.switchCategory(tab.index)
          }
        }
      }

      // ---- the cards: one delegate per item in the window, in both views.
      // They live in the grid's viewport, which cuts them at its edges whenever
      // the grid is in play: a scrolled tile never reaches the bar above. The
      // cut is a scissor rectangle, not a layer. The carousel's band lies
      // inside this viewport, so a morph crosses it uncut.
      Item {
        id: cardsView
        y: root.layout.viewportTop
        width: parent.width
        height: root.layout.viewportH
        clip: root.morph > 0

        Repeater {
          id: cards
          model: windowModel

          delegate: Item {
            id: card
            required property int key
            required property int itemIndex
            required property int pos
            required property int rel

            readonly property var itemData: root.itemAt(root.itemsRev, itemIndex)
            readonly property bool selected: itemIndex === root.selectedIndex
            readonly property bool applied: !!itemData && (itemData.active === true || itemIndex === root.appliedIndex)

            // The slice glides to its new place when the selection moves.
            property real relAnim: rel
            Behavior on relAnim {
              enabled: root.viewMode === "carousel" && !root.morphing
              NumberAnimation { duration: Style.duration(180); easing.type: Easing.OutCubic }
            }
            // 1 on the selected slice, 0 on its neighbors, between while it moves.
            readonly property real hero: Math.max(0, 1 - Math.abs(relAnim))
            readonly property var carR: SelectorModel.carouselRectAt(relAnim, root.carGeo)
            readonly property var gridR: SelectorModel.gridRect(pos, root.layout)
            readonly property real carY: root.carouselTop + carR.y
            readonly property real gridY: root.layout.viewportTop + gridR.y - root.scrollY
            readonly property real m: root.morph
            // A slice past the carousel's reach exists only for the grid, and a
            // tile fades as it leaves the grid's viewport, which cuts the rest.
            readonly property real carShown: Math.max(0, Math.min(1, root.carouselRadius + 1 - Math.abs(relAnim)))
            readonly property real gridShown: SelectorModel.gridShown(gridY, gridR.height, root.layout)

            x: m >= 1 ? gridR.x : m <= 0 ? Math.round(carR.x) : carR.x + (gridR.x - carR.x) * m
            // carY and gridY are the stage's; the card sits in the viewport.
            y: (m >= 1 ? Math.round(gridY) : m <= 0 ? Math.round(carY) : carY + (gridY - carY) * m) - cardsView.y
            width: m >= 1 ? gridR.width : m <= 0 ? Math.round(carR.width) : carR.width + (gridR.width - carR.width) * m
            height: m >= 1 ? gridR.height : m <= 0 ? Math.round(carR.height) : carR.height + (gridR.height - carR.height) * m
            z: m >= 1 ? (selected ? 1 : 0) : (selected ? 100 : 50 - Math.min(Math.abs(rel), 40))
            opacity: (carShown + (gridShown - carShown) * m) * root.bandOpen
            visible: opacity > 0

            MorphCard {
              id: face
              anchors.fill: parent
              source: card.itemData ? root.fileUrl(card.itemData.preview) : ""
              // The selected slice shows its picture at the hero's size, once
              // the carousel has settled: its decode and fade never share a
              // frame with the morph. A theme's thumbnail keeps the full one.
              heroSource: card.selected && card.itemData && root.viewMode === "carousel" && !root.morphing
                ? root.fileUrl(card.itemData.full || card.itemData.preview) : ""
              // Qt Image.sourceSize is in physical pixels: scale by DPR on HiDPI/Retina
              // panels (e.g. 2x on M2 Pro) while keeping 1x on <=2.5 GiB machines.
              readonly property real cardDpr: root.memTotalKb > 0 && root.memTotalKb <= SelectorModel.LOW_MEMORY_KB
                ? 1 : Math.min(2, Math.max(1, Screen.devicePixelRatio))
              thumbWidth: Math.round(root.layout.tileW * cardDpr)
              thumbHeight: Math.round(root.layout.tileH * cardDpr)
              heroWidth: Math.round(root.expandedWidth * cardDpr)
              heroHeight: Math.round(root.expandedHeight * cardDpr)
              skew: root.skewOffset * (1 - card.m)
              radius: 10 * card.m
              borderWidth: card.selected ? 3 : 1
              borderColor: card.selected ? root.selectedBorder : root.unselectedBorder
              dimColor: Util.alpha(root.dimColor, 0.42 * (1 - card.hero) * (1 - card.m))
              fallbackColor: card.itemData && card.itemData.bg ? card.itemData.bg : Util.alpha(root.dimColor, 1)
              dpr: Screen.devicePixelRatio
            }

            // An item without a picture shows what it is.
            Text {
              anchors.centerIn: parent
              visible: !!card.itemData && !card.itemData.preview
              text: !card.itemData ? "" : card.itemData.kind === "audio" ? "♪"
                : (SelectorModel.CATEGORY_META[card.itemData.category] || { icon: "\u{F03D8}" }).icon
              color: Util.alpha(root.foreground, 0.75)
              font.family: Style.fontFamily
              font.pixelSize: Style.font.display
            }

            // Active Background / Screensaver badges on the card (top-right inside skew).
            readonly property bool isBg: root.backgroundsMode && SelectorModel.matchesChoice(card.itemData, root.activeBgChoice)
            readonly property bool isSs: root.backgroundsMode && SelectorModel.matchesChoice(card.itemData, root.activeSsChoice)
            Row {
              visible: (card.isBg || card.isSs) && opacity > 0
              opacity: Math.max(card.hero * (1 - card.m), card.m)
              anchors.top: parent.top
              anchors.topMargin: 10
              anchors.right: parent.right
              anchors.rightMargin: 10 + Math.round(Math.abs(face.skew) * 0.25)
              spacing: 6
              z: 10
              Rectangle {
                visible: card.isBg
                width: bgBadgeTxt.implicitWidth + 14
                height: 20
                radius: 10
                color: Util.alpha(root.dimColor, 0.9)
                border.width: 1
                border.color: root.selectedBorder
                Text {
                  id: bgBadgeTxt
                  anchors.centerIn: parent
                  text: "Background"
                  color: root.selectedBorder
                  font.family: Style.fontFamily
                  font.pixelSize: Math.max(10, Style.font.body - 2)
                  font.weight: Font.DemiBold
                }
              }
              Rectangle {
                visible: card.isSs
                width: ssBadgeTxt.implicitWidth + 14
                height: 20
                radius: 10
                color: Util.alpha(root.dimColor, 0.9)
                border.width: 1
                border.color: Util.alpha(root.foreground, 0.85)
                Text {
                  id: ssBadgeTxt
                  anchors.centerIn: parent
                  text: "Screensaver"
                  color: root.foreground
                  font.family: Style.fontFamily
                  font.pixelSize: Math.max(10, Style.font.body - 2)
                  font.weight: Font.DemiBold
                }
              }
            }

            // A theme's palette, from its colors.toml: the accent as a capsule,
            // the text color, then its chromatic colors, on its own background.
            Rectangle {
              id: swatchStrip
              visible: !!card.itemData && card.itemData.kind === "theme" && !!card.itemData.accent && opacity > 0
              opacity: Math.max(card.hero * (1 - card.m), card.m)
              anchors.bottom: parent.bottom
              anchors.bottomMargin: 10
              x: 10 + face.skew * 32 / Math.max(1, card.height)
              width: swatches.implicitWidth + 16
              height: 22
              radius: 11
              color: card.itemData && card.itemData.bg ? card.itemData.bg : root.dimColor
              border.width: 1
              border.color: Util.alpha(card.itemData && card.itemData.fg ? card.itemData.fg : root.foreground, 0.25)
              Row {
                id: swatches
                anchors.centerIn: parent
                spacing: 5
                Rectangle {
                  width: 26; height: 10; radius: 5
                  color: card.itemData && card.itemData.accent ? card.itemData.accent : "transparent"
                }
                Rectangle {
                  width: 10; height: 10; radius: 5
                  color: card.itemData && card.itemData.fg ? card.itemData.fg : "transparent"
                }
                Repeater {
                  model: card.itemData && card.itemData.swatches ? card.itemData.swatches : []
                  delegate: Rectangle {
                    required property var modelData
                    width: 10; height: 10; radius: 5
                    color: modelData
                  }
                }
              }
            }

            // The tile's name, in a dark pill under it so underlying window text never bleeds through.
            Rectangle {
              visible: card.m > 0 && !!card.itemData && tileName.text !== ""
              opacity: card.m
              y: parent.height + 4
              anchors.horizontalCenter: parent.horizontalCenter
              width: Math.min(parent.width, tileName.implicitWidth + 18)
              height: 22
              radius: 11
              color: Util.alpha(root.dimColor, card.selected ? 0.92 : 0.82)
              border.width: 1
              border.color: card.selected ? Util.alpha(root.selectedBorder, 0.85) : Util.alpha(root.foreground, 0.16)
              Text {
                id: tileName
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 14)
                textFormat: Text.PlainText
                text: card.itemData ? (card.applied ? "● " : "") + card.itemData.name : ""
                color: card.selected || card.applied ? root.selectedBorder : root.foreground
                font.family: Style.fontFamily
                font.pixelSize: Style.font.body
                font.weight: card.selected ? Font.DemiBold : Font.Normal
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
              }
            }

            MouseArea {
              anchors.fill: parent
              cursorShape: Qt.PointingHandCursor
              onClicked: card.selected ? root.applyCurrent() : root.select(card.itemIndex)
            }
          }
        }
      }

      // ---- pointer scrubbing: moving along the band walks the carousel
      MouseArea {
        x: 0
        y: root.carouselTop
        width: parent.width
        height: root.expandedHeight
        z: 200
        enabled: root.viewMode === "carousel" && !root.morphing && !root.catSwapping && !root.deleteConfirmOpen
        acceptedButtons: Qt.NoButton
        hoverEnabled: true
        onExited: { root.scrubAnchor = null; root.scrubSeen = false }
        onPositionChanged: function(mouse) {
          // Ignore involuntary pointer jitter right after open / before active item settles.
          if (!root.currentResolved || (Date.now() - root.openedAt) < 200) {
            root.scrubSeen = true
            root.scrubStartX = mouse.x
            root.scrubAnchor = null
            return
          }
          // The first position is where the panel opened under a still
          // pointer; scrubbing starts once the pointer has really moved.
          if (!root.scrubSeen) { root.scrubSeen = true; root.scrubStartX = mouse.x; return }
          if (root.visibleCount < 2) return
          if (!root.scrubAnchor) {
            if (Math.abs(mouse.x - root.scrubStartX) < 8) return
            root.scrubAnchor = SelectorModel.createScrubAnchor(root.visibleCount, root.selectedPos, mouse.x, width)
            return
          }
          const pos = SelectorModel.scrubPosition(root.visibleCount, root.selectedPos, root.scrubAnchor, mouse.x)
          if (pos !== root.selectedPos) {
            root.userNavigated = true
            root.selectPos(pos)
          }
        }
      }

      // ---- LIVE ascii/audio effect over the selected slice: it exists only
      // while the director wants it, so nothing else holds an fxTick handler
      // or a fallback Canvas.
      Loader {
        id: fxLiveLoader
        active: root.cellsPreview && root.nativeSettled
        x: root.previewRect.x
        y: root.previewRect.y
        width: root.previewRect.width
        height: root.previewRect.height
        z: 150
        sourceComponent: Item {
          id: fxLive
          anchors.fill: parent

          // A level names the columns for the carousel hero; scale proportionally
          // for tiles so ASCII glyphs stay the same legible size in both views.
          readonly property var fxLevel: root.previewLevels[root.previewLevel]
          readonly property real fxDpr: Screen.devicePixelRatio
          readonly property int fxTargetCols: Math.max(48, Math.round(fxLevel.cols * root.previewRect.width / Math.max(1, root.expandedWidth)))
          readonly property var fxGrid: PreviewGrid.cover(root.previewRect.width, root.previewRect.height, fxTargetCols, fxDpr)
          readonly property int fxCols: fxGrid.cols
          readonly property int fxRows: fxGrid.rows
          readonly property string fxSession: fxCols + "x" + fxRows + "@" + fxLevel.fps
          property bool subbed: false
          property string subbedFx: ""
          property string lastCells: ""
          property double lastFrameAt: 0
          property string fxName: (root.selectedItem && root.selectedItem.path) || ""

          onFxNameChanged: {
            if (subbed && subbedFx) { root.fxUnsub(subbedFx); subbed = false; subbedFx = "" }
            lastCells = ""
            fxSync()
          }
          onFxSessionChanged: {
            if (subbed && subbedFx) { root.fxUnsub(subbedFx); subbed = false; subbedFx = "" }
            lastCells = ""
            fxSync()
          }

          property var nativeView: null
          property string _nativeMetricsKey: ""
          function loadNativeView() {
            if (nativeView || root.nativePreviewUnavailable) return
            nativeView = root.sharedNativeView()
            _nativeMetricsKey = ""
            if (nativeView) root.nativeSink = fxLive
          }
          function frameTaken() {
            lastFrameAt = Date.now()
            lastCells = "native"
            prepareNative()
          }
          function takeLine(line) {
            lastFrameAt = Date.now()
            lastCells = "native"
            prepareNative()
            nativeView.setFrameLine(line)
          }
          function prepareNative() {
            var origin = fxLive.mapToItem(null, 0, 0)
            var rx = Math.round(origin.x), ry = Math.round(origin.y)
            var rw = Math.round(width), rh = Math.round(height)
            if (rx !== root.liveNativeRect.x || ry !== root.liveNativeRect.y
                || rw !== root.liveNativeRect.width || rh !== root.liveNativeRect.height)
              root.liveNativeRect = Qt.rect(rx, ry, rw, rh)
            var dpr = fxLive.fxDpr
            if (root.activePreviewCanvas !== nativeView)
              root.activePreviewCanvas = nativeView
            var key = rx + "," + ry + "," + rw + "," + rh + "," + fxCols + "," + fxRows + "," + dpr
            if (key !== _nativeMetricsKey) {
              _nativeMetricsKey = key
              var grid = PreviewGrid.metrics(rw, rh, fxCols, fxRows, dpr, rx, ry)
              if (root.pixelGrid.cw !== grid.pixelWidth || root.pixelGrid.ch !== grid.pixelHeight || root.pixelGrid.dpr !== dpr)
                root.pixelGrid = {cw:grid.pixelWidth,ch:grid.pixelHeight,dpr:dpr,cols:fxCols,rows:fxRows}
              nativeView.metrics = grid
            }
            var alpha = root.cellAlpha(fxName)
            if (nativeView.cellOpacity !== alpha)
              nativeView.cellOpacity = alpha
          }
          function showNative(cells) {
            prepareNative()
            nativeView.cells = cells
          }

          function fxSync() {
            loadNativeView()
            if (root.fxDaemonUp && fxName) {
              if (!subbed) {
                root.fxSub(fxName, fxCols, fxRows, fxLevel.fps, !!nativeView)
                subbed = true
                subbedFx = fxName
              }
            } else if (subbed && subbedFx) {
              root.fxUnsub(subbedFx)
              subbed = false
              subbedFx = ""
            }
          }

          Component.onCompleted: {
            root.fxVisCount += 1
            fxSync()
          }
          Component.onDestruction: {
            root.fxVisCount -= 1
            if (root.nativeSink === fxLive) root.nativeSink = null
            if (subbed && subbedFx) root.fxUnsub(subbedFx)
          }

          Connections {
            target: root
            function onFxDaemonUpChanged() {
              fxLive.fxSync()
            }
            function onFxTickChanged() {
              // watchdog: a live view that stopped receiving frames lost its
              // daemon session — re-subscribe
              if (fxLive.subbed && Date.now() - fxLive.lastFrameAt > 2000) {
                root.fxUnsub(fxLive.subbedFx)
                fxLive.subbed = false
                fxLive.subbedFx = ""
                fxLive.fxSync()
              } else {
                fxLive.fxSync()
              }
            }
            function onPreviewRectChanged() {
              if (fxLive.nativeView && fxLive.lastCells) Qt.callLater(fxLive.prepareNative)
            }
            function onFxCellsChanged() {
              var d = root.fxCells[fxLive.fxName]
              if (d === fxLive.lastCells) return
              fxLive.lastCells = d || ""
              fxLive.lastFrameAt = Date.now()
              if (fxLive.nativeView) fxLive.showNative(fxLive.lastCells)
              else if (fxCanvasLoader.item) fxCanvasLoader.item.requestPaint()
            }
          }

          Loader {
            id: fxCanvasLoader
            active: root.nativePreviewUnavailable
            anchors.fill: parent
            sourceComponent: Canvas {
              id: fxCanvas
              smooth: false
              antialiasing: false
              property real previewDpr: Screen.devicePixelRatio
              anchors.fill: parent
              visible: fxLive.lastCells !== ""
              Component.onCompleted: if (fxLive.lastCells) requestPaint()
              onPaint: {
                root.paintWindow += 1
                var ctx = getContext("2d")
                ctx.reset()
                // Cut to the card's slant (0 in tiles): the canvas sits over the card.
                var k = Math.abs(root.previewSkew), right = root.previewSkew >= 0
                ctx.beginPath()
                ctx.moveTo(right ? k : 0, 0)
                ctx.lineTo(right ? width : width - k, 0)
                ctx.lineTo(right ? width - k : width, height)
                ctx.lineTo(right ? 0 : k, height)
                ctx.closePath()
                ctx.clip()
                ctx.fillStyle = "#07070d"
                ctx.fillRect(0, 0, width, height)
                var data = fxLive.lastCells
                if (!data) return
                var paintBegan = Date.now()
                var cols = fxLive.fxCols, rows = fxLive.fxRows
                // draw the grid slightly smaller than the box (same
                // cell count, more breathing room around the band).
                // Keep it close to 1.0: glyph size derives from the
                // cell size, so aggressive scaling kills legibility.
                var origin=fxCanvas.mapToItem(null,0,0)
                var grid=PreviewGrid.metrics(width,height,cols,rows,previewDpr,origin.x,origin.y)
                var cw=grid.cw,chh=grid.ch,x0=grid.x,y0=grid.y
                root.activePreviewCanvas=fxCanvas
                if(root.pixelGrid.cw!==grid.pixelWidth || root.pixelGrid.ch!==grid.pixelHeight || root.pixelGrid.dpr!==previewDpr)
                  root.pixelGrid={cw:grid.pixelWidth,ch:grid.pixelHeight,dpr:previewDpr,cols:cols,rows:rows}
                ctx.imageSmoothingEnabled=false
                ctx.font="bold "+grid.font+"px monospace"
                ctx.textBaseline = "alphabetic"
                ctx.globalAlpha=root.cellAlpha(fxLive.fxName)
                var cells = data.split(";"), style = ""
                for (var i = 0; i < cells.length; i++) {
                  var p = cells[i].split(",")
                  if (p.length < 4) continue
                  if (p[3] !== style) ctx.fillStyle = style = p[3]
                  // Bars are most of a neon scene: a rectangle costs far less than a glyph.
                  if(p[2]==="█")ctx.fillRect(x0+parseInt(p[0])*cw,y0+parseInt(p[1])*chh,cw,chh)
                  else if(p[2]==="▬")ctx.fillRect(x0+parseInt(p[0])*cw,y0+(parseInt(p[1])+0.36)*chh,cw,chh*0.28)
                  else if(p[2]==="▌")ctx.fillRect(x0+parseInt(p[0])*cw,y0+parseInt(p[1])*chh,cw*0.5,chh)
                  else if(p[2]==="▪")ctx.fillRect(x0+(parseInt(p[0])+0.3)*cw,y0+(parseInt(p[1])+0.38)*chh,cw*0.4,chh*0.24)
                  else ctx.fillText(p[2], x0 + parseInt(p[0]) * cw, y0 + (parseInt(p[1]) + 0.82) * chh)
                }
                root.notePreviewPaint(Date.now() - paintBegan)
              }
            }
          }
        }
      }

      // ---- selected item name + live Background/Screensaver badges under the hero:
      // visible even when a live preview window covers the center slice.
      Row {
        id: heroCaptionRow
        visible: root.showLabels && opacity > 0 && heroLabel.text !== ""
        opacity: (1 - root.morph) * root.bandOpen
        x: Math.round(root.heroRect.x + (root.expandedWidth - width) / 2)
        y: root.carouselTop + root.expandedHeight + 4
        spacing: 8

        Rectangle {
          width: Math.min(root.expandedWidth - 40, heroLabel.implicitWidth + 24)
          height: 26
          radius: 13
          color: Util.alpha(root.dimColor, 0.86)
          border.width: 1
          border.color: Util.alpha(root.foreground, 0.16)
          Text {
            id: heroLabel
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - 18)
            textFormat: Text.PlainText
            text: root.visibleCount === 0 ? "" : root.selectedItem ? root.selectedItem.name : ""
            color: root.foreground
            font.family: Style.fontFamily
            font.pixelSize: Style.font.heading
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
          }
        }
        Rectangle {
          visible: root.backgroundsMode && SelectorModel.matchesChoice(root.selectedItem, root.activeBgChoice)
          width: heroBgTag.implicitWidth + 16
          height: 26
          radius: 13
          color: Util.alpha(root.dimColor, 0.92)
          border.width: 1.5
          border.color: root.selectedBorder
          Text {
            id: heroBgTag
            anchors.centerIn: parent
            text: "Background"
            color: root.selectedBorder
            font.family: Style.fontFamily
            font.pixelSize: Style.font.body
            font.weight: Font.DemiBold
          }
        }
        Rectangle {
          visible: root.backgroundsMode && SelectorModel.matchesChoice(root.selectedItem, root.activeSsChoice)
          width: heroSsTag.implicitWidth + 16
          height: 26
          radius: 13
          color: Util.alpha(root.dimColor, 0.92)
          border.width: 1.5
          border.color: Util.alpha(root.foreground, 0.85)
          Text {
            id: heroSsTag
            anchors.centerIn: parent
            text: "Screensaver"
            color: root.foreground
            font.family: Style.fontFamily
            font.pixelSize: Style.font.body
            font.weight: Font.DemiBold
          }
        }
      }

      // ---- nothing to show
      Text {
        anchors.centerIn: parent
        visible: root.visibleCount === 0
        text: root.filterText ? "No matches" : (root.themesMode ? "No themes found" : "No backgrounds found")
        color: Util.alpha(root.foreground, 0.7)
        style: Text.Outline
        styleColor: Util.alpha(root.dimColor, 0.7)
        font.family: Style.fontFamily
        font.pixelSize: Style.font.heading
      }

      // ---- thin scroll indicator at the grid's right edge
      Rectangle {
        visible: root.scrollThumb.visible && opacity > 0
        opacity: root.morph
        x: root.panelW - Math.round(root.layout.gridLeft / 2)
        y: root.layout.viewportTop + root.scrollThumb.y
        width: 3
        height: root.scrollThumb.height
        radius: 1.5
        color: Util.alpha(root.foreground, 0.45)
      }
    }

    Text {
      visible: hintsBar.visible && root.newer !== ""
      anchors { horizontalCenter: parent.horizontalCenter; bottom: hintsBar.top; bottomMargin: 8 }
      text: "omarchy-ambient " + root.newer + " is out: omarchy-ambient update"
      color: Util.alpha(root.foreground, 0.7)
      style: Text.Outline
      styleColor: Util.alpha(root.dimColor, 0.7)
      font.family: Style.fontFamily
      font.pixelSize: Style.font.body
    }

    // ---------------------------------------------------------- hints bar
    Rectangle {
      id: hintsBar
      visible: root.opened && root.itemsLoaded
      anchors {
        horizontalCenter: parent.horizontalCenter
        bottom: parent.bottom; bottomMargin: 40
      }
      width: hintsRow.width + 36
      height: hintsRow.height + 18
      radius: 18
      clip: true
      color: Util.alpha(root.dimColor, 0.85)
      border.width: 1
      border.color: Util.alpha(root.foreground, 0.12)

      // One line, or more where they do not fit in one.
      Flow {
        id: hintsRow
        readonly property real oneLine: {
          let w = -spacing
          for (let i = 0; i < hintsList.count; i++) w += (hintsList.itemAt(i)?.implicitWidth ?? 0) + spacing
          return Math.ceil(w) + 1
        }
        anchors.centerIn: parent
        width: Math.min(root.panelW - 68, oneLine)
        spacing: root.panelW < 1400 ? 12 : 18

        Repeater {
          id: hintsList
          model: root.hints
          delegate: Text {
            required property var modelData
            text: modelData.text
            color: modelData.color
            font.bold: modelData.bold === true
            font.pixelSize: Style.font.body
            font.family: Style.fontFamily
          }
        }
      }
    }

    // ----------------------------------------------------- delete a theme
    ConfirmDialog {
      id: deleteConfirm
      anchors.fill: parent
      opened: root.deleteConfirmOpen
      z: 10
      message: "Delete the theme “" + root.pendingDeleteName + "”?"
      confirmText: "Delete"
      background: root.dimColor
      foreground: root.foreground
      onCanceled: root.cancelDelete()
      onConfirmed: root.confirmDelete()
    }
  }
}
