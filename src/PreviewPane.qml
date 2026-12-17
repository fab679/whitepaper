import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Paper

// The pages as they will print. Click a layer to select it, drag to move it,
// Shift-drag to shift the picture inside its frame, corners to resize.
Rectangle {
    id: root
    color: Qt.tint(theme.background, Qt.alpha(theme.foreground, theme.light ? 0.07 : 0.10))

    property real zoom: 1
    property int currentPage: 0
    // Where the pointer is on the pages, for placing a new layer under it.
    property int hoverPage: -1
    property real hoverX: 0.5
    property real hoverY: 0.5
    // While set, dragging on a page draws a frame for a new image layer.
    property bool frameMode: false
    readonly property real fitWidth: Math.min(Math.max(240, width - 56), 900)
    readonly property real pageWidth: fitWidth * zoom
    readonly property real pageHeight: pageWidth * backend.pageAspect

    function goToPage(page) {
        list.positionViewAtIndex(Math.max(0, Math.min(page - 1, backend.pageCount - 1)), ListView.Beginning)
    }
    function zoomBy(factor) { zoom = Math.max(0.4, Math.min(2.5, zoom * factor)) }
    // The middle of what is visible when the pointer isn't over a page.
    function placement() {
        if (hoverPage >= 0)
            return { page: hoverPage + 1, x: hoverX, y: hoverY }
        const p = Math.max(0, Math.min(currentPage, backend.pageCount - 1))
        return { page: p + 1, x: 0.5, y: 0.5 }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.frameMode
        onActivated: root.frameMode = false
    }

    ListView {
        id: list
        objectName: "pages"
        anchors.fill: parent
        clip: true
        model: backend.pageCount
        spacing: 22
        topMargin: 24
        bottomMargin: 80
        contentWidth: Math.max(width, root.pageWidth + 56)
        flickableDirection: Flickable.AutoFlickDirection
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        ScrollBar.horizontal: ScrollBar {}
        onContentYChanged: root.currentPage = Math.max(0, indexAt(contentX + width / 2, contentY + height / 3))
        onCountChanged: root.currentPage = Math.min(root.currentPage, Math.max(0, count - 1))

        // Ctrl + wheel zooms; the plain wheel scrolls.
        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            onWheel: event => root.zoomBy(event.angleDelta.y > 0 ? 1.1 : 1 / 1.1)
        }

        delegate: Item {
            id: slot
            required property int index
            // Inside PageView, `backend` would name its own property, so the
            // application's is handed in from out here.
            readonly property QtObject app: backend
            width: list.contentWidth
            height: root.pageHeight

            // A page and a hint of shadow under it.
            Rectangle {
                x: (parent.width - root.pageWidth) / 2 + 2
                y: 3
                width: root.pageWidth
                height: root.pageHeight
                color: Qt.rgba(0, 0, 0, theme.light ? 0.18 : 0.45)
                radius: 1
            }
            PageView {
                id: view
                objectName: "page" + slot.index
                x: (parent.width - root.pageWidth) / 2
                width: root.pageWidth
                height: root.pageHeight
                backend: slot.app
                page: slot.index

                HoverHandler {
                    id: hover
                    onHoveredChanged: if (!hovered && root.hoverPage === slot.index) root.hoverPage = -1
                    onPointChanged: {
                        if (!hovered) return
                        root.hoverPage = slot.index
                        root.hoverX = point.position.x / view.width
                        root.hoverY = point.position.y / view.height
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: !root.frameMode
                    property real lastX
                    property real lastY
                    property bool dragging: false
                    property bool panning: false
                    cursorShape: dragging ? Qt.ClosedHandCursor : Qt.ArrowCursor
                    onPressed: mouse => {
                        const hit = backend.layerAt(slot.index, mouse.x / width, mouse.y / height)
                        backend.selectedLayer = hit
                        const kind = hit >= 0 && backend.layers[hit] ? backend.layers[hit].kind : ""
                        panning = (mouse.modifiers & Qt.ShiftModifier) !== 0 && kind === "image"
                        dragging = hit >= 0
                        lastX = mouse.x
                        lastY = mouse.y
                        // Holding a layer locks the pages; bare paper still scrolls.
                        list.interactive = hit < 0
                        mouse.accepted = hit >= 0
                    }
                    onPositionChanged: mouse => {
                        if (!dragging) return
                        if (panning)
                            backend.panLayer(backend.selectedLayer, (mouse.x - lastX) / width, (mouse.y - lastY) / height)
                        else
                            backend.moveLayer(backend.selectedLayer, (mouse.x - lastX) / width, (mouse.y - lastY) / height)
                        lastX = mouse.x
                        lastY = mouse.y
                    }
                    onReleased: { dragging = false; panning = false; list.interactive = true }
                    onCanceled: { dragging = false; panning = false; list.interactive = true }
                }
                MouseArea {
                    id: drawMouse
                    anchors.fill: parent
                    enabled: root.frameMode
                    cursorShape: Qt.CrossCursor
                    property real sx: 0
                    property real sy: 0
                    property real cx: 0
                    property real cy: 0
                    property bool drawing: false
                    onPressed: mouse => {
                        sx = mouse.x / width
                        sy = mouse.y / height
                        cx = sx
                        cy = sy
                        drawing = true
                        list.interactive = false
                    }
                    onPositionChanged: mouse => {
                        cx = Math.max(0, Math.min(1, mouse.x / width))
                        cy = Math.max(0, Math.min(1, mouse.y / height))
                    }
                    onReleased: {
                        drawing = false
                        list.interactive = true
                        const x = Math.min(sx, cx), y = Math.min(sy, cy)
                        const w = Math.abs(cx - sx), h = Math.abs(cy - sy)
                        if (w > 0.02 && h > 0.02)
                            backend.addImageLayerAtRect(x, y, w, h, slot.index + 1)
                        root.frameMode = false
                    }
                    onCanceled: {
                        drawing = false
                        list.interactive = true
                        root.frameMode = false
                    }
                }
                Rectangle {
                    visible: drawMouse.drawing
                    x: Math.min(drawMouse.sx, drawMouse.cx) * view.width
                    y: Math.min(drawMouse.sy, drawMouse.cy) * view.height
                    width: Math.abs(drawMouse.cx - drawMouse.sx) * view.width
                    height: Math.abs(drawMouse.cy - drawMouse.sy) * view.height
                    color: Qt.alpha(theme.accent, 0.15)
                    border.width: 1
                    border.color: theme.accent
                }
            }

            // Corner handles for the selected layer on this page. They live in
            // the layer's own rotated frame, so a drag resizes along its axes.
            Item {
                id: handles
                property var box: {
                    backend.layers
                    return backend.selectedLayer >= 0 ? backend.layerRect(backend.selectedLayer) : null
                }
                property real angle: backend.selectedLayer >= 0 && backend.layers[backend.selectedLayer] ? backend.layers[backend.selectedLayer].rotation : 0
                property var dragStart: null
                visible: !root.frameMode && box !== null && box.h > 0 && backend.selectedLayer >= 0
                         && backend.layerOnPage(backend.selectedLayer, slot.index)
                x: view.x + (box ? box.x * view.width : 0)
                y: box ? box.y * view.height : 0
                width: box ? box.w * view.width : 0
                height: box ? box.h * view.height : 0
                rotation: angle
                transformOrigin: Item.Center

                // 0-3 corners, 4 top, 5 bottom, 6 left, 7 right.
                function applyResize(handle, lx, ly) {
                    if (!dragStart) return
                    let x = dragStart.x, y = dragStart.y, w = dragStart.w, h = dragStart.h
                    if (handle === 0 || handle === 2 || handle === 6) { x += lx; w -= lx }
                    else if (handle === 1 || handle === 3 || handle === 7) { w += lx }
                    if (handle === 0 || handle === 1 || handle === 4) { y += ly; h -= ly }
                    else if (handle === 2 || handle === 3 || handle === 5) { h += ly }
                    backend.setLayerRect(backend.selectedLayer, x, y, Math.max(0.02, w), Math.max(0.02, h))
                }

                Repeater {
                    model: 8
                    delegate: Rectangle {
                        required property int index
                        width: 14
                        height: 14
                        radius: 4
                        color: theme.accent
                        border.width: 2
                        border.color: "white"
                        x: (index === 1 || index === 3 ? handles.width : (index === 4 || index === 5 ? handles.width / 2 : (index === 7 ? handles.width : 0))) - 7
                        y: (index >= 2 && index <= 3 ? handles.height : (index === 5 ? handles.height : (index === 6 || index === 7 ? handles.height / 2 : 0))) - 7

                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -9
                            cursorShape: index === 6 || index === 7 ? Qt.SizeHorCursor : (index === 4 || index === 5 ? Qt.SizeVerCursor : (index === 0 || index === 3 ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor))
                            property real lastX: 0
                            property real lastY: 0
                            property real accX: 0
                            property real accY: 0
                            onPressed: mouse => {
                                handles.dragStart = { x: handles.box.x, y: handles.box.y, w: handles.box.w, h: handles.box.h }
                                lastX = mouse.x
                                lastY = mouse.y
                                accX = 0
                                accY = 0
                                list.interactive = false
                                mouse.accepted = true
                            }
                            onPositionChanged: mouse => {
                                accX += (mouse.x - lastX) / view.width
                                accY += (mouse.y - lastY) / view.height
                                lastX = mouse.x
                                lastY = mouse.y
                                handles.applyResize(index, accX, accY)
                            }
                            onReleased: { handles.dragStart = null; list.interactive = true }
                            onCanceled: { handles.dragStart = null; list.interactive = true }
                        }
                    }
                }
            }
        }
    }

    // While a frame is being drawn, what to do and a way out.
    Rectangle {
        visible: root.frameMode
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 12
        radius: Math.max(theme.radius, 8)
        color: theme.colors.selection || Qt.alpha(theme.foreground, 0.16)
        implicitWidth: frameBar.implicitWidth + 16
        implicitHeight: 38
        RowLayout {
            id: frameBar
            anchors.centerIn: parent
            spacing: 8
            Label {
                text: qsTr("Draw a frame on the page for the picture")
                font.pixelSize: 13
            }
            ToolBtn { text: qsTr("Cancel"); onClicked: root.frameMode = false }
        }
    }

    // Page position and zoom, floating at the bottom.
    Rectangle {
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottomMargin: 14
        radius: Math.max(theme.radius, 8)
        color: theme.colors.selection || Qt.alpha(theme.foreground, 0.16)
        implicitWidth: bar.implicitWidth + 16
        implicitHeight: 38
        RowLayout {
            id: bar
            anchors.centerIn: parent
            spacing: 2
            ToolBtn { text: "−"; tip: qsTr("Zoom out") + "  Ctrl+-"; onClicked: root.zoomBy(1 / 1.15) }
            Label {
                objectName: "pageIndicator"
                Layout.minimumWidth: 96
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Page %1 of %2").arg(Math.min(root.currentPage + 1, backend.pageCount)).arg(backend.pageCount)
                font.pixelSize: 13
            }
            ToolBtn { text: "+"; tip: qsTr("Zoom in") + "  Ctrl+="; onClicked: root.zoomBy(1.15) }
            ToolBtn { text: qsTr("Fit"); tip: qsTr("Fit the page to the width") + "  Ctrl+Alt+0"; onClicked: root.zoom = 1 }
        }
    }
}
