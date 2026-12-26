import QtQuick 2.9

QtObject {
    objectName: "workflowUiTheme"
    property SystemPalette palette: SystemPalette {colorGroup:SystemPalette.Active}
    readonly property bool studio: typeof kumoStudioActive !== "undefined" && kumoStudioActive
    readonly property var tokens: typeof kumoStudioColors !== "undefined" ? kumoStudioColors : ({})
    readonly property var hostPalette: studio ? kumoStudioColors : typeof workflowPanelPalette === "undefined" ? null : workflowPanelPalette
    readonly property color disabled: studio ? tokens.disabled : muted
    readonly property color disabledBg: studio ? tokens.disabledBg : field
    readonly property color disabledLine: studio ? tokens.disabledLine : line
    readonly property bool dark: background.r+background.g+background.b<1.5
    readonly property string fontFamily: studio && Qt.platform.os === "windows" ? "Microsoft YaHei UI" : Qt.application.font.family
    readonly property color background: hostPalette && hostPalette.background ? hostPalette.background : palette.window
    readonly property color text: hostPalette && hostPalette.text ? hostPalette.text : palette.windowText
    readonly property color muted: studio ? tokens.secondary : mix(background,text,0.62)
    readonly property color section: hostPalette && hostPalette.button ? hostPalette.button : palette.button
    readonly property color field: hostPalette && hostPalette.field ? hostPalette.field : palette.base
    readonly property color line: hostPalette && hostPalette.line ? hostPalette.line : palette.mid
    readonly property color subtleLine: studio ? tokens.separator : mix(background,text,0.22)
    readonly property color hover: studio ? tokens.hover : mix(section,accent,0.12)
    readonly property color accent: hostPalette && hostPalette.accent ? hostPalette.accent : palette.highlight
    readonly property color accentText: studio ? tokens.activeText : palette.highlightedText
    readonly property color selected: studio ? tokens.activeBg : mix(field,accent,0.18)
    function mix(a,b,amount) {return Qt.rgba(a.r+(b.r-a.r)*amount,a.g+(b.g-a.g)*amount,a.b+(b.b-a.b)*amount,1)}
}
