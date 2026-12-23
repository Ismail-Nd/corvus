import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: view
    objectName: "bookmarksView"
    spacing: 0
    UiTokens { id: defaults }
    property var ui: defaults
    property var workspace: null
    property var library: null
    property var sidebar: null
    readonly property var marks: workspace ? workspace.bookmarks : []
    property var folded: ({})
    property int editing: -1
    property int dragging: -1
    property int target: -1
    property string placement
    readonly property var visibleRows: {
        const result = [];
        let hiddenBelow = -1;
        for (let i = 0; i < marks.length; ++i) {
            const item = marks[i];
            if (hiddenBelow >= 0 && item.depth > hiddenBelow) continue;
            hiddenBelow = folded[i] && item.type === "group" ? item.depth : -1;
            result.push(i);
        }
        return result;
    }
    onMarksChanged: { editing = -1; folded = ({}); }
    function toggle(index) {
        const next = Object.assign({}, folded);
        next[index] = !next[index];
        folded = next;
    }
    function position(mark) {
        if (!mark.subpath || typeof vault === "undefined") return 0;
        const resolved = vault.resolveAnchor(mark.subpath, mark.absolutePath);
        return resolved.position || 0;
    }
    function activate(index) {
        const mark = marks[index];
        if (!mark) return;
        if (mark.type === "group") toggle(index);
        else if (mark.type === "search") sidebar.restoreSearch(mark);
        else if (mark.type === "folder" && mark.absolutePath) sidebar.revealFolder(mark.path);
        else if (mark.type === "file" && mark.absolutePath) {
            if (mark.subpath && library.resolveWikiLink(mark.absolutePath) === mark.absolutePath)
                sidebar.openAt(mark.url, position(mark));
            else {
                library.openNote(mark.absolutePath);
                sidebar.dismissed();
            }
        }
    }
    function over(point) {
        target = -1;
        if (point.x < 0 || point.x > list.width || point.y < 0 || point.y > list.height) return;
        const y = point.y + list.contentY;
        const row = list.itemAt(point.x, y);
        if (!row) {
            if (y >= list.contentHeight) { target = marks.length; placement = "after"; }
            return;
        }
        target = visibleRows[list.indexAt(point.x, y)];
        const fraction = (y - row.y) / row.height;
        placement = marks[target].type === "group" && fraction > 0.23 && fraction < 0.77 ? "inside"
                    : fraction < 0.5 ? "before" : "after";
    }
    function drop() {
        const from = dragging, to = target, where = placement;
        dragging = target = -1;
        if (from >= 0 && to >= 0) Qt.callLater(workspace.moveBookmark, from, to, where);
    }
    function beginRename() {
        if (list.currentIndex < 0 || !list.activeFocus) return false;
        editing = visibleRows[list.currentIndex];
        return true;
    }
    function focusList() { list.forceActiveFocus(); }
    SectionHeading {
        ui: view.ui
        Layout.fillWidth: true
        text: qsTr("Bookmarks")
        foldable: false
        actionIcon: "folder-plus"
        actionTooltip: qsTr("New bookmark group")
        onActionClicked: groupName.open()
    }
    Label {
        Layout.fillWidth: true
        Layout.leftMargin: view.ui.gap16
        Layout.rightMargin: view.ui.gap16
        Layout.topMargin: view.ui.gap4
        visible: !view.marks.length
        text: qsTr("Right-click a note to bookmark it.")
        font.family: view.ui.uiFont
        font.pixelSize: view.ui.small
        color: view.ui.muted
        wrapMode: Text.Wrap
    }
    ListView {
        id: list
        objectName: "bookmarkList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        activeFocusOnTab: true
        Accessible.role: Accessible.Tree
        Accessible.name: qsTr("Bookmarks")
        Keys.onPressed: event => { if (currentItem && currentItem.openMenu(event)) event.accepted = true; }
        model: view.visibleRows
        ScrollBar.vertical: ScrollBar { width: view.ui.gap6 }
        Keys.onReturnPressed: view.activate(view.visibleRows[currentIndex])
        Keys.onEnterPressed: view.activate(view.visibleRows[currentIndex])
        Keys.onEscapePressed: view.sidebar.dismissed()
        Keys.onDeletePressed: if (currentIndex >= 0) view.workspace.removeBookmark(view.visibleRows[currentIndex])
        delegate: SidebarRow {
            id: row
            required property int index
            required property int modelData
            readonly property var mark: view.marks[modelData] || ({})
            readonly property string name: (mark.path || "").split("/").pop().replace(/\.md$/i, "")
            objectName: "bookmark:" + modelData
            width: list.width
            ui: view.ui
            depth: mark.depth || 0
            indentGuides: true
            expandable: mark.type === "group"
            expanded: !view.folded[modelData]
            label: mark.title || mark.query || (mark.subpath || "").slice(1) || name
            detail: mark.subpath ? name : ""
            iconName: expandable ? (expanded ? "folder-open" : "folder") : mark.type === "search" ? "search"
                      : mark.type === "folder" ? "folder" : mark.subpath ? "hash" : "file"
            current: mark.type === "file" && !mark.subpath && view.library && mark.absolutePath === view.library.currentPath
            keySelected: list.activeFocus && ListView.isCurrentItem
            dropTarget: view.target === modelData && view.placement === "inside"
            renaming: view.editing === modelData
            onRenameAccepted: function(text) { view.editing = -1; view.workspace.renameBookmark(modelData, text); }
            onRenameCanceled: view.editing = -1
            onClicked: view.activate(modelData)
            onToggled: view.toggle(modelData)
            onPressedAt: list.currentIndex = index
            onContextRequested: function(x, y) { bookmarkMenu.entry = modelData; bookmarkMenu.popup(row, x, y); }
            HoverHandler {
                readonly property var preview: view.Window.window ? view.Window.window.pagePreview : null
                onPointChanged: if (hovered && preview && row.mark.type === "file" && view.dragging < 0)
                    preview.track(row, point.position.x, point.position.y, row.mark.absolutePath,
                                  view.position(row.mark), point.modifiers, 600)
                onHoveredChanged: if (preview && !hovered) preview.leave(row)
            }
            DragHandler {
                target: null
                enabled: !row.renaming
                onActiveChanged: {
                    if (active) view.dragging = row.modelData;
                    else view.drop();
                }
                onCentroidChanged: if (active) view.over(row.mapToItem(list, centroid.position))
            }
            Rectangle {
                visible: view.target === row.modelData && view.placement !== "inside"
                         || (view.target === view.marks.length && row.index === list.count - 1)
                x: row.ui.gap8
                y: view.placement === "before" ? 0 : row.height - height
                height: row.ui.gap2
                width: row.width - 2 * x
                color: row.ui.accent
            }
        }
    }
    IslandMenu {
        id: bookmarkMenu
        ui: view.ui
        property int entry: -1
        IslandMenuItem { iconName: "edit"; text: qsTr("Rename…"); onTriggered: Qt.callLater(function() { view.editing = bookmarkMenu.entry; }) }
        IslandMenuItem { iconName: "trash"; text: qsTr("Remove bookmark"); onTriggered: view.workspace.removeBookmark(bookmarkMenu.entry) }
    }
    NoteDialog {
        id: groupName
        parent: Overlay.overlay
        ui: view.ui
        containerWidth: parent ? parent.width : 0
        containerHeight: parent ? parent.height : 0
        title: qsTr("New bookmark group")
        acceptText: qsTr("Create")
        onAcceptedText: function(name) { view.workspace.addBookmark("group", name); }
    }
}
