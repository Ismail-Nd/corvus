import QtQuick
import QtQuick.Pdf

Item {
    id: root
    objectName: "pdfReference"
    readonly property bool ready: pdf.status === PdfDocument.Ready && pages > 0
    readonly property bool failed: pdf.status === PdfDocument.Error || pdf.status === PdfDocument.Null
                                   || (pdf.status === PdfDocument.Ready && !pages)
    readonly property int pages: pdf.pageCount
    readonly property int page: Math.max(0, reader.currentPage)
    // PdfMultiPageView exposes page navigation but not the scroll offset.
    readonly property var table: reader.children.find(child => child instanceof TableView)
    // The selection can be on a different page than the navigator's current page.
    readonly property var selection: {
        if (!reader.selectedText || !table) return null;
        for (let row = Math.max(0, table.topRow); row <= table.bottomRow; ++row) {
            const cell = table.itemAtCell(0, row);
            if (cell && cell.selection && cell.selection.text === reader.selectedText)
                return cell.selection;
        }
        return null;
    }
    readonly property string selectedText: selection ? selection.text : ""
    readonly property int selectionPage: selection ? selection.page : page
    readonly property point selectionEnd: {
        if (!selection) return Qt.point(0, 0);
        const scroll = table.contentY + table.contentX;
        return selection.mapToItem(root, selection.to);
    }
    property bool initialized: false
    property bool fitting: true
    property var saved: ({})
    function open(url, state) {
        saved = state;
        pdf.source = url;
    }
    function fit() {
        fitting = true;
        reader.renderScale = Math.max(0.1, (width - 16) / Math.max(1, pdf.maxPageWidth));
    }
    function zoomBy(ratio) {
        fitting = false;
        reader.renderScale = Math.max(0.1, Math.min(10, reader.renderScale * ratio));
    }
    // PdfMultiPageView owns the PdfSearchModel, page highlights and result navigator.
    property alias searchString: reader.searchString
    readonly property int matchCount: reader.searchModel.count
    readonly property int matchIndex: reader.searchModel.currentResult
    function moveSearch(direction) {
        if (matchCount)
            reader.searchModel.currentResult = (matchIndex + direction + matchCount) % matchCount;
    }
    function jump(index) { reader.goToLocation(index, Qt.point(0, 0), 0); }
    function copy() { reader.copySelectionToClipboard(); }
    function position() {
        const row = table ? Math.max(0, table.topRow) : page;
        const cell = table ? table.itemAtCell(0, row) : null;
        return { pages: pages, page: cell ? row : page, zoom: fitting ? 0 : reader.renderScale,
                 x: cell ? (table.contentX - cell.x) / reader.renderScale : 0,
                 y: cell ? (table.contentY - cell.y) / reader.renderScale : 0 };
    }
    // Refit once a window resize pauses: re-rendering every page for each
    // pixel of a drag made resizing stutter.
    onWidthChanged: if (ready && fitting) refit.restart()
    Timer { id: refit; interval: 90; onTriggered: if (root.ready && root.fitting) root.fit() }
    onReadyChanged: if (ready) Qt.callLater(restore)
    function restore() {
        if (!ready) return;
        fitting = !saved.zoom;
        if (fitting) fit();
        else reader.renderScale = saved.zoom;
        if (saved.page || saved.x || saved.y)
            reader.goToLocation(Math.min(saved.page || 0, pages - 1),
                                Qt.point(Math.max(0, saved.x || 0), Math.max(0, saved.y || 0)), 0);
        initialized = true;
    }

    // Qt adds scrollbar space to the page delegate and a left inset to the table.
    // Center that delegate in the viewport while fitted, including after jumps.
    Binding {
        target: root.table || null
        property: "contentX"
        when: root.fitting && !!root.table && root.table.contentWidth > 0
        value: root.table ? (root.table.contentWidth - root.width) / 2 + root.table.x : 0
        restoreMode: Binding.RestoreNone
    }
    // Like a browser's PDF viewer: dragging selects text and never pans the
    // page; the wheel and touchpad scroll it. A dragging Flickable took every
    // drag that went down a line, so text could only be selected sideways.
    Binding {
        target: root.table || null
        property: "interactive"
        value: false
        when: !!root.table
    }
    property real wheelTarget: -1
    function scrollBy(dx, dy, smooth) {
        const t = table;
        if (!t) return;
        const maxY = Math.max(t.originY, t.originY + t.contentHeight - t.height);
        const maxX = Math.max(t.originX, t.originX + t.contentWidth - t.width);
        if (dx && !fitting)
            t.contentX = Math.max(t.originX, Math.min(maxX, t.contentX + dx));
        if (!dy) return;
        const from = smooth && wheelTarget >= 0 ? wheelTarget : t.contentY;
        const to = Math.max(t.originY, Math.min(maxY, from + dy));
        if (smooth) {
            wheelTarget = to;
            glide.running = true;
        } else {
            wheelTarget = -1;
            glide.running = false;
            t.contentY = to;
        }
    }
    FrameAnimation {
        id: glide
        onTriggered: {
            const t = root.table;
            if (!t || root.wheelTarget < 0) { running = false; return; }
            const gap = root.wheelTarget - t.contentY;
            if (Math.abs(gap) < 0.5) {
                t.contentY = root.wheelTarget;
                root.wheelTarget = -1;
                running = false;
                return;
            }
            // Ease out over ~120 ms regardless of the frame rate.
            t.contentY += gap * (1 - Math.exp(-frameTime / 0.045));
        }
    }
    WheelHandler {
        target: null
        acceptedModifiers: Qt.NoModifier
        onWheel: event => {
            const pixels = event.pixelDelta;
            if (pixels.x || pixels.y)
                root.scrollBy(-pixels.x, -pixels.y, false);
            else
                root.scrollBy(-event.angleDelta.x / 120 * 60, -event.angleDelta.y / 120 * 100, true);
            event.accepted = true;
        }
    }
    WheelHandler {
        target: null
        acceptedModifiers: Qt.ShiftModifier
        onWheel: event => {
            root.scrollBy(-(event.angleDelta.y || event.angleDelta.x) / 120 * 60, 0, false);
            event.accepted = true;
        }
    }
    PdfDocument { id: pdf }
    PdfMultiPageView {
        id: reader
        anchors.fill: parent
        clip: true
        document: pdf
        // Show that the page text can be selected.
        HoverHandler { cursorShape: Qt.IBeamCursor }
    }
}
