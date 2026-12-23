import QtQuick

// The Omarchy theme's colors, easing from one theme to the next.
Item {
    id: colors
    visible: false

    readonly property var theme: ambient.theme
    readonly property bool isLight: theme.mode === "light"

    property color background: theme.background
    property color foreground: theme.foreground
    property color accent: glowing(theme.accent)
    property color red: glowing(theme.red)
    property color yellow: glowing(theme.yellow)
    property color green: glowing(theme.green)
    property color cyan: glowing(theme.cyan)
    property color blue: glowing(theme.blue)
    property color magenta: glowing(theme.magenta)
    // 0 on dark themes, 1 on light ones: light needs ink where dark needs glow.
    property real light: isLight ? 1 : 0

    // Lifts a color too dark to read as light. Its hue is the theme's own.
    function glowing(value) {
        const c = Qt.color(value);
        const floor = isLight ? 0 : 0.62;
        return c.hsvValue < floor ? Qt.hsva(Math.max(0, c.hsvHue), c.hsvSaturation, floor, 1) : c;
    }

    component Ease: ColorAnimation { duration: 900; easing.type: Easing.InOutCubic }
    Behavior on background { Ease {} }
    Behavior on foreground { Ease {} }
    Behavior on accent { Ease {} }
    Behavior on red { Ease {} }
    Behavior on yellow { Ease {} }
    Behavior on green { Ease {} }
    Behavior on cyan { Ease {} }
    Behavior on blue { Ease {} }
    Behavior on magenta { Ease {} }
    Behavior on light { NumberAnimation { duration: 900; easing.type: Easing.InOutCubic } }
}
