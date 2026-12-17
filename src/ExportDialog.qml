import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Pick a format: arrows move, Enter exports, Escape cancels.
Popup {
    id: root
    objectName: "exportDialog"
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 18
    width: 460
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection || Qt.alpha(theme.foreground, 0.2)
        radius: theme.radius
    }

    readonly property var notes: ({
        "pdf": qsTr("Print-ready pages, exactly as in the preview"),
        "epub": qsTr("E-readers and phones; the text reflows to the screen"),
        "docx": qsTr("Word and Google Docs, for editing with others"),
        "odt": qsTr("LibreOffice and other OpenDocument editors"),
        "html": qsTr("One web page, images included"),
        "md": qsTr("The Markdown, with the contents list written out"),
        "txt": qsTr("Plain text without any formatting")
    })

    onOpened: { list.currentIndex = 0; list.forceActiveFocus() }

    ColumnLayout {
        width: parent.width
        spacing: 10
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        Label {
            text: qsTr("Export as")
            font.pixelSize: 18
        }
        ListView {
            id: list
            Layout.fillWidth: true
            implicitHeight: contentHeight
            interactive: false
            model: backend.exportFormats
            focus: true
            Keys.onReturnPressed: pick()
            Keys.onEnterPressed: pick()
            function pick() {
                if (currentIndex < 0) return
                root.close()
                backend.exportAs(backend.exportFormats[currentIndex].id)
            }
            delegate: Rectangle {
                required property int index
                required property var modelData
                width: ListView.view.width
                height: 54
                radius: Math.min(6, theme.radius)
                color: ListView.isCurrentItem ? (theme.colors.selection || Qt.alpha(theme.accent, 0.25)) : "transparent"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 14
                    Label {
                        Layout.preferredWidth: 124
                        text: modelData.label
                        font.bold: true
                        font.pixelSize: 15
                    }
                    Label {
                        Layout.fillWidth: true
                        text: root.notes[modelData.id] || ""
                        wrapMode: Text.Wrap
                        color: Qt.alpha(theme.foreground, 0.7)
                        font.pixelSize: 13
                    }
                    Label {
                        text: "." + modelData.extension
                        color: Qt.alpha(theme.foreground, 0.45)
                        font.pixelSize: 12
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    onEntered: list.currentIndex = index
                    onClicked: { list.currentIndex = index; list.pick() }
                }
            }
        }
    }
}
