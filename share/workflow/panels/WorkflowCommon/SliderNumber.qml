import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3
import "../HarmonyAssistant" as Desk

RowLayout {
    id: root
    property string caption: ""
    property string suffix: "%"
    property real value: 0
    property real minimum: 0
    property real maximum: 100
    property real step: 1
    property int decimals: 0
    signal edited(real newValue)
    signal editingFinished()
    spacing: 5
    implicitWidth: 222
    implicitHeight: 28
    Desk.UiTheme { id: theme }
    Label { text: root.caption; Layout.preferredWidth: 40; color: theme.text; font.family: theme.fontFamily; font.pixelSize: 11 }
    Slider {
        id: slider
        objectName: root.objectName + "Slider"
        Layout.fillWidth: true
        Layout.minimumWidth: 48
        Layout.preferredHeight: 28
        from: root.minimum; to: root.maximum; value: root.value; stepSize: root.step
        Accessible.name: root.caption
        // Keep the native hit area and keyboard controls in both themes.
        Binding { target: slider.background; property: "opacity"; value: theme.studio ? 0 : 1 }
        Binding { target: slider.handle; property: "opacity"; value: theme.studio ? 0 : 1 }
        Item {
            visible: theme.studio
            anchors.fill: parent
            readonly property real span: Math.max(0, slider.availableWidth - slider.handle.width)
            readonly property real railStart: slider.leftPadding + slider.handle.width / 2
            readonly property color ink: !slider.enabled ? theme.disabled : theme.studio ? theme.tokens.audio : theme.accent
            Rectangle {
                x: parent.railStart; y: Math.round(parent.height/2)-2
                height: 4; radius: 2; width: parent.span
                color: theme.studio ? theme.tokens.track : theme.line
                Rectangle { height: 4; radius:2; width:parent.width*slider.visualPosition; color:parent.parent.ink }
            }
            Rectangle {
                width:12;height:12;radius:6
                x:parent.railStart + parent.span*slider.visualPosition - 6; y:Math.round(parent.height/2)-6
                color:slider.activeFocus ? theme.text : parent.ink
            }
        }
        onMoved: root.edited(value)
        onPressedChanged: if (!pressed) root.editingFinished()
        ToolTip.visible: hovered || pressed
        ToolTip.text: value.toFixed(root.decimals) + root.suffix
    }
    Desk.DeskTextField {
        id: number
        objectName: root.objectName + "Value"
        Layout.preferredWidth: 76
        horizontalAlignment: Text.AlignRight
        rightPadding: root.suffix.length ? 22 : 8
        text: root.value.toLocaleString(Qt.locale(), 'f', root.decimals)
        validator: DoubleValidator { bottom: root.minimum; top: root.maximum; decimals: root.decimals; locale: Qt.locale().name }
        onEditingFinished: {
            var parsed = Number.fromLocaleString(Qt.locale(), text)
            if (isFinite(parsed)) root.edited(Math.max(root.minimum, Math.min(root.maximum, parsed)))
            text = root.value.toLocaleString(Qt.locale(), 'f', root.decimals)
            root.editingFinished()
        }
        Label { anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter; text: root.suffix; font: number.font; color: theme.muted }
        Accessible.name: root.caption + "数值"
    }
}
