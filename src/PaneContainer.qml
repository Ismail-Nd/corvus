import QtQuick
import QtQuick.Controls
import QtQml.Models

// Keep the editor repeater independent of the split tree. Moving a tab or
// collapsing a pane only changes its bounds, never its document or undo stack.
Item {
    id: root
    required property var ui
    required property var host
    readonly property var workspace: host.workspace
    readonly property var panes: workspace.panes
    readonly property int count: editors.count
    readonly property int header: host.chromeHidden ? 0 : ui.documentHeaderHeight
    function itemAt(index) { return editors.itemAt(index); }
    function quoteTarget(reference) {
        // Prefer a note shown beside the reference; a PDF opened as a tab
        // quotes into the note it was opened from in the same pane.
        let best = null, near = null;
        for (let i = 0; i < count; ++i) {
            const note = itemAt(i);
            if (!note || !note.textEdit || note.backend === host.graphDocument)
                continue;
            if (!note.backend.fileUrl.toString() && !note.textEdit.length) continue;
            if (note.paneId === reference.paneId) {
                if (!near || note.lastActive > near.lastActive) near = note;
            } else if (!best || note.lastActive > best.lastActive) best = note;
        }
        return best || near;
    }
    function saveReferences() {
        for (let i = 0; i < editors.count; ++i) {
            const pane = itemAt(i);
            if (pane && pane.referenceKind) pane.savePosition();
        }
    }

    readonly property var geometry: {
        const leaves = [], gaps = [], gap = ui.islandGap;
        function layout(node, path, x, y, w, h) {
            if (typeof node === "number") {
                leaves[node] = Qt.rect(x, y, w, h);
                return;
            }
            const down = node.down;
            const length = Math.max(0, (down ? h : w) - gap);
            const min = Math.min(length / 2, ui.s(down ? 180 : 300));
            const cut = Math.round(Math.max(min, Math.min(length - min, length * node.ratio)));
            gaps.push({ path, down, length, min, origin: down ? y : x,
                         rect: down ? Qt.rect(x, y + cut, w, gap) : Qt.rect(x + cut, y, gap, h) });
            layout(node.a, path + "a", x, y, down ? w : cut, down ? cut : h);
            layout(node.b, path + "b", down ? x : x + cut + gap, down ? y + cut + gap : y,
                   down ? w : length - cut, down ? length - cut : h);
        }
        layout(workspace.paneTree, "", 0, 0, width, height);
        return { leaves, gaps };
    }
    function bounds(i) { return geometry.leaves[i] || Qt.rect(0, 0, 0, 0); }
    function focusDirection(dx, dy) {
        const current = bounds(workspace.activePane);
        const cx = current.x + current.width / 2, cy = current.y + current.height / 2;
        let best = -1, distance = Infinity;
        for (let i = 0; i < panes.length; ++i) {
            const r = bounds(i);
            const x = r.x + r.width / 2 - cx, y = r.y + r.height / 2 - cy;
            const forward = dx * x + dy * y;
            const sideways = Math.max(0, Math.abs(dx ? y : x) - (dx ? r.height : r.width) / 2);
            if (forward > 0 && forward + 3 * sideways < distance) {
                distance = forward + 3 * sideways;
                best = i;
            }
        }
        if (best >= 0) { workspace.focusPane(best); host.focusEditor(); }
    }

    Repeater {
        id: islands
        model: root.panes.length
        delegate: Island {
            id: island
            required property int index
            objectName: index === 0 ? "documentIsland" : "paneIsland" + index
            readonly property bool home: !!root.panes[index]?.home
            height: home ? root.header : box.height
            radius: root.host.chromeHidden ? 0 : ui.islandRadius
            border.width: root.host.chromeHidden ? 0 : 1
            shadow: root.host.chromeHidden ? null : ui.shadowIsland
            readonly property rect box: root.bounds(index)
            x: box.x; y: box.y; width: box.width
            ui: root.ui
            border.color: root.panes.length > 1 && index === root.workspace.activePane
                          ? ui.withAlpha(ui.accent, 0.5) : ui.islandBorder
            readonly property alias strip: tabStrip
            TabStrip {
                id: tabStrip
                objectName: "topBar"
                ui: root.ui
                host: root.host
                workspace: root.workspace
                paneIndex: island.index
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.max(0, parent.width - 2)
                height: root.header
                visible: !root.host.chromeHidden
                opacity: root.host.chromeOpacity
            }
        }
    }

    Repeater {
        id: editors
        objectName: "documents"
        model: root.workspace
        delegate: DelegateChooser {
            role: "referenceKind"
            DelegateChoice {
                roleValue: ""
                delegate: DocumentPane {
                    required property var document
                    required property int index
                    required property int paneId
                    readonly property rect box: root.bounds(paneId)
                    x: box.x + 1
                    y: box.y + root.header + 1
                    width: Math.max(0, box.width - 2)
                    height: Math.max(0, box.height - root.header - (root.host.chromeHidden ? 1 : ui.islandRadius))
                    clip: true
                    backend: document
                    hostWindow: root.host
                    workspace: root.workspace
                    ui: root.ui
                    tabIndex: index
                    chromeHidden: root.host.focusMode
                    typewriter: root.host.typewriterMode || root.host.focusMode
                    visible: !!root.panes[paneId] && root.panes[paneId].active === index
                    onCloseReady: root.host.finishTabClose(index)
                    TapHandler {
                        acceptedButtons: Qt.AllButtons
                        onPressedChanged: if (pressed) root.workspace.focusPane(parent.paneId)
                    }
                }
            }
            DelegateChoice {
                roleValue: "home"
                delegate: HomePane {
                    required property int paneId
                    readonly property rect box: root.bounds(paneId)
                    x: box.x; y: box.y + root.header + ui.islandGap
                    width: box.width
                    height: Math.max(0, box.height - root.header - ui.islandGap)
                    ui: root.ui
                    host: root.host
                    visible: !!root.panes[paneId] && root.panes[paneId].active === index
                    TapHandler {
                        acceptedButtons: Qt.AllButtons
                        onPressedChanged: if (pressed) root.workspace.focusPane(parent.paneId)
                    }
                }
            }
            DelegateChoice {
                roleValue: "base"
                delegate: BasePane {
                    required property int paneId
                    readonly property rect box: root.bounds(paneId)
                    x: box.x + 1
                    y: box.y + root.header + 1
                    width: Math.max(0, box.width - 2)
                    height: Math.max(0, box.height - root.header - ui.islandRadius)
                    ui: root.ui
                    host: root.host
                    visible: !!root.panes[paneId] && root.panes[paneId].active === index
                    TapHandler {
                        acceptedButtons: Qt.AllButtons
                        onPressedChanged: if (pressed) root.workspace.focusPane(parent.paneId)
                    }
                }
            }
            DelegateChoice {
                delegate: ReferencePane {
                    required property int paneId
                    readonly property rect box: root.bounds(paneId)
                    x: box.x + 1
                    y: box.y + root.header + 1
                    width: Math.max(0, box.width - 2)
                    height: Math.max(0, box.height - root.header - ui.islandRadius)
                    ui: root.ui
                    host: root.host
                    visible: !!root.panes[paneId] && root.panes[paneId].active === index
                }
            }
        }
    }

    Repeater {
        model: root.panes.length
        delegate: Item {
            id: overlay
            required property int index
            readonly property rect box: root.bounds(index)
            readonly property int row: root.panes[index] ? root.panes[index].active : -1
            x: box.x; y: box.y; width: box.width; height: box.height
            FloatingDock {
                id: dock
                objectName: "statusBar"
                ui: root.ui
                host: root.host
                pane: overlay.row >= 0 && overlay.row < root.count ? root.itemAt(overlay.row) : null
                current: pane ? pane.backend : root.host.current
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.bottomMargin: ui.gap16
                TapHandler {
                    acceptedButtons: Qt.AllButtons
                    onPressedChanged: if (pressed) root.workspace.focusPane(overlay.index)
                }
            }
            DropArea {
                id: dropZone
                anchors.fill: parent
                keys: ["corvus-tab", "corvus/note", "corvus/files"]
                property var strip: null
                property string edge: ""
                function targetAt(point) {
                    strip = islands.itemAt(overlay.index)?.strip || null;
                    const header = point.y <= root.header;
                    const group = header && strip ? strip.groupAt(mapToItem(strip, point.x, point.y)) : 0;
                    if (strip) strip.dropGroup = group;
                    edge = "";
                    if (!header && root.panes.length < 16) {
                        const x = Math.min(point.x, width - point.x);
                        const y = Math.min(point.y - root.header, height - point.y);
                        if (x <= y && x < Math.min(width / 4, root.ui.s(96)))
                            edge = point.x < width / 2 ? "left" : "right";
                        else if (y < Math.min((height - root.header) / 4, root.ui.s(96)))
                            edge = point.y < height / 2 ? "top" : "bottom";
                    }
                    return group;
                }
                onEntered: drag => targetAt(drag)
                onPositionChanged: drag => targetAt(drag)
                onExited: if (strip) strip.dropGroup = 0
                onDropped: drop => {
                    const group = targetAt(drop);
                    const header = drop.y <= root.header;
                    const rows = drop.source.rows ? drop.source.rows() : [];
                    const paths = drop.source.paths ? drop.source.paths.slice() : [];
                    if (strip) strip.dropGroup = 0;
                    drop.acceptProposedAction();
                    drop.source.finishDrop();
                    // Let the drag finish before moving or destroying delegates.
                    Qt.callLater(root.workspace.dropNotes, rows, paths, overlay.index, group, edge, header);
                }
                Rectangle {
                    objectName: "snapPreview" + overlay.index
                    readonly property string edge: dropZone.edge
                    visible: dropZone.containsDrag && !dropZone.strip?.dropGroup
                    width: parent.width * (edge === "left" || edge === "right" ? 0.5 : 1)
                    height: parent.height * (edge === "top" || edge === "bottom" ? 0.5 : 1)
                    x: edge === "right" ? width : 0
                    y: edge === "bottom" ? height : 0
                    radius: root.ui.islandRadius
                    color: root.ui.withAlpha(root.ui.accent, 0.1)
                    border.color: root.ui.accent
                }
            }
        }
    }

    Repeater {
        model: root.geometry.gaps.length
        delegate: MouseArea {
            required property int index
            objectName: "splitHandle" + index
            readonly property var gap: root.geometry.gaps[index] || { rect: Qt.rect(0,0,0,0) }
            x: gap.rect.x; y: gap.rect.y; width: gap.rect.width; height: gap.rect.height
            cursorShape: gap.down ? Qt.SplitVCursor : Qt.SplitHCursor
            hoverEnabled: true
            preventStealing: true
            activeFocusOnTab: true
            Accessible.role: Accessible.Splitter
            Accessible.name: qsTr("Pane size")
            Keys.onPressed: event => {
                const by = { [gap.down ? Qt.Key_Up : Qt.Key_Left]: -1, [gap.down ? Qt.Key_Down : Qt.Key_Right]: 1 }[event.key];
                if (event.key === Qt.Key_Home) root.workspace.resizeSplit(gap.path, 0.5);
                else if (by && gap.length) {
                    const at = (gap.down ? y : x) - gap.origin + by * root.ui.gap24;
                    root.workspace.resizeSplit(gap.path, Math.max(gap.min, Math.min(gap.length - gap.min, at)) / gap.length);
                } else return;
                event.accepted = true;
            }
            onDoubleClicked: root.workspace.resizeSplit(gap.path, 0.5)
            onPositionChanged: mouse => {
                if (!pressed || !gap.length) return;
                const pos = mapToItem(root, mouse.x, mouse.y);
                const offset = (gap.down ? pos.y : pos.x) - gap.origin - root.ui.islandGap / 2;
                root.workspace.resizeSplit(gap.path, Math.max(gap.min, Math.min(gap.length - gap.min, offset)) / gap.length);
            }
            Rectangle {
                anchors.centerIn: parent
                width: parent.gap.down ? root.ui.s(40) : root.ui.s(3)
                height: parent.gap.down ? root.ui.s(3) : root.ui.s(40)
                radius: root.ui.gap2
                color: parent.containsMouse || parent.pressed || parent.activeFocus ? root.ui.accent : root.ui.outline
            }
        }
    }

    function showHistory() { history.open(); }
    function saveLayout() { saveDialog.open(); }
    function loadLayout() { loadDialog.open(); }

    SnapshotSheet { id: history; host: root.host; ui: root.ui }
    NoteDialog {
        id: saveDialog
        parent: Overlay.overlay
        ui: root.ui
        containerWidth: root.host.width
        containerHeight: root.host.height
        title: qsTr("Save workspace")
        hint: qsTr("Save the panes, file tabs and sidebars in this vault.")
        acceptText: qsTr("Save")
        onAcceptedText: name => {
            const h = root.host;
            if (!root.workspace.saveWorkspace(name, { sidebar: h.sidebarVisible, inspector: h.inspectorVisible,
                                                      width: h.sidebarSize, list: h.noteListVisible }))
                h.showToast(qsTr("Could not save workspace."));
        }
        onClosed: root.host.focusEditor()
    }
    Popup {
        id: loadDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(root.ui.s(400), root.host.width - root.ui.gap24)
        padding: root.ui.gap16
        modal: true
        Overlay.modal: Rectangle { color: root.ui.scrim }
        focus: true
        background: Island { ui: root.ui; color: ui.floating }
        onClosed: Qt.callLater(root.host.focusEditor)
        contentItem: Column {
            spacing: root.ui.gap12
            Label {
                text: qsTr("Load workspace")
                font.family: root.ui.uiFont
                font.pixelSize: root.ui.title
                font.weight: Font.DemiBold
                color: root.ui.text
            }
            ListView {
                width: parent.width
                height: Math.min(contentHeight, root.host.height / 2)
                clip: true
                focus: true
                model: root.workspace.workspaceNames
                Keys.onReturnPressed: if (currentItem) currentItem.clicked()
                delegate: ItemDelegate {
                    required property string modelData
                    width: ListView.view.width
                    height: root.ui.tallRowHeight
                    highlighted: ListView.isCurrentItem
                    background: Rectangle {
                        radius: root.ui.gap8
                        color: parent.highlighted || parent.hovered ? root.ui.hover : "transparent"
                    }
                    contentItem: Label {
                        text: parent.modelData
                        textFormat: Text.PlainText
                        color: root.ui.text
                        font.family: root.ui.uiFont
                        font.pixelSize: root.ui.body
                        elide: Text.ElideRight
                    }
                    onClicked: {
                        const state = root.workspace.loadWorkspace(modelData);
                        loadDialog.close();
                        const h = root.host;
                        if (!state.loaded) {
                            h.showToast(qsTr("Save your changes before loading a workspace."));
                            return;
                        }
                        h.sidebarVisible = state.sidebar;
                        h.inspectorVisible = state.inspector;
                        h.sidebarSize = state.width;
                        h.noteListVisible = state.list;
                    }
                }
            }
        }
    }
}
