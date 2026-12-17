import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Every font installed on the system, each drawn in itself, searchable.
Button {
    id: root
    property string family
    signal picked(string family)
    Layout.fillWidth: true
    text: family
    font.family: family
    font.pixelSize: 15
    focusPolicy: Qt.NoFocus
    Material.roundedScale: theme.radius
    onClicked: dialog.open()

    Popup {
        id: dialog
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 16
        width: 440
        height: Math.min(Overlay.overlay ? Overlay.overlay.height - 80 : 560, 580)
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection || Qt.alpha(theme.foreground, 0.2)
            radius: theme.radius
        }
        property var filtered: {
            const q = search.text.trim().toLowerCase()
            return backend.fonts.filter(f => f.toLowerCase().indexOf(q) >= 0)
        }
        onOpened: {
            search.text = ""
            search.forceActiveFocus()
            list.currentIndex = Math.max(0, filtered.indexOf(root.family))
            list.positionViewAtIndex(list.currentIndex, ListView.Center)
        }
        function choose() {
            if (list.currentIndex >= 0 && list.currentIndex < filtered.length) {
                root.picked(filtered[list.currentIndex])
                close()
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Choose a font")
                font.pixelSize: 18
            }
            TextField {
                id: search
                Layout.fillWidth: true
                placeholderText: qsTr("Search fonts")
                selectByMouse: true
                Material.roundedScale: theme.radius
                Keys.onDownPressed: list.incrementCurrentIndex()
                Keys.onUpPressed: list.decrementCurrentIndex()
                onAccepted: dialog.choose()
                onTextChanged: list.currentIndex = 0
            }
            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: dialog.filtered
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    required property int index
                    required property string modelData
                    width: ListView.view.width
                    height: 46
                    radius: Math.min(4, theme.radius)
                    color: ListView.isCurrentItem ? (theme.colors.selection || Qt.alpha(theme.accent, 0.25)) : "transparent"
                    Label {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        verticalAlignment: Text.AlignVCenter
                        text: modelData
                        font.family: modelData
                        font.pixelSize: 20
                        elide: Text.ElideRight
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: { list.currentIndex = index; dialog.choose() }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    text: qsTr("No font matches")
                    color: Qt.alpha(theme.foreground, 0.6)
                }
            }
        }
    }
}
