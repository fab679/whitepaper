import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1360
    height: 820
    minimumWidth: 940
    minimumHeight: 560
    visible: true
    title: backend.fileName + (backend.dirty ? " •" : "") + " — Paper"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    property bool outlineOpen: false
    property bool inspectorOpen: true
    property bool closeConfirmed: false
    // What to do once unsaved changes are dealt with: "tabclose" or "quit".
    property string pending: ""

    function run(action) {
        if (action === "new") tabs.newTab()
        else if (action === "open") tabs.openDocument()
        else if (action === "tabclose") tabs.forceCloseTab(tabs.currentIndex)
        else if (action === "quit") {
            if (backend.dirty) tabs.forceCloseTab(tabs.currentIndex)
            const next = tabs.firstDirty()
            if (next >= 0) { tabs.currentIndex = next; pending = "quit"; leaveDialog.open() }
            else { closeConfirmed = true; close() }
        }
    }
    function guard(action) {
        // New tabs and opened files never touch the current one.
        if (action !== "quit") { run(action); return }
        const dirty = tabs.firstDirty()
        if (dirty < 0) { closeConfirmed = true; close() }
        else { tabs.currentIndex = dirty; pending = "quit"; leaveDialog.open() }
    }
    function guardTab(index) {
        tabs.currentIndex = index
        if (!tabs.closeTab(index)) { pending = "tabclose"; leaveDialog.open() }
    }
    function addLayerAtPointer(kind) {
        const p = preview.placement()
        if (kind === "image") backend.addImageLayer(p.x, p.y, p.page)
        else backend.addTextLayer(p.x, p.y, p.page)
        inspector.currentIndex = 2
        inspectorOpen = true
    }

    onClosing: close => {
        if (!closeConfirmed && tabs.firstDirty() >= 0) {
            close.accepted = false
            guard("quit")
        }
    }

    // Every shortcut here is a chord or a function key, so none of them can
    // swallow a letter typed into the text.
    Shortcut { sequence: "Ctrl+N"; onActivated: win.guard("new") }
    Shortcut { sequence: "Ctrl+O"; onActivated: win.guard("open") }
    Shortcut { sequence: "Ctrl+S"; onActivated: backend.save() }
    Shortcut { sequence: "Ctrl+Shift+S"; onActivated: backend.saveAs() }
    Shortcut { sequence: "Ctrl+E"; onActivated: exportDialog.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.guard("quit") }
    Shortcut { sequence: "Ctrl+T"; onActivated: tabs.newTab() }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.guardTab(tabs.currentIndex) }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: tabs.currentIndex = (tabs.currentIndex + 1) % tabs.count }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: tabs.currentIndex = (tabs.currentIndex + tabs.count - 1) % tabs.count }
    Shortcut { sequence: "F1"; onActivated: helpDialog.open() }
    Shortcut { sequence: "Ctrl+/"; onActivated: helpDialog.open() }
    Shortcut { sequence: "F3"; onActivated: win.outlineOpen = !win.outlineOpen }
    Shortcut { sequence: "F4"; onActivated: win.inspectorOpen = !win.inspectorOpen }
    Shortcut { sequences: ["Ctrl+=", "Ctrl++"]; onActivated: preview.zoomBy(1.15) }
    Shortcut { sequence: "Ctrl+-"; onActivated: preview.zoomBy(1 / 1.15) }
    Shortcut { sequence: "Ctrl+Alt+0"; onActivated: preview.zoom = 1 }
    Shortcut { sequence: "Ctrl+B"; onActivated: editorPane.wrap("**") }
    Shortcut { sequence: "Ctrl+I"; onActivated: editorPane.wrap("*") }
    Shortcut { sequence: "Ctrl+Shift+X"; onActivated: editorPane.wrap("~~") }
    Shortcut { sequence: "Ctrl+Shift+C"; onActivated: editorPane.wrap("`") }
    Shortcut { sequence: "Ctrl+K"; onActivated: editorPane.insertLink() }
    Shortcut { sequence: "Ctrl+Shift+A"; onActivated: editorPane.openColor() }
    Shortcut { sequence: "Ctrl+1"; onActivated: editorPane.setHeading(1) }
    Shortcut { sequence: "Ctrl+2"; onActivated: editorPane.setHeading(2) }
    Shortcut { sequence: "Ctrl+3"; onActivated: editorPane.setHeading(3) }
    Shortcut { sequence: "Ctrl+0"; onActivated: editorPane.setHeading(0) }
    Shortcut { sequence: "Ctrl+Shift+8"; onActivated: editorPane.toggleList(false) }
    Shortcut { sequence: "Ctrl+Shift+7"; onActivated: editorPane.toggleList(true) }
    Shortcut { sequence: "Ctrl+Shift+9"; onActivated: editorPane.toggleQuote() }
    Shortcut { sequence: "Ctrl+Shift+T"; onActivated: editorPane.insertBlock("[TOC]") }
    Shortcut { sequence: "Ctrl+Alt+T"; onActivated: editorPane.insertTable() }
    Shortcut { sequence: "Ctrl+Shift+M"; onActivated: backend.insertImage() }
    Shortcut { sequences: ["Ctrl+Return", "Ctrl+Enter"]; onActivated: editorPane.insertBlock("{pagebreak}") }

    Connections {
        target: backend
        function onSelectedLayerChanged() {
            if (backend.selectedLayer >= 0) {
                inspector.currentIndex = 2
                win.inspectorOpen = true
            }
        }
    }
    Connections {
        target: tabs
        function onMessage(text, error) { toast.show(text, error) }
        function onCurrentChanged() { tabList.positionViewAtIndex(tabs.currentIndex, ListView.Contain) }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // ---- top bar ----------------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 54
                color: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.05))
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 8

                    PlainButton { text: qsTr("New"); flat: true; onClicked: win.guard("new") }
                    PlainButton { text: qsTr("Open"); flat: true; onClicked: win.guard("open") }
                    PlainButton { text: qsTr("Save"); flat: true; onClicked: backend.save() }
                    PlainButton { text: qsTr("Save as"); flat: true; onClicked: backend.saveAs() }

                    Label {
                        objectName: "docTitle"
                        Layout.leftMargin: 12
                        Layout.fillWidth: true
                        text: backend.fileName
                        elide: Text.ElideMiddle
                        font.pixelSize: 15
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                    }
                    Label {
                        visible: backend.dirty
                        text: qsTr("Unsaved")
                        font.pixelSize: 12
                        color: theme.accent
                    }

                    SegButton {
                        text: qsTr("Outline")
                        active: win.outlineOpen
                        flat: !active
                        tipText: qsTr("Show the headings") + "  F3"
                        onClicked: win.outlineOpen = !win.outlineOpen
                    }
                    SegButton {
                        text: qsTr("Settings")
                        active: win.inspectorOpen
                        flat: !active
                        tipText: qsTr("Show fonts, page and layers") + "  F4"
                        onClicked: win.inspectorOpen = !win.inspectorOpen
                    }
                    AccentButton {
                        objectName: "exportButton"
                        text: backend.exporting ? qsTr("Exporting…") : qsTr("Export")
                        enabled: !backend.exporting
                        onClicked: exportDialog.open()
                    }
                }
            }

            // ---- tabs -------------------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 40
                color: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.03))
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 4
                    ListView {
                        id: tabList
                        objectName: "tabList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        orientation: ListView.Horizontal
                        spacing: 4
                        model: tabs.tabs
                        boundsBehavior: Flickable.StopAtBounds
                        delegate: Rectangle {
                            required property int index
                            required property var modelData
                            width: 180
                            height: 32
                            y: 4
                            radius: theme.radius
                            color: index === tabs.currentIndex ? Qt.alpha(theme.accent, 0.25)
                                                              : Qt.alpha(theme.foreground, 0.06)
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 4
                                spacing: 4
                                Label {
                                    Layout.fillWidth: true
                                    text: (modelData.dirty ? "• " : "") + modelData.title
                                    elide: Text.ElideMiddle
                                    font.pixelSize: 13
                                }
                                ToolBtn {
                                    text: "✕"
                                    font.pixelSize: 11
                                    tip: qsTr("Close tab")
                                    onClicked: win.guardTab(index)
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                anchors.rightMargin: 34
                                onClicked: tabs.currentIndex = index
                            }
                        }
                    }
                    ToolBtn {
                        text: "+"
                        tip: qsTr("New tab") + "  Ctrl+T"
                        onClicked: tabs.newTab()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                OutlinePanel {
                    Layout.preferredWidth: 250
                    Layout.fillHeight: true
                    visible: win.outlineOpen
                    onJump: (line, page) => {
                        editorPane.goToLine(line)
                        if (page > 0) preview.goToPage(page)
                    }
                }

                SplitView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    orientation: Qt.Horizontal

                    EditorPane {
                        id: editorPane
                        SplitView.preferredWidth: 540
                        SplitView.minimumWidth: 340
                    }
                    PreviewPane {
                        id: preview
                        SplitView.fillWidth: true
                        SplitView.minimumWidth: 300
                    }
                }

                Inspector {
                    id: inspector
                    Layout.preferredWidth: 330
                    Layout.fillHeight: true
                    visible: win.inspectorOpen
                    onAddImage: win.addLayerAtPointer("image")
                    onAddText: win.addLayerAtPointer("text")
                    onDrawFrame: preview.frameMode = true
                    onAddPageStyle: backend.addPageStyle(preview.currentPage + 1)
                }
            }
        }

        Toast {
            id: toast
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 66
            z: 10
        }
    }

    ExportDialog { id: exportDialog }

    // Unsaved changes: Save, throw them away, or go back. Escape goes back.
    Dialog {
        id: leaveDialog
        objectName: "leaveDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Unsaved changes")
        standardButtons: Dialog.Save | Dialog.Discard | Dialog.Cancel
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection || Qt.alpha(theme.foreground, 0.2)
            radius: theme.radius
        }
        onAccepted: {
            if (backend.filePath !== "") {
                backend.save()
                if (!backend.dirty) win.run(win.pending)
            } else {
                // An untitled document is named first; the action waits for another go.
                backend.saveAs()
            }
        }
        onDiscarded: { close(); win.run(win.pending) }
        // A dialog sizes itself to its content's implicit size, not its width.
        Item {
            implicitWidth: 360
            implicitHeight: message.implicitHeight
            Label {
                id: message
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Save your changes to %1 first?").arg(backend.fileName)
            }
        }
    }

    Popup {
        id: helpDialog
        objectName: "helpDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 22
        width: 560
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection || Qt.alpha(theme.foreground, 0.2)
            radius: theme.radius
        }
        readonly property var keys: [
            [qsTr("New, open, save"), "Ctrl+N  Ctrl+O  Ctrl+S"],
            [qsTr("New tab"), "Ctrl+T"],
            [qsTr("Close tab"), "Ctrl+W"],
            [qsTr("Switch tabs"), "Ctrl+Tab  Ctrl+Shift+Tab"],
            [qsTr("Save as"), "Ctrl+Shift+S"],
            [qsTr("Export"), "Ctrl+E"],
            [qsTr("Bold, italic"), "Ctrl+B  Ctrl+I"],
            [qsTr("Strikethrough, code"), "Ctrl+Shift+X  Ctrl+Shift+C"],
            [qsTr("Link"), "Ctrl+K"],
            [qsTr("Text color"), "Ctrl+Shift+A"],
            [qsTr("Headings"), "Ctrl+1  Ctrl+2  Ctrl+3  Ctrl+0"],
            [qsTr("Bulleted, numbered list"), "Ctrl+Shift+8  Ctrl+Shift+7"],
            [qsTr("Quote"), "Ctrl+Shift+9"],
            [qsTr("Table of contents"), "Ctrl+Shift+T"],
            [qsTr("Table"), "Ctrl+Alt+T"],
            [qsTr("Image in the text"), "Ctrl+Shift+M"],
            [qsTr("Page break"), "Ctrl+Enter"],
            [qsTr("Outline, settings"), "F3  F4"],
            [qsTr("Zoom the pages"), "Ctrl+=  Ctrl+-  Ctrl+Alt+0"],
            [qsTr("This list"), "F1"],
            [qsTr("Quit"), "Ctrl+Q"]
        ]
        ColumnLayout {
            width: parent.width
            spacing: 6
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label { text: qsTr("Keyboard shortcuts"); font.pixelSize: 18; Layout.bottomMargin: 8 }
            Repeater {
                model: helpDialog.keys
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Label { Layout.fillWidth: true; text: modelData[0] }
                    Label { text: modelData[1]; color: Qt.alpha(theme.foreground, 0.7); font.family: "monospace" }
                }
            }
        }
    }

    Component.onCompleted: editorPane.focusEditor()
}
