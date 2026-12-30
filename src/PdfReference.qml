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
    function jump(index) { stopScrolling(); reader.goToLocation(index, Qt.point(0, 0), 0); }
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
    // Like a browser's PDF viewer: a mouse drag selects text and never pans
    // the page.
    Binding {
        target: root.table || null
        property: "acceptedButtons"
        value: Qt.NoButton
        when: !!root.table
    }
    // The page scrolls itself, as the editor does: Qt's Flickable turned a
    // touchpad swipe into a fraction of the distance and stopped dead when the
    // fingers lifted. A touchpad moves it pixel for pixel and glides after;
    // a mouse wheel eases to where it was sent.
    property real wheelTarget: -1
    property real fingerVelocity: 0
    property real lastFinger: 0
    function bounds() {
        const t = table;
        return { top: t.originY, bottom: Math.max(t.originY, t.originY + t.contentHeight - t.height),
                 left: t.originX, right: Math.max(t.originX, t.originX + t.contentWidth - t.width) };
    }
    function moveTo(y) {
        const b = bounds();
        table.contentY = Math.max(b.top, Math.min(b.bottom, y));
        return table.contentY;
    }
    function stopScrolling() { wheelTarget = -1; fingerVelocity = 0; ease.running = false; glide.running = false; }
    function scrollSideways(dx) {
        if (!table || fitting || !dx) return;
        const b = bounds();
        table.contentX = Math.max(b.left, Math.min(b.right, table.contentX + dx));
    }
    FrameAnimation {
        id: ease
        onTriggered: {
            if (!root.table || root.wheelTarget < 0) { running = false; return; }
            const gap = root.wheelTarget - root.table.contentY;
            if (Math.abs(gap) < 0.5) { root.moveTo(root.wheelTarget); root.wheelTarget = -1; running = false; return; }
            root.moveTo(root.table.contentY + gap * (1 - Math.exp(-frameTime / 0.05)));
        }
    }
    FrameAnimation {
        id: glide
        onTriggered: {
            if (!root.table) { running = false; return; }
            const before = root.table.contentY;
            const after = root.moveTo(before + root.fingerVelocity * frameTime);
            root.fingerVelocity *= Math.exp(-frameTime / 0.33);
            if (Math.abs(root.fingerVelocity) < 12 || after === before) { root.fingerVelocity = 0; running = false; }
        }
    }
    Timer { id: liftGuess; interval: 70; onTriggered: if (root.fingerVelocity) glide.running = true }
    Item {
        objectName: "pdfWheelLayer"
        anchors.fill: parent
        z: 5
        WheelHandler {
            target: null
            onWheel: event => {
                // Ctrl+wheel zooms, as everywhere in Corvus; the rest scrolls.
                event.accepted = true;
                if (event.modifiers & Qt.ControlModifier) {
                    if (root.ready && event.angleDelta.y) root.zoomBy(event.angleDelta.y > 0 ? 1.25 : 0.8);
                    return;
                }
                const t = root.table;
                if (!t) return;
                const sideways = event.modifiers & Qt.ShiftModifier;
                const pixels = event.pixelDelta;
                if (event.phase === Qt.ScrollEnd) {
                    liftGuess.stop();
                    if (Math.abs(root.fingerVelocity) > 60) glide.running = true;
                    return;
                }
                if (pixels.x || pixels.y) {
                    ease.running = false; glide.running = false; root.wheelTarget = -1;
                    if (sideways || Math.abs(pixels.x) > Math.abs(pixels.y)) root.scrollSideways(-(pixels.x || pixels.y));
                    if (!sideways && pixels.y) {
                        const now = Date.now(), dt = Math.max(1, now - root.lastFinger) / 1000;
                        root.lastFinger = now;
                        const v = Math.max(-9000, Math.min(9000, -pixels.y / dt));
                        root.fingerVelocity = dt > 0.1 ? v : root.fingerVelocity * 0.6 + v * 0.4;
                        root.moveTo(t.contentY - pixels.y);
                        // Some touchpads never say when the fingers lift.
                        if (event.phase === Qt.NoScrollPhase) liftGuess.restart();
                    }
                    return;
                }
                const notches = (sideways ? (event.angleDelta.y || event.angleDelta.x) : event.angleDelta.y) / 120;
                if (sideways) { root.scrollSideways(-notches * 60); return; }
                glide.running = false;
                root.fingerVelocity = 0;
                const b = root.bounds();
                const from = root.wheelTarget >= 0 ? root.wheelTarget : t.contentY;
                root.wheelTarget = Math.max(b.top, Math.min(b.bottom, from - notches * 110));
                ease.running = true;
            }
        }
        // A press anywhere ends a glide; the press itself goes on to the page.
        TapHandler { gesturePolicy: TapHandler.DragThreshold; onPressedChanged: if (pressed) root.stopScrolling() }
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
