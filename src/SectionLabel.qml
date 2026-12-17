import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Label {
    Layout.fillWidth: true
    Layout.topMargin: 14
    font.pixelSize: 11
    font.bold: true
    font.letterSpacing: 1
    font.capitalization: Font.AllUppercase
    color: Qt.alpha(theme.foreground, 0.55)
}
