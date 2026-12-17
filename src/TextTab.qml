import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    ScrollView {
        id: scroll
        anchors.fill: parent
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            x: 16
            width: scroll.availableWidth - 32
            spacing: 10

            SectionLabel { text: qsTr("Fonts") }
            Label { text: qsTr("Body") }
            FontPicker {
                objectName: "bodyFont"
                family: backend.settings.bodyFont
                onPicked: f => backend.set("bodyFont", f)
            }
            Label { text: qsTr("Headings") }
            FontPicker {
                objectName: "headingFont"
                family: backend.settings.headingFont
                onPicked: f => backend.set("headingFont", f)
            }

            SectionLabel { text: qsTr("Size and spacing") }
            InspectorSlider {
                label: qsTr("Text size")
                from: 8; to: 16; stepSize: 0.5; decimals: 1; suffix: " pt"
                value: backend.settings.bodySize
                onMoved: v => backend.set("bodySize", v)
            }
            InspectorSlider {
                label: qsTr("Line spacing")
                from: 1; to: 2.2; stepSize: 0.05; decimals: 2
                value: backend.settings.lineHeight
                onMoved: v => backend.set("lineHeight", v)
            }
            InspectorSwitch {
                label: qsTr("Justify text")
                value: backend.settings.justify
                onFlipped: on => backend.set("justify", on)
            }
            InspectorSwitch {
                label: qsTr("Start each chapter (H1) on a new page")
                value: backend.settings.chapterBreaks
                onFlipped: on => backend.set("chapterBreaks", on)
            }

            SectionLabel { text: qsTr("Colors") }
            ColorField {
                label: qsTr("Text")
                value: backend.settings.textColor
                swatches: ["#222222", "#000000", "#2d3748", "#3b3b3b", "#e8e8e8", "#f5f0e6"]
                onPicked: hex => backend.set("textColor", hex)
            }
            ColorField {
                label: qsTr("Accent: links, rules, table headers")
                value: backend.settings.accent
                swatches: ["#2b5fd9", "#0f766e", "#b4232a", "#c2410c", "#7c3aed", "#be185d", "#374151"]
                onPicked: hex => backend.set("accent", hex)
            }
            Item { Layout.preferredHeight: 20 }
        }
    }
}
