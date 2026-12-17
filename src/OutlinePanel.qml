import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The headings, with their pages. Click one to go there in both panes.
Rectangle {
    id: root
    signal jump(int line, int page)
    color: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.04))

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Label {
            Layout.margins: 16
            text: qsTr("Outline")
            font.pixelSize: 11
            font.bold: true
            font.letterSpacing: 1
            font.capitalization: Font.AllUppercase
            color: Qt.alpha(theme.foreground, 0.55)
        }
        ListView {
            id: list
            objectName: "outline"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            clip: true
            model: backend.outline
            boundsBehavior: Flickable.StopAtBounds
            delegate: Rectangle {
                required property var modelData
                width: ListView.view.width
                height: 32
                radius: Math.min(4, theme.radius)
                color: hover.hovered ? (theme.colors.selection || Qt.alpha(theme.foreground, 0.12)) : "transparent"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8 + (modelData.level - 1) * 12
                    anchors.rightMargin: 8
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        text: modelData.title
                        elide: Text.ElideRight
                        font.bold: modelData.level === 1
                        font.pixelSize: modelData.level === 1 ? 14 : 13
                        opacity: modelData.level > 2 ? 0.75 : 1
                    }
                    Label {
                        visible: modelData.page > 0
                        text: modelData.page
                        font.pixelSize: 12
                        color: Qt.alpha(theme.foreground, 0.5)
                    }
                }
                HoverHandler { id: hover }
                TapHandler { onTapped: root.jump(modelData.line, modelData.page) }
            }
            Label {
                anchors.centerIn: parent
                width: parent.width - 32
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Headings you write appear here.")
                color: Qt.alpha(theme.foreground, 0.55)
            }
        }
    }
}
