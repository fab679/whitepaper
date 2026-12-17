import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A few swatches and a hex field: a page needs a handful of colors, not a spectrum.
ColumnLayout {
    id: root
    property string label
    property string value
    property var swatches: ["#ffffff", "#faf6ec", "#eef2f7", "#1e1f26", "#222222", "#2b5fd9", "#0f766e", "#b4232a", "#c2410c"]
    signal picked(string hex)
    Layout.fillWidth: true
    spacing: 6

    Label { text: root.label }
    Flow {
        Layout.fillWidth: true
        spacing: 7
        Repeater {
            model: root.swatches
            delegate: Rectangle {
                required property string modelData
                width: 24
                height: 24
                radius: 12
                color: modelData
                border.width: root.value.toLowerCase() === modelData ? 2 : 1
                border.color: root.value.toLowerCase() === modelData ? theme.accent : Qt.alpha(theme.foreground, 0.3)
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.picked(parent.modelData)
                }
            }
        }
        TextField {
            id: hex
            width: 96
            height: 32
            font.pixelSize: 12
            selectByMouse: true
            maximumLength: 7
            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhPreferLowercase
            validator: RegularExpressionValidator { regularExpression: /^#?[0-9a-fA-F]{0,6}$/ }
            Material.roundedScale: theme.radius
            onTextEdited: {
                const t = text.charAt(0) === "#" ? text : "#" + text
                if (t.length === 7)
                    root.picked(t.toLowerCase())
            }
            Binding { target: hex; property: "text"; value: root.value; when: !hex.activeFocus }
        }
    }
}
