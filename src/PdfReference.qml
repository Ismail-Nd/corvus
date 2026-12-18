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
    function jump(index) { reader.goToLocation(index, Qt.point(0, 0), 0); }
    function copy() { reader.copySelectionToClipboard(); }
    function position() {
        const row = table ? Math.max(0, table.topRow) : page;
        const cell = table ? table.itemAtCell(0, row) : null;
        return { page: cell ? row : page, zoom: fitting ? 0 : reader.renderScale,
                 x: cell ? (table.contentX - cell.x) / reader.renderScale : 0,
                 y: cell ? (table.contentY - cell.y) / reader.renderScale : 0 };
    }
    onWidthChanged: if (ready && fitting) fit()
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

    PdfDocument { id: pdf }
    PdfMultiPageView {
        id: reader
        anchors.fill: parent
        clip: true
        document: pdf
    }
}
