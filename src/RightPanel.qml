import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The right panel (redesign spec §5.6): three text tabs over the current
// note's connections and facts.
//   Links:   LINKED FROM (cards with each linking line as clean text),
//            UNLINKED MENTIONS (each with Link, which writes the [[link]]),
//            OUTGOING (resolved notes, and the ones not created yet).
//   Outline: the headings below the title, the one holding the caret marked,
//            click to jump, fold a heading to hide what is under it.
//   Info:    PROPERTIES (read-only here; W2-B mounts its editor through
//            propertiesEditorSource), FILE and STATS.
// Every row is a Tab stop; Left/Right on the tabs switch them.
Rectangle {
    id: panel
    required property var ui
    required property var current
    required property var library
    property var pane: null
    property string folderPath: ""
    // W2-B: a QML file that replaces the read-only properties list. The item
    // gets `ui`, `vault`, `library` and `current` if it declares them.
    property string propertiesEditorSource: ""
    readonly property bool canEditProperties: pane !== null && typeof pane.editProperty === "function" && current !== null && current.fileUrl.toString() !== ""
    readonly property var vaultIndex: typeof vault !== "undefined" ? vault : null
    readonly property var pagePreview: Window.window && Window.window.pagePreview ? Window.window.pagePreview : null
    signal openUrl(url url)
    signal openAt(url url, int position, bool newTab)
    // A message for the window's toast; `undo` is a function or null.
    signal notify(string text, var undo)
    signal close()

    color: ui.page

    readonly property var tabs: [
        { id: "links", label: qsTr("Links") },
        { id: "outline", label: qsTr("Outline") },
        { id: "info", label: qsTr("Info") },
        { id: "graph", label: qsTr("Graph") }
    ]
    property string tab: typeof backend !== "undefined" ? backend.uiState("rightPanelTab", "links") : "links"
    onTabChanged: if (typeof backend !== "undefined") backend.setUiState("rightPanelTab", tab)
    readonly property int tabIndex: Math.max(0, tabs.findIndex(t => t.id === tab))
    function showTab(id) { tab = id; }
    function focusTabs() { tabRepeater.itemAt(tabIndex).forceActiveFocus(); }

    property bool linkedOpen: true
    property bool unlinkedOpen: true
    property bool outgoingOpen: true
    property bool propertiesOpen: true
    property bool fileOpen: true
    property bool statsOpen: true
    property bool graphOpen: true

    // Unlinked mentions cost a pass over every note, so they are computed
    // only while their section is on screen.
    readonly property bool wantUnlinked: visible && tab === "links" && unlinkedOpen && current !== null
                                         && current.fileUrl.toString() !== ""
    function syncUnlinked() { if (vaultIndex) vaultIndex.unlinkedEnabled = wantUnlinked; }
    onWantUnlinkedChanged: syncUnlinked()
    Component.onCompleted: syncUnlinked()
    Component.onDestruction: if (vaultIndex) vaultIndex.unlinkedEnabled = false

    // ---- Outline ---------------------------------------------------------

    // The editor's live outline when the backend has one, otherwise the
    // headings scanned here from the editor's text, refreshed when typing
    // pauses. Every heading, title included.
    readonly property bool backendOutline: current !== null && current.outline !== undefined
    property var scannedOutline: []
    readonly property var outline: backendOutline ? current.outline : scannedOutline
    function rescan() {
        if (backendOutline || !pane) { scannedOutline = []; return; }
        scannedOutline = pane.headings();
    }
    Timer { id: rescanDelay; interval: 400; onTriggered: panel.rescan() }
    onPaneChanged: { rescan(); scanText(); }
    onVisibleChanged: if (visible) { rescan(); scanText(); }
    Connections {
        target: panel.current
        ignoreUnknownSignals: true
        function onWordCountChanged() { if (panel.visible) { rescanDelay.restart(); textScanDelay.restart(); } }
        function onFileUrlChanged() { panel.fileTick++; panel.collapsed = ({}); }
        function onModifiedChanged() { if (!panel.current.modified) panel.fileTick++; }
    }

    // The H1 that serves as the title is not listed (spec §5.6).
    readonly property var outlineRows: {
        const rows = [];
        const all = outline || [];
        for (let i = 0; i < all.length; ++i) {
            if (i === 0 && all[i].level === 1) continue;
            rows.push(all[i]);
        }
        return rows;
    }
    readonly property int outlineTopLevel: outlineRows.reduce((m, h) => Math.min(m, h.level), 6)
    // Folded headings by "level:title" (positions move while typing).
    property var collapsed: ({})
    function headingKey(h) { return h.level + ":" + h.title; }
    function hasChildren(i) { return i + 1 < outlineRows.length && outlineRows[i + 1].level > outlineRows[i].level; }
    readonly property var visibleOutline: {
        const rows = [];
        let hideBelow = 7;
        for (let i = 0; i < outlineRows.length; ++i) {
            const h = outlineRows[i];
            if (h.level > hideBelow) continue;
            hideBelow = 7;
            rows.push({ heading: h, index: i, children: hasChildren(i) });
            if (rows[rows.length - 1].children && collapsed[headingKey(h)]) hideBelow = h.level;
        }
        return rows;
    }
    function toggleFold(h) {
        const next = Object.assign({}, collapsed);
        if (next[headingKey(h)]) delete next[headingKey(h)]; else next[headingKey(h)] = true;
        collapsed = next;
    }
    function setAllFolded(folded) {
        const next = {};
        if (folded)
            for (let i = 0; i < outlineRows.length; ++i)
                if (hasChildren(i)) next[headingKey(outlineRows[i])] = true;
        collapsed = next;
    }
    readonly property bool anyFolded: Object.keys(collapsed).length > 0
    readonly property int caretPosition: pane && pane.textEdit ? pane.textEdit.cursorPosition : -1
    // The heading that holds the caret: the last one starting at or before it.
    readonly property int currentHeading: {
        let found = -1;
        for (let i = 0; i < outlineRows.length; ++i)
            if (outlineRows[i].position <= caretPosition) found = i;
        return found;
    }

    // ---- Info --------------------------------------------------------------

    readonly property string currentPath: current && current.fileUrl.toString() !== ""
        ? decodeURIComponent(current.fileUrl.toString().replace(/^file:\/\//, "")) : ""
    property int fileTick: 0
    readonly property var fileInfo: { fileTick; return vaultIndex && currentPath !== "" ? vaultIndex.fileInfo(currentPath) : ({}); }
    // Where the note lives, as briefly as is still unambiguous: inside the
    // notes folder relative to it, elsewhere with the home folder as ~.
    function location(path) {
        if (path === "") return "";
        const folder = panel.folderPath;
        if (folder !== "" && path.indexOf(folder + "/") === 0) return path.slice(folder.length + 1);
        const home = StandardPaths.writableLocation(StandardPaths.HomeLocation).toString().replace(/^file:\/\//, "");
        if (home !== "" && path.indexOf(home + "/") === 0) return "~" + path.slice(home.length);
        return path;
    }
    function formatCount(n) { return Number(n).toLocaleString(Qt.locale(), 'f', 0); }
    function formatSize(bytes) {
        if (bytes === undefined) return "";
        if (bytes < 1024) return qsTr("%1 B").arg(formatCount(bytes));
        if (bytes < 1024 * 1024) return qsTr("%1 KB").arg(Number(bytes / 1024).toLocaleString(Qt.locale(), 'f', 1));
        return qsTr("%1 MB").arg(Number(bytes / 1048576).toLocaleString(Qt.locale(), 'f', 1));
    }
    function formatDate(d) {
        if (!d || isNaN(d.getTime())) return "";
        // Some locales put a narrow no-break space before AM/PM, which the
        // desktop's mono font lacks; a plain space keeps one font and height.
        return d.toLocaleString(Qt.locale(), Locale.ShortFormat).replace(/[\u202f\u00a0]/g, " ");
    }
    // Tasks in the editor's text, counted when typing pauses.
    property int tasksDone: 0
    property int tasksTotal: 0
    Timer { id: textScanDelay; interval: 400; onTriggered: panel.scanText() }
    function scanText() {
        if (!pane || !pane.textEdit) { tasksDone = 0; tasksTotal = 0; return; }
        const text = pane.textEdit.getText(0, pane.textEdit.length);
        const all = text.match(/^[ \t]*(?:[-*+]|\d+[.)])[ \t]+\[[ xX]\]/gm) || [];
        const done = text.match(/^[ \t]*(?:[-*+]|\d+[.)])[ \t]+\[[xX]\]/gm) || [];
        tasksTotal = all.length;
        tasksDone = done.length;
    }
    readonly property int linkCount: {
        if (!vaultIndex) return 0;
        const model = vaultIndex.outgoing;
        let n = 0;
        for (let i = 0; i < model.count; ++i) n += model.get(i).count;
        return n;
    }

    // ---- Actions -------------------------------------------------------------

    function linkMention(path, title, match) {
        if (!library || !vaultIndex) return;
        const text = vaultIndex.linkTextFor(vaultIndex.currentPath);
        const edit = library.linkMention(path, match.position, match.length, text);
        if (!edit.ok) { panel.notify(edit.error, null); return; }
        panel.notify(qsTr("Linked the mention in %1").arg(title), function() {
            const back = library.replaceInNote(edit.path, edit.position, edit.after, edit.before);
            if (!back.ok) panel.notify(back.error, null);
        });
    }
    // A web or mail address, which opens in the browser rather than as a note.
    function isWebLink(row) { return !row.resolved && !row.wiki && /^(https?|ftp|mailto):/i.test(row.target); }
    function openOutgoing(row) {
        if (isWebLink(row)) { Qt.openUrlExternally(row.target); return; }
        const target = row.target + (row.anchor !== "" ? "#" + row.anchor : "");
        if (row.resolved && row.anchor !== "" && vaultIndex) {
            const at = vaultIndex.resolveAnchor(target, vaultIndex.currentPath);
            if (at.path) { panel.openAt(at.url || ("file://" + at.path), at.position, false); return; }
        }
        if (row.resolved) panel.openAt(row.url, 0, false);
        else if (pane) pane.openWikiLink(target);
    }
    function ensureVisible(flick, item) {
        const y = item.mapToItem(flick.contentItem, 0, 0).y;
        if (y < flick.contentY) flick.contentY = Math.max(0, y - ui.s(8));
        else if (y + item.height > flick.contentY + flick.height)
            flick.contentY = Math.min(flick.contentHeight - flick.height, y + item.height - flick.height + ui.s(8));
    }

    // ---- Pieces ------------------------------------------------------------

    // UPPERCASE 11 px label in blue@0.8, its count, and a fold chevron, on a
    // 28 px line with 8 px above (spec §5.6). The whole line folds.
    component PanelSection: Item {
        id: section
        required property var ui
        property string label
        property int count: -1
        property bool open: true
        property bool busy: false
        property bool foldable: true
        // [{ id, icon, tooltip }] buttons shown at the end.
        property var actions: []
        signal toggled()
        signal actionTriggered(string id)
        width: parent ? parent.width : 200
        height: ui.rowHeight + ui.s(8)
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.description: count >= 0 ? String(count) : ""
        Accessible.expandable: foldable
        Accessible.expanded: foldable && open
        Accessible.onPressAction: toggled()
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                section.toggled(); event.accepted = true;
            }
        }
        Rectangle {
            anchors.fill: parent; anchors.topMargin: ui.s(8)
            anchors.leftMargin: ui.s(6); anchors.rightMargin: ui.s(6)
            radius: ui.radiusSmall
            visible: section.activeFocus
            color: ui.selection
            border.width: 1; border.color: ui.selectionOutline
        }
        MouseArea {
            id: sectionMouse
            anchors.fill: parent; anchors.topMargin: ui.s(8)
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: section.toggled()
        }
        RowLayout {
            anchors.fill: parent
            anchors.topMargin: ui.s(8)
            anchors.leftMargin: ui.s(12); anchors.rightMargin: ui.s(12)
            spacing: ui.s(6)
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: section.label.toLocaleUpperCase(Qt.locale())
                color: ui.sectionLabel
                font.family: ui.uiFont; font.pixelSize: ui.caption; font.weight: Font.Medium
                font.letterSpacing: 0.4
                elide: Text.ElideRight; textFormat: Text.PlainText
            }
            BusyIndicator {
                visible: section.busy; running: visible
                Layout.preferredWidth: ui.s(14); Layout.preferredHeight: ui.s(14)
            }
            Repeater {
                model: section.actions
                delegate: OutlineIconButton {
                    required property var modelData
                    objectName: "panelAction:" + modelData.id
                    iconName: modelData.icon; iconColor: ui.text
                    iconSize: ui.smallIconSize
                    implicitWidth: ui.smallButton; implicitHeight: ui.smallButton
                    radius: ui.radiusSmall
                    tooltip: modelData.tooltip
                    onClicked: section.actionTriggered(modelData.id)
                }
            }
            Label {
                objectName: "sectionCount"
                visible: section.count >= 0
                text: Number(section.count).toLocaleString(Qt.locale(), 'f', 0)
                color: ui.muted
                font.family: ui.uiFont; font.pixelSize: ui.caption
                font.features: ui.tabularNumbers
            }
            OutlineIcon {
                visible: section.foldable
                Layout.preferredWidth: ui.smallIconSize; Layout.preferredHeight: ui.smallIconSize
                name: section.open ? "chevron-down" : "chevron-right"
                color: ui.text
                opacity: sectionMouse.containsMouse || section.activeFocus ? 1 : 0.75
            }
        }
    }

    component EmptyNote: Label {
        required property var ui
        width: parent ? parent.width : 200
        horizontalAlignment: Text.AlignLeft
        leftPadding: ui.s(12); rightPadding: ui.s(12); topPadding: ui.s(2); bottomPadding: ui.s(6)
        color: ui.muted
        font.family: ui.uiFont; font.pixelSize: ui.small
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }

    // A key / value line of the Info tab: 96 px key column.
    component InfoRow: RowLayout {
        id: infoRow
        required property var ui
        property string key
        property string value
        property string tip
        property bool middleElide: false
        width: parent ? parent.width : 200
        spacing: ui.s(8)
        Label {
            Layout.leftMargin: ui.s(12)
            Layout.preferredWidth: ui.s(96)
            Layout.alignment: Qt.AlignTop
            horizontalAlignment: Text.AlignLeft
            topPadding: ui.s(4); bottomPadding: ui.s(4)
            text: infoRow.key
            color: ui.muted
            font.family: ui.uiFont; font.pixelSize: ui.small
            elide: Text.ElideRight; textFormat: Text.PlainText
        }
        Label {
            id: valueLabel
            objectName: "infoValue"
            Layout.fillWidth: true
            Layout.rightMargin: ui.s(12)
            horizontalAlignment: Text.AlignLeft
            topPadding: ui.s(4); bottomPadding: ui.s(4)
            text: infoRow.value
            color: ui.text
            font.family: ui.uiFont; font.pixelSize: ui.small
            font.features: ui.tabularNumbers
            // Paths never wrap mid-word: one line, cut in the middle.
            wrapMode: infoRow.middleElide ? Text.NoWrap : Text.Wrap
            elide: infoRow.middleElide ? Text.ElideMiddle : Text.ElideRight
            maximumLineCount: infoRow.middleElide ? 1 : 3
            textFormat: Text.PlainText
            HoverHandler { id: valueHover }
            ToolTip.visible: valueHover.hovered && infoRow.tip !== ""
            ToolTip.delay: 450
            ToolTip.text: infoRow.tip
        }
    }

    // ---- Layout ------------------------------------------------------------

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Tabs header, 40: text tabs, the active one in full ink with a 2 px
        // accent underline inside the bar's bottom edge.
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: ui.barHeight
            Row {
                anchors.left: parent.left; anchors.leftMargin: ui.s(4)
                anchors.top: parent.top; anchors.bottom: parent.bottom
                Repeater {
                    id: tabRepeater
                    model: panel.tabs
                    delegate: Item {
                        id: tabItem
                        required property var modelData
                        required property int index
                        readonly property bool active: panel.tab === modelData.id
                        objectName: "panelTab:" + modelData.id
                        width: tabLabel.implicitWidth + ui.s(16)
                        height: parent.height
                        activeFocusOnTab: true
                        Accessible.role: Accessible.PageTab
                        Accessible.name: modelData.label
                        Accessible.selectable: true
                        Accessible.selected: active
                        Accessible.onPressAction: panel.tab = modelData.id
                        Keys.onPressed: event => {
                            const n = panel.tabs.length;
                            let to = -1;
                            if (event.key === Qt.Key_Right) to = (index + 1) % n;
                            else if (event.key === Qt.Key_Left) to = (index + n - 1) % n;
                            if (to >= 0) {
                                panel.tab = panel.tabs[to].id;
                                tabRepeater.itemAt(to).forceActiveFocus();
                                event.accepted = true;
                            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                                panel.tab = modelData.id;
                                event.accepted = true;
                            }
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width; height: ui.s(24)
                            radius: ui.radiusSmall
                            color: tabItem.activeFocus ? ui.selection : tabMouse.containsMouse ? ui.hover : "transparent"
                            border.width: tabItem.activeFocus ? 1 : 0
                            border.color: ui.selectionOutline
                        }
                        Label {
                            id: tabLabel
                            anchors.centerIn: parent
                            text: tabItem.modelData.label
                            color: tabItem.active ? ui.text : ui.muted
                            font.family: ui.uiFont; font.pixelSize: ui.small; font.weight: Font.Medium
                        }
                        Rectangle {
                            visible: tabItem.active
                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: tabLabel.implicitWidth + ui.s(4)
                            height: 2
                            color: ui.accent
                        }
                        MouseArea {
                            id: tabMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: panel.tab = tabItem.modelData.id
                        }
                    }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: ui.hairline }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: panel.tabIndex

            // ---- Links -------------------------------------------------------
            Flickable {
                id: linksFlick
                objectName: "linksTab"
                clip: true
                contentHeight: linksBody.implicitHeight + ui.s(16)
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Column {
                    id: linksBody
                    width: linksFlick.width

                    PanelSection {
                        objectName: "linkedFromSection"
                        ui: panel.ui
                        label: qsTr("Linked from")
                        count: panel.vaultIndex ? panel.vaultIndex.backlinks.count : 0
                        open: panel.linkedOpen
                        onToggled: panel.linkedOpen = !panel.linkedOpen
                        onActiveFocusChanged: if (activeFocus) panel.ensureVisible(linksFlick, this)
                    }
                    Column {
                        visible: panel.linkedOpen
                        width: parent.width
                        leftPadding: ui.s(8); rightPadding: ui.s(8)
                        spacing: ui.s(6)
                        Repeater {
                            model: panel.vaultIndex ? panel.vaultIndex.backlinks : null
                            delegate: LinkCard {
                                required property var model
                                objectName: "backlinkCard"
                                ui: panel.ui
                                path: model.path
                                width: linksBody.width - ui.s(16)
                                title: model.title
                                folder: model.folder
                                matches: model.matches
                                matchCount: model.matchCount
                                onActivated: (position, newTab) => panel.openAt(model.url, position, newTab)
                                onActiveFocusChanged: if (activeFocus) panel.ensureVisible(linksFlick, this)
                            }
                        }
                        EmptyNote {
                            ui: panel.ui
                            width: linksBody.width - ui.s(16)
                            leftPadding: ui.s(4)
                            visible: !panel.vaultIndex || panel.vaultIndex.backlinks.count === 0
                            text: panel.current && panel.current.fileUrl.toString() !== ""
                                  ? qsTr("No notes link here yet. Link with [[%1]].").arg(panel.current.fileName.replace(/\.(md|markdown)$/i, ""))
                                  : qsTr("Save the note to link to it.")
                        }
                    }

                    PanelSection {
                        objectName: "unlinkedSection"
                        ui: panel.ui
                        label: qsTr("Unlinked mentions")
                        count: panel.vaultIndex && !panel.vaultIndex.unlinkedBusy && panel.unlinkedOpen ? panel.vaultIndex.unlinked.count : -1
                        busy: panel.vaultIndex ? panel.vaultIndex.unlinkedBusy : false
                        open: panel.unlinkedOpen
                        onToggled: panel.unlinkedOpen = !panel.unlinkedOpen
                        onActiveFocusChanged: if (activeFocus) panel.ensureVisible(linksFlick, this)
                    }
                    Column {
                        visible: panel.unlinkedOpen
                        width: parent.width
                        leftPadding: ui.s(8); rightPadding: ui.s(8)
                        spacing: ui.s(6)
                        Repeater {
                            model: panel.vaultIndex ? panel.vaultIndex.unlinked : null
                            delegate: LinkCard {
                                required property var model
                                objectName: "mentionCard"
                                ui: panel.ui
                                path: model.path
                                width: linksBody.width - ui.s(16)
                                title: model.title
                                folder: model.folder
                                matches: model.matches
                                matchCount: model.matchCount
                                linkable: true
                                onActivated: (position, newTab) => panel.openAt(model.url, position, newTab)
                                onLinkRequested: match => panel.linkMention(model.path, model.title, match)
                                onActiveFocusChanged: if (activeFocus) panel.ensureVisible(linksFlick, this)
                            }
                        }
                        EmptyNote {
                            ui: panel.ui
                            width: linksBody.width - ui.s(16)
                            leftPadding: ui.s(4)
                            visible: panel.vaultIndex !== null && !panel.vaultIndex.unlinkedBusy && panel.vaultIndex.unlinked.count === 0
                            text: qsTr("No other note mentions this one by name.")
                        }
                    }

                    PanelSection {
                        objectName: "outgoingSection"
                        ui: panel.ui
                        label: qsTr("Outgoing")
                        count: panel.vaultIndex ? panel.vaultIndex.outgoing.count : 0
                        open: panel.outgoingOpen
                        onToggled: panel.outgoingOpen = !panel.outgoingOpen
                        onActiveFocusChanged: if (activeFocus) panel.ensureVisible(linksFlick, this)
                    }
                    Repeater {
                        model: panel.vaultIndex && panel.outgoingOpen ? panel.vaultIndex.outgoing : null
                        delegate: Item {
                            id: outRow
                            required property var model
                            objectName: "outgoingRow"
                            width: linksBody.width
                            height: ui.rowHeight
                            activeFocusOnTab: true
                            Accessible.role: Accessible.Button
                            Accessible.name: outLabel.text
                            Accessible.onPressAction: panel.openOutgoing(outRow.model)
                            onActiveFocusChanged: if (activeFocus) panel.ensureVisible(linksFlick, this)
                            Keys.onPressed: event => {
                                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                                    panel.openOutgoing(outRow.model); event.accepted = true;
                                }
                            }
                            Rectangle {
                                anchors.fill: parent
                                anchors.leftMargin: ui.s(6); anchors.rightMargin: ui.s(6)
                                radius: ui.radiusSmall
                                color: outRow.activeFocus ? ui.selection : outMouse.containsMouse ? ui.hover : "transparent"
                                border.width: outRow.activeFocus ? 1 : 0
                                border.color: ui.selectionOutline
                            }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: ui.s(12); anchors.rightMargin: ui.s(12)
                                spacing: ui.s(8)
                                OutlineIcon {
                                    Layout.preferredWidth: ui.iconSize; Layout.preferredHeight: ui.iconSize
                                    name: outRow.model.resolved ? "file" : panel.isWebLink(outRow.model) ? "link" : "file-plus"
                                    color: ui.text
                                    opacity: outRow.model.resolved || panel.isWebLink(outRow.model) ? 0.75 : 0.35
                                }
                                Label {
                                    id: outLabel
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignLeft
                                    text: outRow.model.resolved ? outRow.model.title
                                          + (outRow.model.anchor !== "" ? " › " + outRow.model.anchor.replace(/^\^/, "") : "")
                                          : outRow.model.target
                                    color: outRow.model.resolved ? ui.text : panel.isWebLink(outRow.model) ? ui.accent : ui.muted
                                    font.family: ui.uiFont; font.pixelSize: ui.small
                                    elide: Text.ElideRight; textFormat: Text.PlainText
                                    // Unresolved: a dashed underline, drawn.
                                    Row {
                                        visible: !outRow.model.resolved && !panel.isWebLink(outRow.model)
                                        x: 0
                                        y: outLabel.baselineOffset + ui.s(2)
                                        spacing: ui.s(2)
                                        Repeater {
                                            model: outRow.model.resolved ? 0 : Math.ceil(Math.min(outLabel.width, outLabel.implicitWidth) / ui.s(5))
                                            Rectangle { width: ui.s(3); height: 1; color: ui.faint }
                                        }
                                    }
                                }
                                Label {
                                    visible: !outRow.model.resolved || outRow.model.count > 1
                                    text: outRow.model.resolved ? "×" + outRow.model.count : panel.isWebLink(outRow.model) ? qsTr("Open") : qsTr("Create")
                                    color: ui.faint
                                    font.family: ui.uiFont; font.pixelSize: ui.caption
                                    font.features: ui.tabularNumbers
                                }
                            }
                            MouseArea {
                                id: outMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: panel.openOutgoing(outRow.model)
                                onPositionChanged: mouse => {
                                    if (outRow.model.resolved && panel.pagePreview)
                                        panel.pagePreview.track(outRow, mouse.x, mouse.y, outRow.model.path, 0, mouse.modifiers, 600);
                                    const card = outRow.Window.window ? outRow.Window.window.webLinkCard : null;
                                    if (card && panel.isWebLink(outRow.model)) card.track(outRow, mouse.x, mouse.y, outRow.model.target);
                                }
                                onExited: {
                                    if (panel.pagePreview) panel.pagePreview.leave(outRow);
                                    const card = outRow.Window.window ? outRow.Window.window.webLinkCard : null;
                                    if (card) card.leave(outRow);
                                }
                            }
                            ToolTip.visible: outMouse.containsMouse && !outRow.model.resolved && !panel.isWebLink(outRow.model)
                            ToolTip.delay: 450
                            ToolTip.text: qsTr("%1 doesn't exist yet. Click to create it.").arg(outRow.model.target)
                        }
                    }
                    EmptyNote {
                        ui: panel.ui
                        visible: panel.outgoingOpen && (!panel.vaultIndex || panel.vaultIndex.outgoing.count === 0)
                        leftPadding: ui.s(12)
                        text: qsTr("This note links nowhere yet. Type [[ to link a note.")
                    }
                }
            }

            // ---- Outline -----------------------------------------------------
            Flickable {
                id: outlineFlick
                objectName: "outlineTab"
                clip: true
                contentHeight: outlineBody.implicitHeight + ui.s(16)
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Column {
                    id: outlineBody
                    width: outlineFlick.width
                    PanelSection {
                        ui: panel.ui
                        label: qsTr("Headings")
                        count: panel.outlineRows.length
                        foldable: false
                        activeFocusOnTab: false
                        actions: panel.outlineRows.some((h, i) => panel.hasChildren(i))
                                 ? [{ id: "fold", icon: panel.anyFolded ? "chevron-down" : "chevron-up",
                                      tooltip: panel.anyFolded ? qsTr("Expand all") : qsTr("Collapse all") }] : []
                        onActionTriggered: panel.setAllFolded(!panel.anyFolded)
                    }
                    Repeater {
                        model: panel.visibleOutline
                        delegate: Item {
                            id: headingRow
                            required property var modelData
                            readonly property var heading: modelData.heading
                            readonly property bool isCurrent: modelData.index === panel.currentHeading
                            objectName: "outlineRow"
                            property alias title: headingLabel.text
                            width: outlineBody.width
                            height: ui.s(24)
                            activeFocusOnTab: true
                            Accessible.role: Accessible.Button
                            Accessible.name: heading.title
                            Accessible.expandable: !!modelData.children
                            Accessible.expanded: !!modelData.children && !panel.collapsed[panel.headingKey(heading)]
                            Accessible.selected: isCurrent
                            Accessible.onPressAction: if (panel.pane) panel.pane.jumpTo(heading.position)
                            onActiveFocusChanged: if (activeFocus) panel.ensureVisible(outlineFlick, this)
                            Keys.onPressed: event => {
                                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                    if (panel.pane) panel.pane.jumpTo(heading.position);
                                    event.accepted = true;
                                } else if (modelData.children && (event.key === Qt.Key_Space
                                           || event.key === (panel.collapsed[panel.headingKey(heading)] ? Qt.Key_Right : Qt.Key_Left))) {
                                    panel.toggleFold(heading);
                                    event.accepted = true;
                                }
                            }
                            Rectangle {
                                anchors.fill: parent
                                anchors.leftMargin: ui.s(6); anchors.rightMargin: ui.s(6)
                                radius: ui.radiusSmall
                                color: headingRow.activeFocus ? ui.selection : rowMouse.containsMouse ? ui.hover : "transparent"
                                border.width: headingRow.activeFocus ? 1 : 0
                                border.color: ui.selectionOutline
                            }
                            // The heading holding the caret: a 2 px accent edge.
                            Rectangle {
                                objectName: "outlineCurrentEdge"
                                visible: headingRow.isCurrent
                                x: ui.s(6)
                                anchors.verticalCenter: parent.verticalCenter
                                width: 2; height: ui.s(16)
                                color: ui.accent
                            }
                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (panel.pane) panel.pane.jumpTo(headingRow.heading.position)
                            }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: ui.s(12) + ui.s(12) * Math.min(4, headingRow.heading.level - panel.outlineTopLevel)
                                anchors.rightMargin: ui.s(12)
                                spacing: ui.s(2)
                                Item {
                                    Layout.preferredWidth: ui.s(16); Layout.fillHeight: true
                                    OutlineIcon {
                                        anchors.centerIn: parent
                                        visible: headingRow.modelData.children
                                        width: ui.smallIconSize; height: ui.smallIconSize
                                        name: panel.collapsed[panel.headingKey(headingRow.heading)] ? "chevron-right" : "chevron-down"
                                        color: ui.text
                                        opacity: foldMouse.containsMouse ? 1 : 0.75
                                    }
                                    MouseArea {
                                        id: foldMouse
                                        anchors.fill: parent
                                        enabled: headingRow.modelData.children
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: panel.toggleFold(headingRow.heading)
                                    }
                                }
                                Label {
                                    id: headingLabel
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignLeft
                                    text: headingRow.heading.title
                                    color: headingRow.isCurrent ? ui.text : ui.muted
                                    font.family: ui.uiFont; font.pixelSize: ui.small
                                    font.weight: headingRow.isCurrent ? Font.Medium : Font.Normal
                                    elide: Text.ElideRight; textFormat: Text.PlainText
                                }
                            }
                        }
                    }
                    EmptyNote {
                        ui: panel.ui
                        visible: panel.outlineRows.length === 0
                        text: qsTr("Headings you write appear here.")
                    }
                }
            }

            // ---- Info --------------------------------------------------------
            Flickable {
                id: infoFlick
                objectName: "infoTab"
                clip: true
                contentHeight: infoBody.implicitHeight + ui.s(16)
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Column {
                    id: infoBody
                    width: infoFlick.width

                    PanelSection {
                        ui: panel.ui
                        label: qsTr("Properties")
                        count: panel.vaultIndex ? panel.vaultIndex.properties.count : 0
                        open: panel.propertiesOpen
                        onToggled: panel.propertiesOpen = !panel.propertiesOpen
                    }
                    // W2-B's editor mounts here; until then, a read-only list.
                    Loader {
                        objectName: "propertiesEditorMount"
                        width: parent.width
                        active: panel.propertiesOpen && panel.propertiesEditorSource !== ""
                        visible: active
                        source: panel.propertiesEditorSource
                        onLoaded: {
                            const give = (name, value) => { if (item && name in item) item[name] = value; };
                            give("ui", panel.ui); give("vault", panel.vaultIndex);
                            give("library", panel.library); give("current", panel.current);
                        }
                    }
                    Repeater {
                        model: panel.vaultIndex && panel.propertiesOpen && panel.propertiesEditorSource === "" ? panel.vaultIndex.properties : null
                        delegate: Item {
                            id: propertyRow
                            required property var model
                            objectName: "infoProperty"
                            width: parent ? parent.width : 200
                            height: propertyLine.implicitHeight
                            activeFocusOnTab: panel.canEditProperties || activeFocus
                            Accessible.role: panel.canEditProperties ? Accessible.Button : Accessible.StaticText
                            Accessible.name: model.key + ": " + model.text
                            Accessible.onPressAction: edit()
                            Keys.onReturnPressed: edit()
                            Keys.onEnterPressed: edit()
                            Keys.onSpacePressed: edit()
                            function edit() { if (panel.canEditProperties) panel.pane.editProperty(propertyRow, model.key); }
                            Rectangle {
                                anchors.fill: parent
                                anchors.leftMargin: ui.s(6); anchors.rightMargin: ui.s(6)
                                radius: ui.radiusSmall
                                visible: propertyRow.activeFocus
                                color: ui.selection
                                border.width: 1; border.color: ui.selectionOutline
                            }
                            InfoRow {
                                id: propertyLine
                                width: parent.width
                                ui: panel.ui
                                key: propertyRow.model.key
                                value: propertyRow.model.text
                                tip: propertyRow.model.text.length > 24 ? propertyRow.model.text : ""
                            }
                            // W2-B's property editor opens from the row.
                            MouseArea {
                                anchors.fill: parent
                                enabled: panel.canEditProperties
                                cursorShape: Qt.PointingHandCursor
                                onClicked: propertyRow.edit()
                            }
                        }
                    }
                    Button {
                        id: addProperty
                        objectName: "addPropertyButton"
                        visible: panel.propertiesOpen && panel.canEditProperties && panel.propertiesEditorSource === ""
                        x: ui.s(8)
                        implicitHeight: ui.s(24)
                        leftPadding: ui.s(6); rightPadding: ui.s(8); topPadding: 0; bottomPadding: 0
                        topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                        focusPolicy: Qt.TabFocus
                        text: qsTr("+ Add property")
                        contentItem: Label {
                            text: addProperty.text
                            color: addProperty.hovered || addProperty.activeFocus ? ui.text : ui.muted
                            font.family: ui.uiFont; font.pixelSize: ui.small
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: ui.radiusSmall
                            color: addProperty.down ? ui.pressed : addProperty.hovered ? ui.hover : "transparent"
                            border.width: addProperty.activeFocus ? 1 : 0
                            border.color: ui.selectionOutline
                        }
                        onClicked: panel.pane.editProperty(addProperty, "")
                    }
                    EmptyNote {
                        ui: panel.ui
                        visible: panel.propertiesOpen && panel.propertiesEditorSource === "" && (!panel.vaultIndex || panel.vaultIndex.properties.count === 0)
                        text: qsTr("No properties yet.")
                    }

                    PanelSection {
                        ui: panel.ui
                        label: qsTr("File")
                        open: panel.fileOpen
                        onToggled: panel.fileOpen = !panel.fileOpen
                    }
                    Column {
                        visible: panel.fileOpen
                        width: parent.width
                        InfoRow {
                            objectName: "infoPath"
                            ui: panel.ui
                            key: qsTr("Path")
                            value: panel.currentPath !== "" ? panel.location(panel.currentPath) : qsTr("Not saved yet")
                            tip: panel.currentPath
                            middleElide: true
                        }
                        InfoRow {
                            ui: panel.ui
                            visible: value !== ""
                            key: qsTr("Size")
                            value: panel.formatSize(panel.fileInfo.size)
                        }
                        InfoRow {
                            ui: panel.ui
                            visible: value !== ""
                            key: qsTr("Created")
                            value: panel.formatDate(panel.fileInfo.created)
                        }
                        InfoRow {
                            ui: panel.ui
                            visible: value !== ""
                            key: qsTr("Modified")
                            value: panel.formatDate(panel.fileInfo.modified)
                        }
                    }

                    PanelSection {
                        ui: panel.ui
                        label: qsTr("Stats")
                        open: panel.statsOpen
                        onToggled: panel.statsOpen = !panel.statsOpen
                    }
                    Column {
                        visible: panel.statsOpen && panel.current !== null
                        width: parent.width
                        InfoRow {
                            ui: panel.ui
                            key: qsTr("Words")
                            value: panel.current ? panel.formatCount(panel.current.wordCount) : ""
                        }
                        InfoRow {
                            ui: panel.ui
                            visible: panel.current && panel.current.characterCount !== undefined
                            key: qsTr("Characters")
                            value: panel.current && panel.current.characterCount !== undefined ? panel.formatCount(panel.current.characterCount) : ""
                        }
                        InfoRow {
                            ui: panel.ui
                            key: qsTr("Reading time")
                            value: !panel.current ? "" : panel.current.readingMinutes !== undefined
                                   ? qsTr("%Ln min", "", panel.current.readingMinutes)
                                   : qsTr("%Ln min", "", Math.max(1, Math.ceil(panel.current.wordCount / 200)))
                        }
                        InfoRow {
                            ui: panel.ui
                            key: qsTr("Links")
                            value: panel.formatCount(panel.linkCount)
                        }
                        InfoRow {
                            objectName: "infoTasks"
                            ui: panel.ui
                            key: qsTr("Tasks")
                            value: panel.tasksTotal === 0 ? qsTr("None")
                                   : qsTr("%1 of %2 done").arg(panel.formatCount(panel.tasksDone)).arg(panel.formatCount(panel.tasksTotal))
                        }
                    }
                    PanelSection {
                        ui: panel.ui
                        label: qsTr("Local graph")
                        visible: panel.currentPath !== ""
                        open: panel.graphOpen
                        onToggled: panel.graphOpen = !panel.graphOpen
                    }
                    Loader {
                        id: localGraphLoader
                        readonly property bool holdsFocus: !!item && item.keyboardInside
                        onHoldsFocusChanged: if (holdsFocus) panel.ensureVisible(infoFlick, localGraphLoader)
                        x: panel.ui.gap8
                        width: parent.width - 2 * x
                        height: active ? panel.ui.s(230) : 0
                        active: panel.visible && panel.tab === "info" && panel.graphOpen
                                && panel.currentPath !== "" && !!panel.library
                        sourceComponent: GraphView {
                            ui: panel.ui
                            library: panel.library
                            path: panel.currentPath
                            local: true
                            onActivated: (url, newTab) => panel.openAt(url, 0, newTab)
                        }
                    }
                }
            }

            // ---- Graph: the whole vault, with the open note ringed ----------
            Loader {
                id: globalGraphLoader
                objectName: "graphTab"
                active: panel.visible && panel.tab === "graph" && !!panel.library
                sourceComponent: GraphView {
                    ui: panel.ui
                    library: panel.library
                    path: panel.currentPath
                    local: false
                    compact: true
                    onActivated: (url, newTab) => panel.openAt(url, 0, newTab)
                }
            }
        }
    }
}
