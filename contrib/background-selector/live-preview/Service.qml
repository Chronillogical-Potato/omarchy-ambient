import QtQuick
import Quickshell
import Quickshell.Io

Item {
 id: root
 readonly property string pluginDir: Qt.resolvedUrl(".").toString().replace(/^file:\/\//, "").replace(/\/$/, "")
 property bool pendingOpen: false
 // What the pending open asks for: "" keeps the selector's own default.
 property string pendingMode: ""
 property bool pendingScreensaver: false
 property string pendingTab: ""
 property bool pendingForceOpen: false
 property string pendingSelectId: ""
 property bool pendingExplicitTarget: false
 property var pendingTestCmd: null
 property var returnAfterTest: null

 // All that stays in memory while the selector is unloaded: the two lists as
 // text (a few KiB each) and where the last one stood, so the next open draws
 // at once and only then asks the selector for anything newer. A list too
 // long to be worth holding is read again from its snapshot on disk.
 readonly property int cacheLimit: 65536
 property string cachedBgTsv: ""
 property string cachedThemeTsv: ""
 property string cachedTab: ""
 property string cachedChoice: ""
 property string cachedSsTab: ""
 property string cachedSsChoice: ""

 function keepCaches() {
  var s = switcherLoader.item
  if (!s) return
  if (s.bgTsv && !s.pickingScreensaver) root.cachedBgTsv = s.bgTsv.length <= root.cacheLimit ? s.bgTsv : ""
  if (s.themeTsv) root.cachedThemeTsv = s.themeTsv.length <= root.cacheLimit ? s.themeTsv : ""
  if (s.activeBgTab) root.cachedTab = s.activeBgTab
  else if (!s.pickingScreensaver && s.currentTab) root.cachedTab = s.currentTab
  if (s.activeBgChoice) root.cachedChoice = s.activeBgChoice
  else if (!s.pickingScreensaver && s.originalPath) root.cachedChoice = s.originalPath
  if (s.activeSsTab) root.cachedSsTab = s.activeSsTab
  else if (s.pickingScreensaver && s.currentTab) root.cachedSsTab = s.currentTab
  if (s.activeSsChoice) root.cachedSsChoice = s.activeSsChoice
  else if (s.pickingScreensaver && s.originalPath) root.cachedSsChoice = s.originalPath
 }

 // Keep the switcher unloaded while closed (99.9% of the session) so zero
 // PanelWindows, FolderListModel watches, or preview textures stay resident
 // in Quickshell.
 Loader {
  id: switcherLoader
  active: false
  onLoaded: {
   if (root.pendingOpen) {
    root.pendingOpen = false
    var force = root.pendingForceOpen
    var selId = root.pendingSelectId
    var explicitTarget = root.pendingExplicitTarget
    root.pendingForceOpen = false
    root.pendingSelectId = ""
    root.pendingExplicitTarget = false
    if (force) {
     item.openMode(root.pendingMode, root.pendingScreensaver, root.pendingTab, selId, explicitTarget)
    } else {
     item.toggleMode(root.pendingMode, root.pendingScreensaver, root.pendingTab, selId, explicitTarget)
    }
   }
  }
 }

 Connections {
  target: switcherLoader.item
  ignoreUnknownSignals: true
  function onOpenedChanged() {
   if (!switcherLoader.item) return
   if (switcherLoader.item.opened) unloadTimer.stop()
   else { root.keepCaches(); unloadTimer.restart() }
  }
  function onBgTsvChanged() { root.keepCaches() }
  function onThemeTsvChanged() { root.keepCaches() }
  function onRunTest(cmd, returnTab, returnId, returnScreensaver) {
   root.startTest(cmd, returnTab, returnId, returnScreensaver)
  }
 }

 function startTest(cmd, returnTab, returnId, returnScreensaver) {
  if (!cmd || cmd.length === 0 || testProc.running) return
  testReturnTimer.stop()
  root.pendingTestCmd = cmd
  root.returnAfterTest = {
   screensaver: !!returnScreensaver,
   tab: String(returnTab || ""),
   itemId: String(returnId || "")
  }
  testStartTimer.restart()
 }

 Timer {
  id: testStartTimer
  interval: 80
  repeat: false
  onTriggered: {
   if (!root.pendingTestCmd) return
   testProc.command = root.pendingTestCmd
   root.pendingTestCmd = null
   testProc.running = true
  }
 }

 Process {
  id: testProc
  onExited: {
   if (root.returnAfterTest) testReturnTimer.restart()
  }
  onRunningChanged: {
   if (!running && root.returnAfterTest && !testReturnTimer.running) {
    testReturnTimer.restart()
   }
  }
 }

 Timer {
  id: testReturnTimer
  interval: 120
  repeat: false
  onTriggered: {
   var st = root.returnAfterTest
   root.returnAfterTest = null
   if (!st) return
   root.toggleSelector("backgrounds", st.screensaver, st.tab, true, st.itemId, true)
  }
 }

 Timer {
  id: unloadTimer
  interval: 400
  repeat: false
  onTriggered: {
   if (switcherLoader.item && !switcherLoader.item.opened && !root.pendingOpen) {
    root.keepCaches()
    switcherLoader.active = false
   }
  }
 }

 // Restore the last live background on a new session once the shell has drawn
 // its first frame. Idempotent: a no-op if a live background is already active
 // or if the user stopped it / switched back to a static wallpaper.
 Process { id: restoreProc; command: [root.pluginDir + "/bin/select", "--restore"] }
 Timer { interval: 1500; running: true; repeat: false; onTriggered: restoreProc.running = true }

 // mode is "backgrounds", "themes" or "" (whatever the selector opens on).
 // Asked for the mode that is open, it closes; for the other, it switches.
 // When forceOpen is true (from Omarchy menu or test return), always opens/focuses mode+tab.
 function toggleSelector(mode, screensaver, tab, forceOpen, selectId, explicitTarget) {
  tab = String(tab || "")
  forceOpen = !!forceOpen
  selectId = String(selectId || "")
  explicitTarget = !!explicitTarget
  testStartTimer.stop()
  root.pendingTestCmd = null
  testReturnTimer.stop()
  if (!testProc.running) root.returnAfterTest = null
  unloadTimer.stop()
  if (!switcherLoader.active) {
   root.pendingOpen = true
   root.pendingMode = mode
   root.pendingScreensaver = screensaver
   root.pendingTab = tab
   root.pendingForceOpen = forceOpen
   root.pendingSelectId = selectId
   root.pendingExplicitTarget = explicitTarget
   switcherLoader.setSource(Qt.resolvedUrl("BackgroundSwitcher.qml"), {
    pluginDir: root.pluginDir,
    ipcTarget: "avillagran.ambient-selector",
    cachedBgTsv: root.cachedBgTsv,
    cachedThemeTsv: root.cachedThemeTsv,
    cachedTab: root.cachedTab,
    cachedChoice: root.cachedChoice,
    cachedSsTab: root.cachedSsTab,
    cachedSsChoice: root.cachedSsChoice
   })
   switcherLoader.active = true
   if (switcherLoader.status === Loader.Ready && switcherLoader.item && root.pendingOpen) {
    root.pendingOpen = false
    root.pendingForceOpen = false
    root.pendingSelectId = ""
    root.pendingExplicitTarget = false
    if (forceOpen) switcherLoader.item.openMode(mode, screensaver, tab, selectId, explicitTarget)
    else switcherLoader.item.toggleMode(mode, screensaver, tab, selectId, explicitTarget)
   }
  } else if (switcherLoader.status === Loader.Ready && switcherLoader.item) {
   if (forceOpen) switcherLoader.item.openMode(mode, screensaver, tab, selectId, explicitTarget)
   else switcherLoader.item.toggleMode(mode, screensaver, tab, selectId, explicitTarget)
  } else if (root.pendingOpen && (root.pendingMode !== mode || root.pendingTab !== tab || root.pendingSelectId !== selectId || root.pendingExplicitTarget !== explicitTarget || forceOpen)) {
   root.pendingMode = mode
   root.pendingScreensaver = screensaver
   root.pendingTab = tab
   root.pendingForceOpen = forceOpen
   root.pendingSelectId = selectId
   root.pendingExplicitTarget = explicitTarget
  } else {
   root.pendingOpen = !root.pendingOpen
  }
 }

 IpcHandler {
  target: "avillagran.ambient-selector"
  function toggle(): void { root.toggleSelector("", false, "", false, "", false) }
  function toggleBackgrounds(): void { root.toggleSelector("backgrounds", false, "", false, "", true) }
  function toggleThemes(): void { root.toggleSelector("themes", false, "", false, "", true) }
  function toggleScreensaver(): void { root.toggleSelector("backgrounds", true, "", false, "", true) }
  function openBackgrounds(tab: string): void { root.toggleSelector("backgrounds", false, tab || "", true, "", true) }
  function openScreensaver(tab: string): void { root.toggleSelector("backgrounds", true, tab || "", true, "", true) }
  function toggleViewMode(): void {
   var s = switcherLoader.item
   if (s && s.opened) s.toggleViewMode()
  }
  function select(effect: string): void {
   var s = switcherLoader.item
   if (!s) return
   for (var i = 0; i < s.currentItems.length; i++) {
    if (s.currentItems[i].path === effect) { s.select(i); return }
   }
  }
  function savePreview(path: string): bool {
   var s = switcherLoader.item
   return s && s.activePreviewCanvas ? s.activePreviewCanvas.save(path) : false
  }
  function close(): void {
   root.pendingOpen = false
   testStartTimer.stop()
   root.pendingTestCmd = null
   testReturnTimer.stop()
   root.returnAfterTest = null
   if (switcherLoader.item) switcherLoader.item.close(true)
  }
  // Each release loads from its own v<version> directory: the installer asks
  // this to know the running shell picked the new one up.
  function version(): string { return root.pluginDir.split("/").pop().replace(/^v/, "") }
  function state(): string {
   var s = switcherLoader.item
   if (!s) {
    return JSON.stringify({
     opened: false, items: 0, selected: undefined, frames: 0,
     receivedFps: 0, paintFps: 0, previewLevel: 1, resolutionSteps: 0,
     fpsCounter: false, fpsLimit: 0, pickingScreensaver: false, previewCpu: -1,
     nativePreview: false, previewPaintMs: 0, pixelGrid: {}, daemon: false, error: "",
     selectorMode: "", viewMode: "", morph: 0, categoryIndex: 0, categories: []
    })
   }
   return JSON.stringify({
    opened: s.opened, items: s.currentItems.length, selected: s.currentItems[s.selectedIndex],
    frames: s.fxFramesRcvd, receivedFps: s.receivedFps, paintFps: s.paintFps,
    previewLevel: s.previewLevel, resolutionSteps: s.resolutionSteps,
    fpsCounter: s.fpsCounter, fpsLimit: s.fpsLimit, pickingScreensaver: s.pickingScreensaver,
    previewCpu: s.previewCpu, nativePreview: !!(s.activePreviewCanvas && s.activePreviewCanvas.cellOpacity !== undefined),
    previewPaintMs: s.previewPaintMs, pixelGrid: s.pixelGrid, daemon: s.fxDaemonUp, error: s.fxLastErr,
    selectorMode: s.selectorMode, viewMode: s.viewMode, morph: s.morph, categoryIndex: s.categoryIndex,
    categories: s.categories.map(function(category) { return { id: category.id, count: category.count } })
   })
  }
 }
}
