import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A highlighted button whose caption reads on any accent color: Material
// colors a highlighted caption by its own rule, so the label is drawn here.
Button {
    id: root
    highlighted: true
    focusPolicy: Qt.NoFocus
    Material.roundedScale: theme.radius
    contentItem: Label {
        text: root.text
        font: root.font
        color: theme.accentForeground
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
