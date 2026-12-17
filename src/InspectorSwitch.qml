import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

RowLayout {
    id: root
    property string label
    property bool value
    signal flipped(bool on)
    Layout.fillWidth: true

    Label {
        Layout.fillWidth: true
        text: root.label
        wrapMode: Text.Wrap
    }
    Switch {
        id: toggle
        focusPolicy: Qt.NoFocus
        onToggled: root.flipped(checked)
    }
    Binding { target: toggle; property: "checked"; value: root.value }
}
