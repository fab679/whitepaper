import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Images and text placed on the page itself: logos, backgrounds, watermarks.
Item {
    id: root
    // Where a new layer goes: set by the window from the preview.
    signal addImage()
    signal addText()
    signal drawFrame()

    readonly property int sel: backend.selectedLayer
    readonly property var current: sel >= 0 && sel < backend.layers.length ? backend.layers[sel] : null
    readonly property bool isText: current !== null && current.kind === "text"
    readonly property bool framed: current !== null && (current.fill || current.h > 0)
    readonly property var blendLabels: [qsTr("Normal"), qsTr("Multiply"), qsTr("Screen"), qsTr("Overlay"),
        qsTr("Darken"), qsTr("Lighten"), qsTr("Color dodge"), qsTr("Color burn"), qsTr("Hard light"),
        qsTr("Soft light"), qsTr("Difference"), qsTr("Exclusion")]
    readonly property var pageChoices: ["all", "first", "not-first", "odd", "even", "last"]
    readonly property var pageLabels: [qsTr("All"), qsTr("First"), qsTr("Not first"), qsTr("Odd"), qsTr("Even"), qsTr("Last")]
    readonly property var fitIds: ["cover", "contain", "stretch"]
    readonly property var fitLabels: [qsTr("Cover"), qsTr("Contain"), qsTr("Stretch")]
    readonly property var frameIds: ["rect", "rounded", "ellipse"]
    readonly property var frameLabels: [qsTr("Rectangle"), qsTr("Rounded"), qsTr("Ellipse")]

    function set(key, value) { backend.setLayer(sel, key, value) }

    ScrollView {
        id: scroll
        anchors.fill: parent
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            x: 16
            width: scroll.availableWidth - 32
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 14
                spacing: 8
                AccentButton {
                    objectName: "addImageLayer"
                    Layout.fillWidth: true
                    text: qsTr("Add image")
                    onClicked: root.addImage()
                }
                PlainButton {
                    objectName: "addTextLayer"
                    Layout.fillWidth: true
                    text: qsTr("Add text")
                    onClicked: root.addText()
                }
            }

            // The layers, bottom to top. An empty list says how to start.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: Math.max(76, Math.min(backend.layerNames.length, 5) * 38 + 8)
                radius: theme.radius
                color: Qt.alpha(theme.foreground, 0.05)

                ListView {
                    id: list
                    objectName: "layerList"
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    model: backend.layerNames
                    spacing: 2
                    delegate: Rectangle {
                        required property int index
                        required property string modelData
                        width: ListView.view.width
                        height: 36
                        radius: Math.min(4, theme.radius)
                        color: index === root.sel ? (theme.colors.selection || Qt.alpha(theme.accent, 0.3)) : "transparent"
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 4
                            spacing: 8
                            Label {
                                text: backend.layers[index] && backend.layers[index].kind === "text" ? "T" : "▣"
                                font.bold: true
                                color: theme.accent
                            }
                            Label {
                                Layout.fillWidth: true
                                text: modelData
                                elide: Text.ElideRight
                            }
                            ToolBtn {
                                text: "✕"
                                font.pixelSize: 12
                                tip: qsTr("Remove this layer")
                                onClicked: backend.removeLayer(index)
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            anchors.rightMargin: 40
                            onClicked: backend.selectedLayer = index
                        }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    width: parent.width - 24
                    visible: backend.layerNames.length === 0
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("No layers yet. Add a logo, a background or a watermark.")
                    color: Qt.alpha(theme.foreground, 0.6)
                }
            }

            Label {
                Layout.fillWidth: true
                visible: root.current !== null
                wrapMode: Text.Wrap
                text: root.isText ? qsTr("Drag the layer on the page to move it, corners or edges to resize.")
                                  : qsTr("Drag to move, Shift-drag to shift the picture inside, corners or edges to resize.")
                color: Qt.alpha(theme.foreground, 0.6)
                font.pixelSize: 12
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: root.current !== null
                spacing: 10

                SectionLabel { text: root.isText ? qsTr("Text") : qsTr("Image") }

                InspectorField {
                    visible: root.isText
                    placeholderText: qsTr("Text")
                    value: root.current ? root.current.text : ""
                    onEdited: t => root.set("text", t)
                }
                FontPicker {
                    visible: root.isText
                    family: root.current ? root.current.font : ""
                    onPicked: f => root.set("font", f)
                }
                InspectorSlider {
                    visible: root.isText
                    label: qsTr("Text size")
                    from: 8; to: 300; stepSize: 1; suffix: " pt"
                    value: root.current ? root.current.size : 96
                    onMoved: v => root.set("size", v)
                }
                InspectorSwitch {
                    visible: root.isText
                    label: qsTr("Bold")
                    value: root.current ? root.current.bold : false
                    onFlipped: on => root.set("bold", on)
                }
                ColorField {
                    visible: root.isText
                    label: qsTr("Color")
                    value: root.current ? root.current.color : "#000000"
                    swatches: ["#000000", "#ffffff", "#888888", "#b4232a", "#2b5fd9", "#0f766e"]
                    onPicked: hex => root.set("color", hex)
                }
                InspectorSwitch {
                    visible: !root.isText
                    label: qsTr("Fill the whole page (crops to fit)")
                    value: root.current ? root.current.fill : false
                    onFlipped: on => root.set("fill", on)
                }

                InspectorSlider {
                    label: root.isText ? qsTr("Width of the text box") : qsTr("Image width")
                    visible: root.isText || (root.current !== null && !root.current.fill)
                    from: 0.05; to: 1.5; stepSize: 0.01; displayScale: 100; suffix: "%"
                    value: root.current ? root.current.w : 0.4
                    onMoved: v => root.set("w", v)
                }
                InspectorSlider {
                    label: qsTr("Distance from the left")
                    from: -1; to: 2; stepSize: 0.01; displayScale: 100; suffix: "%"
                    value: root.current ? root.current.x : 0.1
                    onMoved: v => root.set("x", v)
                }
                InspectorSlider {
                    label: qsTr("Distance from the top")
                    from: -1; to: 2; stepSize: 0.01; displayScale: 100; suffix: "%"
                    value: root.current ? root.current.y : 0.1
                    onMoved: v => root.set("y", v)
                }

                SectionLabel { visible: !root.isText; text: qsTr("Frame") }
                PlainButton {
                    visible: !root.isText
                    Layout.fillWidth: true
                    text: qsTr("Draw a frame on the page")
                    onClicked: root.drawFrame()
                }
                InspectorSwitch {
                    visible: !root.isText && (root.current !== null && !root.current.fill)
                    label: qsTr("Auto height (keep the picture's shape)")
                    value: root.current ? root.current.h <= 0 : true
                    onFlipped: on => {
                        if (on) root.set("h", 0)
                        else root.set("h", Math.max(0.05, backend.layerRect(root.sel).h))
                    }
                }
                InspectorSlider {
                    label: qsTr("Frame height")
                    visible: !root.isText && root.framed && (root.current !== null && !root.current.fill)
                    from: 0.05; to: 1.5; stepSize: 0.01; displayScale: 100; suffix: "%"
                    value: root.current ? root.current.h : 0.3
                    onMoved: v => root.set("h", v)
                }
                Label { visible: !root.isText && root.framed; text: qsTr("Fill the frame") }
                InspectorCombo {
                    visible: !root.isText && root.framed
                    model: root.fitLabels
                    index: root.current ? root.fitIds.indexOf(root.current.fit) : 0
                    onPicked: i => root.set("fit", root.fitIds[i])
                }
                InspectorSlider {
                    label: qsTr("Zoom")
                    visible: !root.isText && root.framed
                    from: 1; to: 4; stepSize: 0.05; displayScale: 100; suffix: "%"
                    value: root.current ? root.current.zoom : 1
                    onMoved: v => root.set("zoom", v)
                }
                Label { visible: !root.isText && root.framed; text: qsTr("Position in the frame") }
                InspectorSlider {
                    label: qsTr("Horizontal")
                    visible: !root.isText && root.framed
                    from: 0; to: 1; stepSize: 0.01; displayScale: 100; suffix: "%"
                    value: root.current ? root.current.cropX : 0.5
                    onMoved: v => root.set("cropX", v)
                }
                InspectorSlider {
                    label: qsTr("Vertical")
                    visible: !root.isText && root.framed
                    from: 0; to: 1; stepSize: 0.01; displayScale: 100; suffix: "%"
                    value: root.current ? root.current.cropY : 0.5
                    onMoved: v => root.set("cropY", v)
                }
                Label { text: qsTr("Frame shape") }
                InspectorCombo {
                    model: root.frameLabels
                    index: root.current ? root.frameIds.indexOf(root.current.frame) : 0
                    onPicked: i => root.set("frame", root.frameIds[i])
                }
                InspectorSlider {
                    label: qsTr("Corner radius")
                    visible: root.current !== null && root.current.frame === "rounded"
                    from: 0; to: 48; stepSize: 1; suffix: " pt"
                    value: root.current ? root.current.radius : 12
                    onMoved: v => root.set("radius", v)
                }
                InspectorSlider {
                    label: qsTr("Border")
                    from: 0; to: 12; stepSize: 0.5; decimals: 1; suffix: " pt"
                    value: root.current ? root.current.border : 0
                    onMoved: v => root.set("border", v)
                }
                ColorField {
                    visible: root.current !== null && root.current.border > 0
                    label: qsTr("Border color")
                    value: root.current ? root.current.borderColor : "#000000"
                    swatches: ["#000000", "#ffffff", "#888888", "#b4232a", "#2b5fd9", "#0f766e"]
                    onPicked: hex => root.set("borderColor", hex)
                }
                InspectorSlider {
                    label: qsTr("Opacity")
                    from: 0; to: 1; stepSize: 0.01; displayScale: 100; suffix: "%"
                    value: root.current ? root.current.opacity : 1
                    onMoved: v => root.set("opacity", v)
                }
                InspectorSlider {
                    label: qsTr("Rotation")
                    from: -180; to: 180; stepSize: 1; suffix: "°"
                    value: root.current ? root.current.rotation : 0
                    onMoved: v => root.set("rotation", v)
                }
                Label { text: qsTr("Blend with the page") }
                InspectorCombo {
                    objectName: "blendMode"
                    model: root.blendLabels
                    index: root.current ? backend.blendModes.indexOf(root.current.blend) : 0
                    onPicked: i => root.set("blend", backend.blendModes[i])
                }
                InspectorSwitch {
                    label: qsTr("Place behind the text")
                    value: root.current ? root.current.behind : false
                    onFlipped: on => root.set("behind", on)
                }

                Label { text: qsTr("Show on pages") }
                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: root.pageChoices
                        delegate: SegButton {
                            required property int index
                            required property string modelData
                            text: root.pageLabels[index]
                            active: root.current !== null && root.current.pages === modelData
                            implicitHeight: 34
                            onClicked: root.set("pages", modelData)
                        }
                    }
                }
                InspectorField {
                    placeholderText: qsTr("Or pages like 2, 4-6")
                    value: root.current ? root.current.pages : ""
                    onEdited: t => root.set("pages", t.trim() === "" ? "all" : t)
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Layers show in the preview and the PDF. EPUB uses a full-page image on the first page as its cover.")
                    color: Qt.alpha(theme.foreground, 0.6)
                    font.pixelSize: 12
                }
            }
            Item { Layout.preferredHeight: 20 }
        }
    }
}
