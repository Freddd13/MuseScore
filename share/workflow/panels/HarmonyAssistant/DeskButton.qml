import QtQuick 2.9
import QtQuick.Controls 2.3 as Controls

Controls.Button {
    id:control
    property string iconName:""
    readonly property bool unavailable: theme.studio && !control.enabled
    readonly property bool mute: control.iconName === "mute" || control.iconName === "record"
    readonly property bool solo: control.iconName === "solo"
    readonly property color labelColor: unavailable ? theme.disabled
                                     : theme.studio && mute && checked ? "#FFAAAA"
                                     : theme.studio && solo && checked ? theme.tokens.solo
                                     : checked ? theme.accentText : theme.text
    readonly property color glyphColor: unavailable ? theme.disabled
                                      : theme.studio && mute && (checked || iconName === "record") ? theme.tokens.record
                                      : theme.studio && solo && checked ? theme.tokens.solo
                                      :control.iconName==="record" ? "#c54c50" : control.checked ? theme.accentText : theme.text
    UiTheme {id:theme}
    implicitHeight:flat ? 26 : 28
    implicitWidth:Math.max(flat ? 34 : 56,contentItem.implicitWidth+18)
    padding:5
    font.family:theme.fontFamily
    font.pixelSize:theme.studio ? 12 : 11
    opacity:enabled || theme.studio ? 1 : 0.45
    palette.buttonText:labelColor
    palette.windowText:labelColor
    palette.text:labelColor
    palette.highlightedText:labelColor
    icon.width:16
    icon.height:16
    icon.color:glyphColor
    icon.source:control.iconName ? "image://kumo-tools/"+control.iconName+"/"+String(glyphColor).replace("#","") : ""
    background:Rectangle {
        radius:theme.studio ? 4 : 2
        color:control.unavailable ? theme.disabledBg
            : theme.studio && control.checked ? (control.mute ? "#3D2327" : control.solo ? "#3A3120" : theme.selected)
            : control.checked ? theme.accent : control.down || control.hovered ? theme.hover : control.flat ? "transparent" : theme.section
        border.width:control.flat && !control.activeFocus && (theme.studio || !control.hovered) ? 0 : 1
        border.color:control.unavailable ? theme.disabledLine : control.activeFocus ? theme.accent
                     : theme.studio && control.checked && !control.mute && !control.solo ? theme.tokens.activeLine : theme.line
    }
}
