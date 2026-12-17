import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A labeled slider that shows its value. The Binding keeps it following the
// document after the user has dragged it, which a plain binding would not.
ColumnLayout {
    id: root
    property string label
    property real value
    property real from: 0
    property real to: 1
    property real stepSize: 0
    property real displayScale: 1
    property int decimals: 0
    property string suffix: ""
    signal moved(real value)
    Layout.fillWidth: true
    spacing: -4

    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: root.label
            elide: Text.ElideRight
        }
        Label {
            text: (slider.value * root.displayScale).toLocaleString(Qt.locale(), 'f', root.decimals) + root.suffix
            color: Qt.alpha(theme.foreground, 0.7)
        }
    }
    Slider {
        id: slider
        Layout.fillWidth: true
        from: root.from
        to: root.to
        stepSize: root.stepSize
        focusPolicy: Qt.NoFocus
        onMoved: root.moved(value)
    }
    Binding { target: slider; property: "value"; value: root.value }
}
