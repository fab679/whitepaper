import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The settings that shape the page, in three tabs.
Rectangle {
    id: root
    property alias currentIndex: tabs.currentIndex
    signal addImage()
    signal addText()
    signal drawFrame()
    signal addPageStyle()
    color: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.04))

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        TabBar {
            id: tabs
            objectName: "inspectorTabs"
            Layout.fillWidth: true
            background: Rectangle { color: "transparent" }
            Material.accent: theme.accent
            TabButton { text: qsTr("Text"); focusPolicy: Qt.NoFocus }
            TabButton { text: qsTr("Page"); focusPolicy: Qt.NoFocus }
            TabButton { text: qsTr("Layers"); focusPolicy: Qt.NoFocus }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex
            TextTab {}
            PageTab {
                onAddPageStyle: root.addPageStyle()
            }
            LayersTab {
                onAddImage: root.addImage()
                onAddText: root.addText()
                onDrawFrame: root.drawFrame()
            }
        }
    }
}
