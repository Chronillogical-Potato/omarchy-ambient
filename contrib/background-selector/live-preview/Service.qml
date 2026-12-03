import QtQuick
import Quickshell
import Quickshell.Io
Item {
 id: root
 readonly property string pluginDir: Qt.resolvedUrl(".").toString().replace(/^file:\/\//, "").replace(/\/$/, "")
 BackgroundSwitcher { id: switcher; pluginDir: root.pluginDir; ipcTarget: "avillagran.ambient-selector" }
 // Restore the last live background on a new session once the shell has drawn
 // its first frame. Idempotent: a no-op if a live background is already active
 // or if the user stopped it / switched back to a static wallpaper.
 Process { id: restoreProc; command: [root.pluginDir + "/bin/select", "--restore"] }
 Timer { interval: 1500; running: true; repeat: false; onTriggered: restoreProc.running = true }
 IpcHandler {
  target: "avillagran.ambient-selector"
  function toggle(): void { switcher.toggle() }
  function select(effect: string): void { for(var i=0;i<switcher.currentItems.length;i++) if(switcher.currentItems[i].path===effect) {switcher.selectedIndex=i;return;} }
  function savePreview(path: string): bool { return switcher.activePreviewCanvas ? switcher.activePreviewCanvas.save(path) : false }
  function close(): void { switcher.close(true) }
  // Each release loads from its own v<version> directory: the installer asks
  // this to know the running shell picked the new one up.
  function version(): string { return root.pluginDir.split("/").pop().replace(/^v/, "") }
  function state(): string { return JSON.stringify({opened:switcher.opened,items:switcher.currentItems.length,selected:switcher.currentItems[switcher.selectedIndex],frames:switcher.fxFramesRcvd,receivedFps:switcher.receivedFps,paintFps:switcher.paintFps,previewLevel:switcher.previewLevel,resolutionSteps:switcher.resolutionSteps,fpsCounter:switcher.fpsCounter,fpsLimit:switcher.fpsLimit,pickingScreensaver:switcher.pickingScreensaver,previewCpu:switcher.previewCpu,nativePreview:!!(switcher.activePreviewCanvas&&switcher.activePreviewCanvas.cellOpacity!==undefined),previewPaintMs:switcher.previewPaintMs,pixelGrid:switcher.pixelGrid,daemon:switcher.fxDaemonUp,error:switcher.fxLastErr}) }
 }
}
