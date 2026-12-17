import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A text field for one setting. The placeholder doubles as its label, as
// Material does, so there is no separate caption.
TextField {
    id: root
    property string value
    signal edited(string text)
    Layout.fillWidth: true
    selectByMouse: true
    Material.roundedScale: theme.radius
    onTextEdited: root.edited(text)
    Binding { target: root; property: "text"; value: root.value; when: !root.activeFocus }
}
