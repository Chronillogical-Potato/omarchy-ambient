import QtQuick
import Quickshell
import Quickshell.Io

Item {
 id: root
 readonly property string pluginDir: Qt.resolvedUrl(".").toString().replace(/^file:\/\//, "").replace(/\/$/, "")
 property bool pendingOpen: false

 // Keep the switcher unloaded while closed (99.9% of the session) so zero
 // PanelWindows, QtMultimedia pipelines, FolderListModel watches, or GPU
 // preview textures stay resident in Quickshell.
 Loader {
  id: switcherLoader
  active: false
  onLoaded: {
   if (root.pendingOpen) {
    root.pendingOpen = false
    item.toggle()
   }
  }
 }

 Connections {
  target: switcherLoader.item
  ignoreUnknownSignals: true
  function onOpenedChanged() {
   if (!switcherLoader.item) return
   if (switcherLoader.item.opened) unloadTimer.stop()
   else unloadTimer.restart()
  }
 }

 Timer {
  id: unloadTimer
  interval: 400
  repeat: false
  onTriggered: {
   if (switcherLoader.item && !switcherLoader.item.opened && !root.pendingOpen)
    switcherLoader.active = false
  }
 }

 // Restore the last live background on a new session once the shell has drawn
 // its first frame. Idempotent: a no-op if a live background is already active
 // or if the user stopped it / switched back to a static wallpaper.
 Process { id: restoreProc; command: [root.pluginDir + "/bin/select", "--restore"] }
 Timer { interval: 1500; running: true; repeat: false; onTriggered: restoreProc.running = true }

 IpcHandler {
  target: "avillagran.ambient-selector"
  function toggle(): void {
   unloadTimer.stop()
   if (!switcherLoader.active) {
    root.pendingOpen = true
    switcherLoader.setSource(Qt.resolvedUrl("BackgroundSwitcher.qml"), {
     pluginDir: root.pluginDir,
     ipcTarget: "avillagran.ambient-selector"
    })
    switcherLoader.active = true
    if (switcherLoader.status === Loader.Ready && switcherLoader.item && root.pendingOpen) {
     root.pendingOpen = false
     switcherLoader.item.toggle()
    }
   } else if (switcherLoader.status === Loader.Ready && switcherLoader.item) {
    switcherLoader.item.toggle()
   } else {
    root.pendingOpen = !root.pendingOpen
   }
  }
  function select(effect: string): void {
   var s = switcherLoader.item
   if (!s) return
   for (var i = 0; i < s.currentItems.length; i++) {
    if (s.currentItems[i].path === effect) { s.selectedIndex = i; return }
   }
  }
  function savePreview(path: string): bool {
   var s = switcherLoader.item
   return s && s.activePreviewCanvas ? s.activePreviewCanvas.save(path) : false
  }
  function close(): void {
   root.pendingOpen = false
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
     nativePreview: false, previewPaintMs: 0, pixelGrid: {}, daemon: false, error: ""
    })
   }
   return JSON.stringify({
    opened: s.opened, items: s.currentItems.length, selected: s.currentItems[s.selectedIndex],
    frames: s.fxFramesRcvd, receivedFps: s.receivedFps, paintFps: s.paintFps,
    previewLevel: s.previewLevel, resolutionSteps: s.resolutionSteps,
    fpsCounter: s.fpsCounter, fpsLimit: s.fpsLimit, pickingScreensaver: s.pickingScreensaver,
    previewCpu: s.previewCpu, nativePreview: !!(s.activePreviewCanvas && s.activePreviewCanvas.cellOpacity !== undefined),
    previewPaintMs: s.previewPaintMs, pixelGrid: s.pixelGrid, daemon: s.fxDaemonUp, error: s.fxLastErr
   })
  }
 }
}
