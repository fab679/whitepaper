import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// One choice among a few, shown as a row of buttons; the chosen one is filled.
Button {
    id: root
    property bool active: false
    property string tipText
    focusPolicy: Qt.NoFocus
    highlighted: active
    Material.roundedScale: theme.radius
    ToolTip.visible: hovered && tipText !== ""
    ToolTip.delay: 500
    ToolTip.text: tipText
    contentItem: Label {
        text: root.text
        font: root.font
        color: root.active ? theme.accentForeground : theme.foreground
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
