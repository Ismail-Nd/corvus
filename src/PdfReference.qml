import QtQuick
import QtQuick.Controls
import QtQuick.Pdf
import Corvus.Editor 1.0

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
    // The characters the drag covers, by index, so a link can name them:
    // {page, start, end, text, bands}. The drag's points are pixels on the
    // page; the text helper wants points.
    readonly property var picked: {
        const s = selection;
        if (!s || !ready) return null;
        const k = s.renderScale || reader.renderScale;
        const result = passages.select(s.page, Qt.point(s.from.x / k, s.from.y / k), Qt.point(s.to.x / k, s.to.y / k));
        return result.text ? result : null;
    }
    readonly property string selectedText: picked ? picked.text : selection ? selection.text : ""
    readonly property int selectionPage: selection ? selection.page : page
    // Under the end of the selection's last line, for the selection toolbar.
    readonly property point selectionEnd: {
        if (!selection) return Qt.point(0, 0);
        layoutTick;
        const last = picked && picked.bands.length ? picked.bands[picked.bands.length - 1] : null;
        const origin = last ? pageOrigin(picked.page) : null;
        if (origin) return Qt.point(origin.x + last.right * origin.k, origin.y + (last.bottom + 2) * origin.k);
        return selection.mapToItem(root, selection.to);
    }
    function clearSelection() {
        if (selection) selection.clear();
    }

    // Passages the vault's notes link to, drawn over the page in their colour.
    property string vault
    readonly property var colors: ({ yellow: "#ffd400", green: "#5fb236", blue: "#2ea8e5",
                                     pink: "#ff6f91", purple: "#a28ae5" })
    function colorOf(name) { return colors[name] || colors.yellow; }
    PdfText { id: passages; source: pdf.source; vault: root.vault }
    function rescan() { passages.rescan(); }
    function appendHighlight(markdown) { return passages.appendHighlight(markdown); }
    // Marks added here before their note is saved, so they show at once.
    property var localMarks: []
    function addMark(mark) {
        const range = passages.range(mark.page - 1, mark.start, mark.end);
        localMarks = localMarks.concat([Object.assign({ pageIndex: mark.page - 1, bands: range.bands,
                                                        text: range.text, position: -1 }, mark)]);
    }
    readonly property var marks: {
        const saved = passages.marks;
        const same = (a, b) => a.pageIndex === b.pageIndex && a.start === b.start && a.end === b.end;
        return saved.concat(localMarks.filter(local => !saved.some(mark => same(mark, local))));
    }
    // The notes that cite the passage at index's range.
    function citing(mark) {
        return marks.filter(other => other.pageIndex === mark.pageIndex
                            && other.start < mark.end && mark.start < other.end);
    }
    signal markTapped(var mark, point at)
    // Where a page's top left corner is in this item, and its pixels per
    // point; null while the page is off screen.
    property int layoutTick: 0
    // Qt's page delegate selects text only for a mouse or stylus, but Qt on
    // Wayland reports a laptop's pointer as a touchpad, so dragging selected
    // nothing there. Let the touchpad select too.
    onLayoutTickChanged: acceptTouchpad()
    function acceptTouchpad() {
        if (!table) return;
        for (let row = Math.max(0, table.topRow); row <= table.bottomRow; ++row) {
            const cell = table.itemAtCell(0, row);
            const paper = cell && cell.selection ? cell.selection.parent : null;
            if (!paper) continue;
            for (const handler of paper.data) {
                if (handler && handler.acceptedDevices !== undefined
                        && (handler.acceptedDevices & PointerDevice.Mouse)
                        && !(handler.acceptedDevices & PointerDevice.TouchPad))
                    handler.acceptedDevices = handler.acceptedDevices | PointerDevice.TouchPad;
            }
        }
    }
    function pageOrigin(page) {
        const cell = table ? table.itemAtCell(0, page) : null;
        if (!cell || !cell.selection) return null;
        const corner = cell.selection.mapToItem(root, 0, 0);
        return { x: corner.x, y: corner.y, k: cell.selection.renderScale || reader.renderScale };
    }
    Connections {
        target: root.table || null
        function onContentXChanged() { ++root.layoutTick; }
        function onContentYChanged() { ++root.layoutTick; }
        function onTopRowChanged() { ++root.layoutTick; }
        function onBottomRowChanged() { ++root.layoutTick; }
        function onLayoutChanged() { ++root.layoutTick; }
    }
    Connections {
        target: reader
        function onRenderScaleChanged() { Qt.callLater(() => ++root.layoutTick); }
    }
    onHeightChanged: ++layoutTick
    // Every band to draw: saved passages, then the selection on top.
    readonly property var bandModel: {
        const list = [];
        marks.forEach((mark, index) => (mark.bands || []).forEach(band => list.push(
            { page: mark.pageIndex, rect: band, color: colorOf(mark.color), alpha: 0.38, mark: index })));
        if (picked) picked.bands.forEach(band => list.push(
            { page: picked.page, rect: band, color: selectionColor, alpha: 1, mark: -1 }));
        return list;
    }
    property color selectionColor: Qt.rgba(0.2, 0.5, 1, 0.3)
    // Scroll a passage into view and flash it.
    property var flashBands: []
    property int flashPage: -1
    function goToPassage(page, start, end) {
        const range = passages.range(page, start, end);
        stopScrolling();
        const top = range.bands.length ? range.bands[0].y : 0;
        reader.goToLocation(page, Qt.point(0, Math.max(0, top - 80 / reader.renderScale)), 0);
        flashPage = page;
        flashBands = range.bands;
        flash.restart();
        return range.text;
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
    onReadyChanged: if (ready) { Qt.callLater(restore); Qt.callLater(acceptTouchpad); }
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
    // The scrollbar shows only while Qt itself scrolls, which it never does
    // here: keep it on screen to drag.
    Binding {
        target: root.table && root.table.ScrollBar ? root.table.ScrollBar.vertical : null
        property: "policy"
        value: ScrollBar.AlwaysOn
        when: !!root.table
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
    // A touchpad's pixels arrive scaled down by the desktop (Omarchy sets
    // 0.4), which made the page crawl under the fingers.
    property real touchpadScale: 2.5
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
                const pixels = Qt.point(event.pixelDelta.x * root.touchpadScale, event.pixelDelta.y * root.touchpadScale);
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
    // Qt draws a selection as one box per glyph, a striped look; the bands
    // above cover whole lines instead.
    property var pdfStyle: null
    Component.onCompleted: pdfStyle = reader.data.find(item => item && item.selectionColor !== undefined
                                                       && item.withAlpha !== undefined) || null
    Binding {
        target: root.pdfStyle
        property: "selectionColor"
        value: "transparent"
        when: !!root.pdfStyle && !!root.picked
    }
    Item {
        id: bandLayer
        objectName: "pdfMarks"
        anchors.fill: parent
        z: 4
        clip: true
        Repeater {
            model: root.bandModel
            delegate: Rectangle {
                required property var modelData
                readonly property var origin: { root.layoutTick; return root.pageOrigin(modelData.page); }
                readonly property real pad: 1.5
                visible: !!origin
                x: origin ? origin.x + (modelData.rect.x - pad) * origin.k : 0
                y: origin ? origin.y + (modelData.rect.y - pad) * origin.k : 0
                width: origin ? (modelData.rect.width + 2 * pad) * origin.k : 0
                height: origin ? (modelData.rect.height + 2 * pad) * origin.k : 0
                radius: 2
                color: modelData.color
                opacity: modelData.alpha
                TapHandler {
                    enabled: modelData.mark >= 0
                    cursorShape: Qt.PointingHandCursor
                    onTapped: (point) => root.markTapped(root.marks[modelData.mark],
                                                         parent.mapToItem(root, point.position))
                }
                HoverHandler {
                    enabled: modelData.mark >= 0
                    cursorShape: Qt.PointingHandCursor
                }
            }
        }
        Repeater {
            model: root.flashBands
            delegate: Rectangle {
                required property var modelData
                readonly property var origin: { root.layoutTick; return root.pageOrigin(root.flashPage); }
                visible: !!origin
                x: origin ? origin.x + (modelData.x - 3) * origin.k : 0
                y: origin ? origin.y + (modelData.y - 3) * origin.k : 0
                width: origin ? (modelData.width + 6) * origin.k : 0
                height: origin ? (modelData.height + 6) * origin.k : 0
                radius: 3
                color: "transparent"
                border.width: 2
                border.color: "#ff9f1a"
                opacity: flashGlow.value
            }
        }
        QtObject { id: flashGlow; property real value: 0 }
        SequentialAnimation {
            id: flash
            NumberAnimation { target: flashGlow; property: "value"; from: 0; to: 1; duration: 140 }
            PauseAnimation { duration: 900 }
            NumberAnimation { target: flashGlow; property: "value"; to: 0; duration: 700; easing.type: Easing.InQuad }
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
