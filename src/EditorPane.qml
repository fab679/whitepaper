import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs
import Paper

// The Markdown, styled as it is typed. Every format is a Markdown edit in the
// text itself, so nothing here is hidden from the file.
Rectangle {
    id: root
    color: theme.background

    readonly property alias editor: editor
    readonly property bool typing: editor.activeFocus

    // ---- editing helpers ------------------------------------------------------

    function focusEditor() { editor.forceActiveFocus() }

    function lineBounds(position) {
        const t = editor.text
        const start = t.lastIndexOf("\n", position - 1) + 1
        let end = t.indexOf("\n", position)
        if (end < 0) end = t.length
        return { start: start, end: end }
    }

    // Wraps the selection in markers, or takes them off if it is already
    // wrapped. With nothing selected, it leaves the cursor between a new pair.
    function wrap(before, after) {
        if (after === undefined) after = before
        const s = editor.selectionStart
        const e = editor.selectionEnd
        if (s === e) {
            editor.insert(s, before + after)
            editor.cursorPosition = s + before.length
        } else {
            const picked = editor.getText(s, e)
            const outerBefore = editor.getText(Math.max(0, s - before.length), s)
            const outerAfter = editor.getText(e, e + after.length)
            if (outerBefore === before && outerAfter === after) {
                editor.remove(e, e + after.length)
                editor.remove(s - before.length, s)
                editor.select(s - before.length, e - before.length)
            } else if (picked.length >= before.length + after.length && picked.startsWith(before) && picked.endsWith(after)) {
                editor.remove(s, e)
                editor.insert(s, picked.substring(before.length, picked.length - after.length))
                editor.select(s, e - before.length - after.length)
            } else {
                editor.remove(s, e)
                editor.insert(s, before + picked + after)
                editor.select(s + before.length, s + before.length + picked.length)
            }
        }
        editor.forceActiveFocus()
    }

    // Runs `change` on each selected line and puts the result back in one edit.
    function mapLines(change) {
        const first = lineBounds(editor.selectionStart).start
        const last = lineBounds(editor.selectionEnd > editor.selectionStart ? editor.selectionEnd - 1 : editor.selectionEnd).end
        const lines = editor.getText(first, last).split("\n")
        const result = lines.map(change).join("\n")
        if (result === lines.join("\n")) return
        editor.remove(first, last)
        editor.insert(first, result)
        editor.cursorPosition = first + result.length
        editor.forceActiveFocus()
    }

    function setHeading(level) {
        mapLines(line => {
            const plain = line.replace(/^\s{0,3}#{1,6}\s+/, "")
            return level > 0 ? "#".repeat(level) + " " + plain : plain
        })
    }

    function toggleList(ordered) {
        const marker = ordered ? /^(\s*)\d+[.)]\s+/ : /^(\s*)[-*+]\s+/
        let all = true
        const lines = editor.getText(lineBounds(editor.selectionStart).start,
                                     lineBounds(editor.selectionEnd).end).split("\n")
        lines.forEach(l => { if (l.trim() !== "" && !marker.test(l)) all = false })
        let n = 0
        mapLines(line => {
            if (line.trim() === "") return line
            const bare = line.replace(/^(\s*)([-*+]|\d+[.)])\s+/, "$1")
            if (all) return bare
            return ordered ? bare.replace(/^(\s*)/, "$1" + (++n) + ". ") : bare.replace(/^(\s*)/, "$1- ")
        })
    }

    function toggleQuote() {
        const lines = editor.getText(lineBounds(editor.selectionStart).start,
                                     lineBounds(editor.selectionEnd).end).split("\n")
        const all = lines.every(l => l.trim() === "" || /^\s*>/.test(l))
        mapLines(line => line.trim() === "" ? line : (all ? line.replace(/^(\s*)>\s?/, "$1") : "> " + line))
    }

    function insertBlock(snippet) {
        const p = editor.cursorPosition
        const t = editor.text
        const before = p === 0 ? "" : (t.charAt(p - 1) === "\n" ? (p > 1 && t.charAt(p - 2) === "\n" ? "" : "\n") : "\n\n")
        const after = t.charAt(p) === "\n" ? "\n" : "\n\n"
        editor.insert(p, before + snippet + after)
        editor.cursorPosition = p + (before + snippet + after).length
        editor.forceActiveFocus()
    }

    function insertLink() {
        const s = editor.selectionStart
        const e = editor.selectionEnd
        const label = s === e ? qsTr("link text") : editor.getText(s, e)
        editor.remove(s, e)
        editor.insert(s, "[" + label + "](https://)")
        const urlStart = s + label.length + 3
        editor.select(urlStart, urlStart + 8)
        editor.forceActiveFocus()
    }

    // Colors the selection: a span for one line, a range for several.
    // Line markers (`##`, `>`, list bullets) stay outside the span, so a
    // heading keeps its size and a list keeps its bullets.
    function colorSelection(c) {
        const s = "" + c
        const hex = "#" + s.substr(s.length - 6).toLowerCase()
        colorBtn.swatch = hex
        const start = editor.selectionStart
        const end = editor.selectionEnd
        if (start === end) {
            const b = lineBounds(start)
            const m = /^(\s{0,3}(#{1,6}\s+|>\s*|(?:[-*+]|\d+[.)])\s+))/.exec(editor.getText(b.start, b.end))
            let at = start
            if (m && start <= b.start + m[1].length)
                at = b.start + m[1].length
            const label = qsTr("colored text")
            editor.insert(at, "{{" + hex + "|" + label + "}}")
            editor.select(at + hex.length + 3, at + hex.length + 3 + label.length)
        } else {
            const picked = editor.getText(start, end)
            editor.remove(start, end)
            if (picked.indexOf("\n") >= 0) {
                const wrapped = "{color:" + hex + "}\n" + picked + "\n{/color}"
                editor.insert(start, wrapped)
                editor.select(start, start + wrapped.length)
            } else {
                const m = /^(\s{0,3}(#{1,6}\s+|>\s*|(?:[-*+]|\d+[.)])\s+))/.exec(picked)
                const e = /(\s+#+\s*)$/.exec(picked)
                let pre = "", post = "", core = picked
                if (m) { pre = m[1]; core = core.substring(pre.length) }
                if (e && e[1].length < core.length) { post = e[1]; core = core.substring(0, core.length - post.length) }
                const wrapped = core.trim() === "" ? pre + "{{" + hex + "|" + qsTr("colored text") + "}}" + post
                                                   : pre + "{{" + hex + "|" + core + "}}" + post
                editor.insert(start, wrapped)
                editor.select(start, start + wrapped.length)
            }
        }
        editor.forceActiveFocus()
    }

    function insertTable() {
        insertBlock("| " + qsTr("Column A") + " | " + qsTr("Column B") + " | " + qsTr("Column C") + " |\n"
                    + "|:---------|:---------|:---------|\n|          |          |          |\n|          |          |          |")
    }

    // Enter in a list starts the next item; Enter on an empty item ends the list.
    function continueList() {
        const b = lineBounds(editor.cursorPosition)
        const line = editor.getText(b.start, b.end)
        const m = /^(\s*)([-*+]|\d+[.)]|>)\s+(.*)$/.exec(line)
        if (m && editor.cursorPosition >= b.start + m[0].length - m[3].length) {
            if (m[3].trim() === "") {
                editor.remove(b.start, b.end)
                return true
            }
            let marker = m[2]
            if (/^\d/.test(marker)) marker = (parseInt(marker) + 1) + marker.charAt(marker.length - 1)
            editor.insert(editor.cursorPosition, "\n" + m[1] + marker + " ")
            return true
        }
        if (/^\s*([-*+]|\d+[.)]|>)\s+/.test(line)) return false
        // A plain indented line keeps its indent; a whitespace-only line is cleaned.
        if (line.trim() === "" && line.length > 0) {
            if (editor.cursorPosition > b.start) editor.remove(b.start, editor.cursorPosition)
            return false
        }
        const indent = /^(\s+)\S/.exec(line)
        if (indent) {
            editor.insert(editor.cursorPosition, "\n" + indent[1])
            return true
        }
        return false
    }

    // Tab and Shift+Tab move any line by two spaces; a selection moves together.
    function indentLine(by) {
        if (editor.selectionStart === editor.selectionEnd) {
            const b = lineBounds(editor.cursorPosition)
            const line = editor.getText(b.start, b.end)
            if (by > 0) {
                editor.insert(b.start, "  ")
            } else if (line.startsWith("  ")) {
                editor.remove(b.start, b.start + 2)
            } else if (line.startsWith("\t") || line.startsWith(" ")) {
                editor.remove(b.start, b.start + 1)
            }
            editor.forceActiveFocus()
            return true
        }
        if (by > 0) {
            mapLines(line => line.trim() === "" ? line : "  " + line)
        } else {
            mapLines(line => line.startsWith("  ") ? line.substring(2)
                                                   : (line.startsWith("\t") || line.startsWith(" ") ? line.substring(1) : line))
        }
        return true
    }

    function goToLine(line) {
        let pos = 0
        const t = editor.text
        for (let i = 0; i < line; ++i) pos = t.indexOf("\n", pos) + 1
        editor.cursorPosition = pos
        editor.forceActiveFocus()
        const r = editor.positionToRectangle(pos)
        flick.contentY = Math.max(0, Math.min(r.y - 60, flick.contentHeight - flick.height))
    }

    Connections {
        target: backend
        function onDocumentLoaded() {
            editor.loading = true
            editor.text = backend.text
            editor.loading = false
            editor.cursorPosition = 0
            flick.contentY = 0
        }
        function onInsertRequested(markdown) {
            editor.insert(editor.cursorPosition, markdown)
            editor.forceActiveFocus()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // The format bar wraps onto a second line in a narrow pane rather than clipping.
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: formats.implicitHeight + 12
            color: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.04))
            Flow {
                id: formats
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 8
                spacing: 2
                ToolBtn { text: "B"; strong: true; tip: qsTr("Bold") + "  Ctrl+B"; onClicked: root.wrap("**") }
                ToolBtn { text: "I"; slanted: true; tip: qsTr("Italic") + "  Ctrl+I"; onClicked: root.wrap("*") }
                ToolBtn { text: "S"; font.strikeout: true; tip: qsTr("Strikethrough") + "  Ctrl+Shift+X"; onClicked: root.wrap("~~") }
                ToolBtn { text: "</>"; font.family: "monospace"; font.pixelSize: 12; tip: qsTr("Code") + "  Ctrl+Shift+C"; onClicked: root.wrap("`") }
                ToolBtn { text: qsTr("Link"); tip: qsTr("Link") + "  Ctrl+K"; onClicked: root.insertLink() }
                ToolBtn {
                    id: colorBtn
                    text: "A"
                    strong: true
                    property color swatch: theme.accent
                    tip: qsTr("Text color") + "  Ctrl+Shift+A"
                    onClicked: colorDialog.open()
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.leftMargin: 7
                        anchors.rightMargin: 7
                        anchors.bottomMargin: 5
                        height: 3
                        radius: 1.5
                        color: colorBtn.swatch
                    }
                }
                Rectangle { width: 1; height: 20; color: Qt.alpha(theme.foreground, 0.15); anchors.verticalCenter: undefined }
                ToolBtn { text: "H1"; strong: true; tip: qsTr("Heading 1") + "  Ctrl+1"; onClicked: root.setHeading(1) }
                ToolBtn { text: "H2"; strong: true; tip: qsTr("Heading 2") + "  Ctrl+2"; onClicked: root.setHeading(2) }
                ToolBtn { text: "H3"; strong: true; tip: qsTr("Heading 3") + "  Ctrl+3"; onClicked: root.setHeading(3) }
                Rectangle { width: 1; height: 20; color: Qt.alpha(theme.foreground, 0.15) }
                ToolBtn { text: "•"; tip: qsTr("Bulleted list") + "  Ctrl+Shift+8"; onClicked: root.toggleList(false) }
                ToolBtn { text: "1."; tip: qsTr("Numbered list") + "  Ctrl+Shift+7"; onClicked: root.toggleList(true) }
                ToolBtn { text: "“"; font.pixelSize: 18; tip: qsTr("Quote") + "  Ctrl+Shift+9"; onClicked: root.toggleQuote() }
                Rectangle { width: 1; height: 20; color: Qt.alpha(theme.foreground, 0.15) }
                ToolBtn { text: qsTr("Table"); tip: qsTr("Insert a table") + "  Ctrl+Alt+T"; onClicked: root.insertTable() }
                ToolBtn { text: qsTr("Image"); tip: qsTr("Insert an image into the text") + "  Ctrl+Shift+M"; onClicked: backend.insertImage() }
                ToolBtn { text: qsTr("Contents"); tip: qsTr("Insert a table of contents") + "  Ctrl+Shift+T"; onClicked: root.insertBlock("[TOC]") }
                ToolBtn { text: qsTr("Page break"); tip: qsTr("Start a new page here") + "  Ctrl+Enter"; onClicked: root.insertBlock("{pagebreak}") }
            }
        }

        Flickable {
            id: flick
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: editor.height + 80
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            function ensureVisible(r) {
                if (contentY >= r.y) contentY = r.y - 24
                else if (contentY + height <= r.y + r.height) contentY = r.y + r.height - height + 48
            }

            TextEdit {
                id: editor
                objectName: "editor"
                // The first, empty textChanged a TextEdit sends while it is created must
                // not reach the document; `ready` stays false until the text is in.
                property bool loading: false
                property bool ready: false
                x: 28
                y: 24
                width: flick.width - 56
                wrapMode: TextEdit.Wrap
                selectByMouse: true
                persistentSelection: true
                textFormat: TextEdit.PlainText
                color: theme.foreground
                selectionColor: theme.accent
                selectedTextColor: theme.accentForeground
                font.family: backend.settings.bodyFont
                font.pixelSize: 17
                // Space for the lines that large headings add, and a rule for the cursor.
                cursorDelegate: Rectangle { width: 2; color: theme.accent }
                onCursorRectangleChanged: flick.ensureVisible(cursorRectangle)
                onTextChanged: if (ready && !loading) backend.setText(text)
                Component.onCompleted: {
                    loading = true
                    text = backend.text
                    loading = false
                    ready = true
                }

                Keys.onPressed: event => {
                    const plain = !(event.modifiers & (Qt.ControlModifier | Qt.ShiftModifier | Qt.AltModifier))
                    if (plain && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                            && selectionStart === selectionEnd && root.continueList())
                        event.accepted = true
                    else if (plain && event.key === Qt.Key_Tab && root.indentLine(1))
                        event.accepted = true
                    else if (event.key === Qt.Key_Backtab && root.indentLine(-1))
                        event.accepted = true
                }

                Text {
                    visible: editor.length === 0
                    text: qsTr("Start writing. Markdown works as you type.")
                    color: Qt.alpha(theme.foreground, 0.35)
                    font: editor.font
                }

                MarkdownHighlighter {
                    document: editor.textDocument
                    accent: theme.accent
                    dim: Qt.alpha(theme.foreground, 0.4)
                    ink: theme.foreground
                    codeBackground: Qt.alpha(theme.foreground, 0.09)
                    headingFont: backend.settings.headingFont
                }

                // Right-clicks open the menu; anything else reaches the text.
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onClicked: mouse => editMenu.popup()
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 28
            color: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.04))
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 14
                Label {
                    objectName: "words"
                    text: qsTr("%Ln words", "", backend.wordCount)
                    font.pixelSize: 12
                    color: Qt.alpha(theme.foreground, 0.6)
                }
                Label {
                    text: qsTr("%Ln pages", "", backend.pageCount)
                    font.pixelSize: 12
                    color: Qt.alpha(theme.foreground, 0.6)
                }
                Item { Layout.fillWidth: true }
            }
        }
    }

    function openColor() { colorDialog.open() }

    ColorDialog {
        id: colorDialog
        title: qsTr("Text color")
        onAccepted: root.colorSelection(selectedColor)
    }

    Menu {
        id: editMenu
        MenuItem { text: qsTr("Cut"); enabled: editor.selectedText !== ""; onTriggered: editor.cut() }
        MenuItem { text: qsTr("Copy"); enabled: editor.selectedText !== ""; onTriggered: editor.copy() }
        MenuItem { text: qsTr("Paste"); onTriggered: editor.paste() }
        MenuSeparator {}
        MenuItem { text: qsTr("Bold"); onTriggered: root.wrap("**") }
        MenuItem { text: qsTr("Italic"); onTriggered: root.wrap("*") }
        MenuItem { text: qsTr("Link"); onTriggered: root.insertLink() }
        MenuItem { text: qsTr("Text color"); onTriggered: colorDialog.open() }
    }
}
