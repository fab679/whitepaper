import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ComboBox {
    id: root
    property int index: 0
    signal picked(int index)
    Layout.fillWidth: true
    focusPolicy: Qt.NoFocus
    Material.roundedScale: theme.radius
    onActivated: i => root.picked(i)
    Binding { target: root; property: "currentIndex"; value: root.index }
}
