import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: root
    signal addPageStyle()

    ScrollView {
        id: scroll
        anchors.fill: parent
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            x: 16
            width: scroll.availableWidth - 32
            spacing: 10

            SectionLabel { text: qsTr("Page") }
            Label { text: qsTr("Paper size") }
            InspectorCombo {
                objectName: "paperSize"
                model: backend.paperLabels
                index: backend.paperNames.indexOf(backend.settings.paper)
                onPicked: i => backend.set("paper", backend.paperNames[i])
            }
            InspectorSlider {
                label: qsTr("Margins")
                from: 10; to: 40; stepSize: 1; suffix: " mm"
                value: backend.settings.margin
                onMoved: v => backend.set("margin", v)
            }
            Label { text: qsTr("Columns") }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: [1, 2, 3]
                    delegate: SegButton {
                        required property int modelData
                        Layout.fillWidth: true
                        text: modelData
                        active: backend.settings.columns === modelData
                        onClicked: backend.set("columns", modelData)
                    }
                }
            }
            ColorField {
                label: qsTr("Paper color")
                value: backend.settings.pageColor
                swatches: ["#ffffff", "#faf6ec", "#f3efe6", "#eef2f7", "#1e1f26", "#111111"]
                onPicked: hex => backend.set("pageColor", hex)
            }

            SectionLabel { text: qsTr("Header and footer") }
            InspectorSwitch {
                label: qsTr("Page numbers")
                value: backend.settings.pageNumbers
                onFlipped: on => backend.set("pageNumbers", on)
            }
            InspectorField {
                placeholderText: qsTr("Header text")
                value: backend.settings.header
                onEdited: t => backend.set("header", t)
            }
            InspectorField {
                placeholderText: qsTr("Footer text")
                value: backend.settings.footer
                onEdited: t => backend.set("footer", t)
            }

            SectionLabel { text: qsTr("Title page") }
            InspectorSwitch {
                label: qsTr("Add a title page")
                value: backend.settings.titlePage
                onFlipped: on => backend.set("titlePage", on)
            }
            InspectorField {
                placeholderText: qsTr("Title")
                value: backend.settings.title
                onEdited: t => backend.set("title", t)
            }
            InspectorField {
                placeholderText: qsTr("Subtitle")
                value: backend.settings.subtitle
                onEdited: t => backend.set("subtitle", t)
            }
            InspectorField {
                placeholderText: qsTr("Author")
                value: backend.settings.author
                onEdited: t => backend.set("author", t)
            }
            InspectorField {
                placeholderText: qsTr("Date")
                value: backend.settings.date
                onEdited: t => backend.set("date", t)
            }
            ColorField {
                label: qsTr("Title text color")
                value: backend.settings.titleColor === "" ? backend.settings.textColor : backend.settings.titleColor
                swatches: ["#222222", "#000000", "#ffffff", "#f5f0e6", "#2b5fd9", "#b4232a", "#0f766e"]
                onPicked: hex => backend.set("titleColor", hex)
            }
            PlainButton {
                visible: backend.settings.titleColor !== ""
                Layout.fillWidth: true
                text: qsTr("Follow the text color")
                onClicked: backend.set("titleColor", "")
            }
            InspectorSlider {
                label: qsTr("Title size")
                from: 16; to: 72; stepSize: 1; suffix: " pt"
                value: backend.settings.titleSize
                onMoved: v => backend.set("titleSize", v)
            }
            InspectorSlider {
                label: qsTr("Subtitle size")
                from: 8; to: 32; stepSize: 1; suffix: " pt"
                value: backend.settings.subtitleSize
                onMoved: v => backend.set("subtitleSize", v)
            }
            InspectorSlider {
                label: qsTr("Author size")
                from: 8; to: 24; stepSize: 1; suffix: " pt"
                value: backend.settings.authorSize
                onMoved: v => backend.set("authorSize", v)
            }

            SectionLabel { text: qsTr("Table of contents") }
            InspectorField {
                placeholderText: qsTr("Contents title")
                value: backend.settings.tocTitle
                onEdited: t => backend.set("tocTitle", t)
            }
            InspectorSlider {
                label: qsTr("Heading levels listed")
                from: 1; to: 4; stepSize: 1
                value: backend.settings.tocDepth
                onMoved: v => backend.set("tocDepth", v)
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Put [TOC] on its own line where the contents should go.")
                color: Qt.alpha(theme.foreground, 0.6)
                font.pixelSize: 12
            }

            SectionLabel { text: qsTr("Pages with their own style") }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Give single pages their own colors and header. When rules overlap, the last one wins.")
                color: Qt.alpha(theme.foreground, 0.6)
                font.pixelSize: 12
            }
            Repeater {
                model: backend.settings.pageStyles
                delegate: Rectangle {
                    required property int index
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: rule.implicitHeight + 20
                    radius: theme.radius
                    color: Qt.alpha(theme.foreground, 0.05)

                    ColumnLayout {
                        id: rule
                        x: 10
                        y: 10
                        width: parent.width - 20
                        spacing: 8
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label { text: qsTr("Pages") }
                            InspectorField {
                                Layout.fillWidth: true
                                placeholderText: qsTr("2, 4-6")
                                value: modelData.pages
                                onEdited: t => backend.setPageStyle(index, "pages", t.trim() === "" ? "1" : t)
                            }
                            ToolBtn {
                                text: "✕"
                                font.pixelSize: 12
                                tip: qsTr("Remove this style")
                                onClicked: backend.removePageStyle(index)
                            }
                        }
                        ColorField {
                            label: qsTr("Paper")
                            value: modelData.pageColor
                            swatches: ["#ffffff", "#faf6ec", "#f3efe6", "#eef2f7", "#1e1f26", "#111111"]
                            onPicked: hex => backend.setPageStyle(index, "pageColor", hex)
                        }
                        ColorField {
                            label: qsTr("Text")
                            value: modelData.textColor
                            swatches: ["#222222", "#000000", "#2d3748", "#3b3b3b", "#e8e8e8", "#f5f0e6"]
                            onPicked: hex => backend.setPageStyle(index, "textColor", hex)
                        }
                        ColorField {
                            label: qsTr("Accent")
                            value: modelData.accent
                            swatches: ["#2b5fd9", "#0f766e", "#b4232a", "#c2410c", "#7c3aed", "#be185d", "#374151"]
                            onPicked: hex => backend.setPageStyle(index, "accent", hex)
                        }
                        InspectorField {
                            placeholderText: qsTr("Header text")
                            value: modelData.header
                            onEdited: t => backend.setPageStyle(index, "header", t)
                        }
                        InspectorField {
                            placeholderText: qsTr("Footer text")
                            value: modelData.footer
                            onEdited: t => backend.setPageStyle(index, "footer", t)
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Background image")
                                elide: Text.ElideRight
                            }
                            Label {
                                visible: modelData.background !== ""
                                Layout.maximumWidth: 120
                                text: modelData.background.split("/").pop()
                                elide: Text.ElideMiddle
                                color: Qt.alpha(theme.foreground, 0.7)
                                font.pixelSize: 12
                            }
                            ToolBtn {
                                visible: modelData.background !== ""
                                text: "✕"
                                font.pixelSize: 12
                                tip: qsTr("Remove the background image")
                                onClicked: backend.setPageStyle(index, "background", "")
                            }
                            PlainButton {
                                visible: modelData.background === ""
                                text: qsTr("Choose")
                                onClicked: backend.pickPageBackground(index)
                            }
                        }
                        InspectorSlider {
                            visible: modelData.background !== ""
                            label: qsTr("Fade for readability")
                            from: 0; to: 1; stepSize: 0.01; displayScale: 100; suffix: "%"
                            value: modelData.backgroundDim
                            onMoved: v => backend.setPageStyle(index, "backgroundDim", v)
                        }
                    }
                }
            }
            PlainButton {
                Layout.fillWidth: true
                text: qsTr("Style this page")
                onClicked: root.addPageStyle()
            }
            Item { Layout.preferredHeight: 20 }
        }
    }
}
