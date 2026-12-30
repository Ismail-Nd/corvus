import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: pane
    objectName: "referencePane"
    required property var document
    required property int index
    required property string referenceKind
    required property var ui
    required property var host
    readonly property var backend: document
    readonly property var textEdit: null
    property bool searchOpen: false
    readonly property bool pdf: referenceKind === "pdf"
    readonly property string stateKey: "reference/" + Qt.md5(document.fileUrl.toString())
    readonly property var view: loader.item
    readonly property bool ready: !!view && view.ready
    readonly property string errorText: loader.status === Loader.Error || (component && component.status === Component.Error)
        ? qsTr("Install qt6-webengine to read PDFs here")
        : view && view.failed ? qsTr("This file could not be read.") : ""
    property var component
    clip: true

    readonly property bool canQuote: ready && (!pdf || view.selectedText.trim().length > 0)
    function setSource() {
        const note = host.paneContainer.quoteTarget(pane);
        if (note) note.setSource(host.workspace.referenceSource(document.fileUrl));
        else host.showToast(qsTr("Open a note to quote into"));
    }
    function quote() {
        if (canQuote) quoteSelection(pdf ? view.selectedText : "", pdf ? view.selectionPage + 1 : 0);
    }
    function cleanText(text) {
        return text.replace(/[-\u00ad][ \t]*[\r\n\u2028\u2029]+\s*/g, "").replace(/\s+/g, " ").trim();
    }
    // The colour new quotes and highlights take, kept between sessions.
    function colorName(name) {
        return { yellow: qsTr("Yellow"), green: qsTr("Green"), blue: qsTr("Blue"),
                 pink: qsTr("Pink"), purple: qsTr("Purple") }[name] || name;
    }
    property string markColor: String(document.uiState("pdfMarkColor", "yellow"))
    onMarkColorChanged: document.setUiState("pdfMarkColor", markColor)
    // A link to the selected characters:
    // [[Paper.pdf#page=3&chars=120-184&color=yellow|Paper, p. 3]].
    function passageLink(picked) {
        const source = host.workspace.referenceSource(document.fileUrl);
        const page = picked.page + 1;
        const fragment = "#page=" + page + "&chars=" + picked.start + "-" + picked.end + "&color=" + markColor;
        const label = qsTr("%1, p. %2").arg(source.name.replace(/\.pdf$/i, "")).arg(page);
        return source.wiki ? "[[" + source.wiki + fragment + "|" + label.replace(/[\[\]|]/g, "") + "]]"
            : "[" + label.replace(/([\\\[\]])/g, "\\$1") + "](" + source.url + fragment + ")";
    }
    function copyLink() {
        if (!pdf || !ready || !view.picked) return;
        document.copyText(passageLink(view.picked));
        host.showToast(qsTr("Link to page %1 copied").arg(view.picked.page + 1));
    }
    function highlight() {
        if (!pdf || !ready || !view.picked) return;
        const picked = view.picked;
        const clean = cleanText(picked.text);
        const path = view.appendHighlight("> " + clean + "\n> — " + passageLink(picked));
        if (!path) {
            host.showToast(qsTr("Could not save the highlight"));
            return;
        }
        const name = path.split("/").pop();
        view.addMark({ page: picked.page + 1, start: picked.start, end: picked.end, color: markColor,
                       note: path, url: "file://" + path, noteName: name.replace(/\.md$/i, ""), quote: clean });
        view.clearSelection();
        host.showToast(qsTr("Highlighted in %1").arg(name.replace(/\.md$/i, "")));
    }
    function quoteSelection(text, page) {
        const clean = cleanText(text);
        if (pdf && !clean) return;
        activate();
        const note = host.paneContainer.quoteTarget(pane);
        if (!note) {
            host.showToast(qsTr("Open a note to quote into"));
            return;
        }
        const source = host.workspace.referenceSource(document.fileUrl);
        const picked = pdf && view.picked && view.picked.page + 1 === page ? view.picked : null;
        if (picked) {
            note.insertReference("> " + clean + "\n> — " + passageLink(picked), source);
            view.addMark({ page: page, start: picked.start, end: picked.end, color: markColor,
                           note: note.backend.fileUrl.toString().replace(/^file:\/\//, ""),
                           url: note.backend.fileUrl, noteName: note.noteName || "", quote: clean });
            view.clearSelection();
            host.showToast(qsTr("Quoted page %1").arg(page));
            return;
        }
        const fragment = pdf ? "#page=" + page : "";
        const label = pdf ? qsTr("%1, p. %2").arg(source.name).arg(page) : source.name;
        const link = source.wiki ? "[[" + source.wiki + fragment + "]]"
            : "[" + label.replace(/([\\\[\]])/g, "\\$1") + "](" + source.url + fragment + ")";
        note.insertReference(pdf ? "> " + clean + "\n> — " + link : "!" + link + "\n" + source.name, source);
        host.showToast(pdf ? qsTr("Quoted page %1").arg(page) : qsTr("Quoted %1").arg(source.name));
    }
    // Opens at a passage a note links to and flashes it.
    property var pendingPassage: null
    function goToPassage(number, start, end) {
        pendingPassage = { page: number, start: start, end: end };
        if (ready && view.initialized) {
            view.goToPassage(Math.min(number, view.pages) - 1, start, end);
            pendingPassage = null;
        }
    }
    property int pendingPage: 0
    function goToPage(number) {
        pendingPage = number;
        if (ready && view.initialized) {
            view.jump(Math.min(number, view.pages) - 1);
            pendingPage = 0;
        }
    }
    Connections {
        target: pane.pdf ? pane.view : null
        function onInitializedChanged() {
            if (pane.pendingPassage) pane.goToPassage(pane.pendingPassage.page, pane.pendingPassage.start, pane.pendingPassage.end);
            else if (pane.pendingPage) pane.goToPage(pane.pendingPage);
        }
    }
    function requestClose() { savePosition(); host.finishTabClose(index); }
    function focusEditor() { forceActiveFocus(); }
    function activate() {
        host.workspace.activeIndex = index;
        focusEditor();
    }
    function zoom(id) {
        if (!ready) return;
        if (id === "reset-size") view.fit();
        else view.zoomBy(id === "bigger" ? 1.25 : 0.8);
    }
    function savePosition() {
        if (ready && view.initialized)
            document.setUiState(stateKey, JSON.stringify(view.position()));
    }
    onVisibleChanged: {
        // Notes may have cited this PDF since it was last on screen.
        if (visible && pdf && ready) view.rescan();
        if (visible && host.workspace.activeIndex === index) focusEditor();
        else savePosition();
    }
    Component.onCompleted: {
        // Compile separately so a missing optional import doesn't issue a Loader warning.
        component = Qt.createComponent(Qt.resolvedUrl(pdf ? "PdfReference.qml" : "ImageReference.qml"));
        if (visible && host.workspace.activeIndex === index) focusEditor();
    }
    Loader {
        id: loader
        anchors.fill: parent
        anchors.margins: pane.ui.gap8
        sourceComponent: pane.component && pane.component.status === Component.Ready ? pane.component : null
        onLoaded: {
            let saved = {};
            try { saved = JSON.parse(pane.document.uiState(pane.stateKey, "{}")); } catch (_) {}
            if (pane.pdf) item.vault = Qt.binding(() => pane.host.workspace.folderPath);
            item.open(pane.document.fileUrl, saved);
        }
    }
    Connections {
        target: pane.pdf ? pane.view : null
        function onMarkTapped(mark, at) {
            markCard.citations = pane.view.citing(mark);
            markCard.at = pane.mapFromItem(pane.view, at);
            markCard.open();
        }
    }
    TapHandler {
        acceptedButtons: Qt.AllButtons
        onPressedChanged: if (pressed) {
            pane.host.workspace.activeIndex = pane.index;
            if (findBar.visible && findBar.contains(findBar.mapFromItem(pane, point.position))) return;
            if (!pageInput.contains(pageInput.mapFromItem(pane, point.position)) || !pageInput.visible)
                pane.focusEditor();
        }
    }
    WheelHandler {
        acceptedModifiers: Qt.ControlModifier
        target: null
        onWheel: event => {
            pane.activate();
            pane.zoom(event.angleDelta.y > 0 ? "bigger" : "smaller");
            event.accepted = true;
        }
    }
    function openSearch(query) {
        if (!pdf || !ready) return;
        searchOpen = true;
        if (query) searchField.text = query.trim().replace(/\s+/g, " ");
        searchField.forceActiveFocus();
        searchField.selectAll();
    }
    function closeSearch() {
        searchOpen = false;
        searchField.clear();
        focusEditor();
    }
    Rectangle {
        id: findBar
        z: 10
        visible: pane.searchOpen
        anchors.top: parent.top
        anchors.topMargin: pane.ui.gap6
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.max(0, Math.min(parent.width - pane.ui.gap24, pane.ui.s(520)))
        height: pane.ui.s(40)
        radius: pane.ui.radiusCard
        color: pane.ui.floating
        border.color: pane.ui.outline
        Keys.onEscapePressed: pane.closeSearch()
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: pane.ui.s(14)
            anchors.rightMargin: pane.ui.gap6
            spacing: pane.ui.gap6
            TextInput {
                id: searchField
                objectName: "pdfSearchField"
                Accessible.name: qsTr("Search in PDF")
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                verticalAlignment: TextInput.AlignVCenter
                selectByMouse: true
                activeFocusOnTab: true
                color: pane.ui.text
                font.pixelSize: pane.ui.title
                clip: true
                onTextChanged: if (pane.pdf && pane.view) pane.view.searchString = text
                Keys.onReturnPressed: event => pane.view.moveSearch(event.modifiers & Qt.ShiftModifier ? -1 : 1)
                Keys.onEnterPressed: event => pane.view.moveSearch(event.modifiers & Qt.ShiftModifier ? -1 : 1)
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !searchField.text
                    text: qsTr("Find")
                    color: pane.ui.muted
                    font.pixelSize: pane.ui.title
                }
            }
            Label {
                text: pane.pdf && pane.view ? qsTr("%1 of %2").arg(pane.view.matchCount ? pane.view.matchIndex + 1 : 0).arg(pane.view.matchCount) : ""
                color: pane.ui.muted
                font.family: pane.ui.uiFont
                font.pixelSize: pane.ui.small
            }
            Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: pane.ui.s(20); color: pane.ui.outline }
            SearchIconButton { iconName: "up"; iconColor: pane.ui.text; onClicked: pane.view.moveSearch(-1) }
            SearchIconButton { iconName: "down"; iconColor: pane.ui.text; onClicked: pane.view.moveSearch(1) }
            SearchIconButton { iconName: "close"; iconColor: pane.ui.text; onClicked: pane.closeSearch() }
        }
    }
    Keys.onEscapePressed: event => {
        event.accepted = searchOpen;
        if (searchOpen) closeSearch();
    }
    Keys.onPressed: event => {
        if (pdf && ready && event.matches(StandardKey.Copy)) {
            view.copy();
            event.accepted = true;
        }
    }
    Label {
        objectName: "referenceError"
        visible: text.length > 0
        anchors.centerIn: parent
        width: parent.width - pane.ui.gap24
        text: pane.errorText
        color: pane.ui.muted
        font.family: pane.ui.uiFont
        font.pixelSize: pane.ui.body
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }

    component Tool: OutlineIconButton {
        implicitWidth: pane.ui.dockButton
        implicitHeight: pane.ui.dockButton
        radius: width / 2
        iconColor: pane.ui.text
        iconSize: pane.ui.iconSize
    }
    // The notes that cite a highlighted passage; a click opens one there.
    Popup {
        id: markCard
        objectName: "pdfCitations"
        property var citations: []
        property point at
        x: Math.max(pane.ui.gap8, Math.min(pane.width - width - pane.ui.gap8, at.x - width / 2))
        y: at.y + pane.ui.gap16 + height < pane.height ? at.y + pane.ui.gap16 : Math.max(0, at.y - height - pane.ui.gap16)
        width: Math.min(pane.width - pane.ui.gap16, pane.ui.s(340))
        padding: pane.ui.gap6
        background: Rectangle {
            color: pane.ui.floating
            border.color: pane.ui.outline
            radius: pane.ui.radiusCard
        }
        contentItem: Column {
            spacing: 2
            Label {
                width: parent.width
                leftPadding: pane.ui.gap8
                topPadding: pane.ui.gap4
                bottomPadding: pane.ui.gap4
                text: qsTr("Cited in")
                color: pane.ui.muted
                font.family: pane.ui.uiFont
                font.pixelSize: pane.ui.small
            }
            Repeater {
                model: markCard.citations
                delegate: ItemDelegate {
                    required property var modelData
                    objectName: "pdfCitation"
                    width: parent.width
                    padding: pane.ui.gap8
                    background: Rectangle {
                        radius: pane.ui.radiusCard - 2
                        color: parent.hovered ? Qt.rgba(pane.ui.text.r, pane.ui.text.g, pane.ui.text.b, 0.08) : "transparent"
                    }
                    contentItem: Row {
                        spacing: pane.ui.gap8
                        Rectangle {
                            width: 4
                            height: parent.height
                            radius: 2
                            color: pane.pdf && pane.view ? pane.view.colorOf(modelData.color) : "transparent"
                        }
                        Column {
                            width: parent.width - pane.ui.gap8 - 4
                            spacing: 2
                            Label {
                                width: parent.width
                                text: modelData.noteName
                                elide: Text.ElideRight
                                color: pane.ui.text
                                font.family: pane.ui.uiFont
                                font.pixelSize: pane.ui.body
                            }
                            Label {
                                width: parent.width
                                visible: text.length > 0
                                text: modelData.quote || modelData.text || ""
                                maximumLineCount: 2
                                wrapMode: Text.Wrap
                                elide: Text.ElideRight
                                color: pane.ui.muted
                                font.family: pane.ui.uiFont
                                font.pixelSize: pane.ui.small
                            }
                        }
                    }
                    onClicked: {
                        markCard.close();
                        if (modelData.position >= 0) pane.host.openAt(modelData.url, modelData.position, modelData.length);
                        else pane.host.workspace.openFile(modelData.url);
                    }
                }
            }
        }
    }
    component QuoteButton: Tool {
        iconName: "quote"
        tooltip: qsTr("Quote to note")
        enabled: pane.canQuote
        onClicked: pane.quote()
    }
    Rectangle {
        readonly property point at: pane.pdf && pane.canQuote ? pane.view.selectionEnd : Qt.point(0, 0)
        onAtChanged: { settled = false; delay.restart(); }
        property bool settled: false
        Timer { id: delay; interval: 300; onTriggered: parent.settled = true }
        objectName: "pdfSelectionBar"
        visible: pane.pdf && pane.canQuote && settled && !pane.host.chromeHidden
                 && at.y >= 0 && at.y < pane.height
        width: selectionTools.implicitWidth + pane.ui.gap8 * 2
        height: floating.height + pane.ui.gap8
        x: Math.max(pane.ui.gap8, Math.min(pane.width - width - pane.ui.gap8, loader.x + at.x - width / 2))
        y: loader.y + at.y + (at.y + height + pane.ui.gap16 < loader.height ? pane.ui.gap8 : -height - pane.ui.gap16)
        color: pane.ui.floating
        border.color: pane.ui.outline
        radius: pane.ui.radiusCard
        Row {
            id: selectionTools
            anchors.centerIn: parent
            spacing: pane.ui.gap4
            Repeater {
                model: ["yellow", "green", "blue", "pink", "purple"]
                delegate: Item {
                    required property string modelData
                    width: pane.ui.s(22)
                    height: floating.height
                    Rectangle {
                        anchors.centerIn: parent
                        width: pane.ui.s(16)
                        height: width
                        radius: width / 2
                        color: pane.pdf && pane.view ? pane.view.colorOf(modelData) : "transparent"
                        border.width: pane.markColor === modelData ? 2 : 0
                        border.color: pane.ui.text
                    }
                    TapHandler { onTapped: pane.markColor = modelData }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    ToolTip.visible: hover.hovered
                    ToolTip.text: pane.colorName(modelData)
                    ToolTip.delay: 450
                    HoverHandler { id: hover }
                }
            }
            Rectangle { width: 1; height: pane.ui.s(20); anchors.verticalCenter: parent.verticalCenter; color: pane.ui.outline }
            QuoteButton { id: floating }
            Tool {
                objectName: "pdfCopyLink"
                iconName: "link"
                tooltip: qsTr("Copy link to passage")
                onClicked: pane.copyLink()
            }
            Tool {
                objectName: "pdfHighlight"
                iconName: "marker"
                tooltip: qsTr("Highlight")
                onClicked: pane.highlight()
            }
        }
    }
    Island {
        ui: pane.ui
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Math.max(0, ui.gap16 - ui.islandRadius)
        visible: !pane.host.chromeHidden
        color: ui.floating
        shadow: ui.shadowDock
        width: controls.implicitWidth + ui.gap16
        height: ui.dockHeight
        border.color: ui.outline
        scale: Math.min(1, Math.max(0, pane.width - ui.gap8) / width)
        radius: height / 2
        RowLayout {
            id: controls
            anchors.centerIn: parent
            spacing: pane.ui.gap4
            Item {
                visible: pane.pdf && pane.ready
                implicitWidth: Math.max(pageLabel.implicitWidth + pane.ui.gap8, pane.ui.s(54))
                implicitHeight: pane.ui.s(32)
                Label {
                    id: pageLabel
                    anchors.centerIn: parent
                    visible: !pageInput.activeFocus
                    text: parent.visible ? qsTr("%1 / %2").arg(pane.view.page + 1).arg(pane.view.pages) : ""
                    color: pane.ui.text
                    font.family: pane.ui.uiFont
                    font.pixelSize: pane.ui.small
                }
                TextInput {
                    id: pageInput
                    TapHandler { onTapped: pageInput.selectAll() }
                    objectName: "referencePageInput"
                    Accessible.name: qsTr("Page number")
                    activeFocusOnTab: true
                    anchors.fill: parent
                    horizontalAlignment: TextInput.AlignHCenter
                    verticalAlignment: TextInput.AlignVCenter
                    color: pane.ui.text
                    font: pageLabel.font
                    validator: IntValidator { bottom: 1; top: pane.pdf && pane.ready ? pane.view.pages : 1 }
                    onActiveFocusChanged: {
                        text = activeFocus ? String(pane.view.page + 1) : "";
                        if (activeFocus) selectAll();
                    }
                    onAccepted: { pane.view.jump(Number(text) - 1); pane.focusEditor(); }
                    Keys.onEscapePressed: pane.focusEditor()
                }
            }
            Tool {
                visible: pane.ready
                iconName: "zoom-out"
                tooltip: qsTr("Zoom out")
                onClicked: pane.zoom("smaller")
            }
            Tool {
                visible: pane.ready
                iconName: "zoom-in"
                tooltip: qsTr("Zoom in")
                onClicked: pane.zoom("bigger")
            }
            Tool {
                visible: pane.ready
                iconName: "fullscreen"
                tooltip: pane.pdf ? qsTr("Fit width") : qsTr("Fit to pane")
                onClicked: pane.zoom("reset-size")
            }
            QuoteButton { visible: pane.ready }
            Tool {
                iconName: "window"
                tooltip: qsTr("Open in default app")
                onClicked: Qt.openUrlExternally(pane.document.fileUrl)
            }
        }
    }
}
