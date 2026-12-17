import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A small flat button for the editor's toolbar. It never takes the keyboard:
// the text cursor stays where it is while a format is applied.
ToolButton {
    id: root
    property string tip
    property bool strong: false
    property bool slanted: false
    focusPolicy: Qt.NoFocus
    Material.roundedScale: theme.radius
    implicitHeight: 32
    implicitWidth: Math.max(30, contentItem.implicitWidth + 10)
    font.pixelSize: 14
    font.bold: strong
    font.italic: slanted
    ToolTip.visible: hovered && tip !== ""
    ToolTip.delay: 500
    ToolTip.text: tip
}
