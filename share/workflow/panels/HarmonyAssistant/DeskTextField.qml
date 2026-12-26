import QtQuick 2.9
import QtQuick.Controls 2.2 as Controls

Controls.TextField {
    id:control
    UiTheme {id:theme}
    implicitHeight:28
    font.family:theme.fontFamily;font.pixelSize:theme.studio ? 12 : 11
    color:theme.studio && !control.enabled ? theme.disabled : theme.text;selectionColor:theme.accent;selectedTextColor:theme.accentText
    placeholderTextColor:theme.muted
    leftPadding:6;rightPadding:6
    opacity:enabled || theme.studio ? 1 : 0.45
    background:Rectangle {color:theme.studio && !control.enabled ? theme.disabledBg : theme.field;radius:theme.studio ? 4 : 2;border.color:theme.studio && !control.enabled ? theme.disabledLine : control.activeFocus ? theme.accent : theme.line}
}
