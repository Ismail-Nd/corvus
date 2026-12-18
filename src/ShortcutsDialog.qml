import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Every key the app answers to, read from the command registry so it can't
// drift from what the keys do: grouped like the palette, each key as caps on
// the right, and a search field on top that filters by name or key. A few
// editor keys that aren't commands (find next, follow a link) are listed
// under Editor.
Dialog {
    id: root
    objectName: "shortcutsDialog"

    property bool darkMode: true
    // The window's surface tokens, so the sheet sits on the same floating
    // surface as the palette, with the desktop's corners.
    property color surfaceColor: darkMode ? "#1a1a1a" : "#ffffff"
    property color outlineColor: darkMode ? "#343434" : "#d8d8d8"
    property int cornerRadius: 0
    property color textColor: darkMode ? "#d0d0d0" : "#42464c"
    property color strongTextColor: textColor
    property color activeButtonColor: "#428bca"
    property real textScale: 1
    property int containerWidth: 1280
    property int containerHeight: 820
    property color scrimColor: Qt.rgba(0, 0, 0, 0.65)
    // The registry's entries (Main.qml's `commands`). Without them the sheet
    // reads a registry of its own, which knows every command and key.
    property var registryCommands: []
    readonly property string versionText: "Corvus " + Qt.application.version
    readonly property string uiFont: typeof systemFontFamily !== "undefined" && systemFontFamily !== "" ? systemFontFamily : "monospace"

    // Chrome follows the desktop's text size, not the zoom of the writing.
    readonly property real chromeScale: typeof backend !== "undefined" && backend.desktopTextScale !== undefined ? backend.desktopTextScale : textScale
    function s(px) { return Math.max(1, Math.round(px * chromeScale)); }
    function ink(alpha) { return Qt.rgba(textColor.r, textColor.g, textColor.b, alpha); }

    CommandRegistry { id: ownRegistry }
    readonly property var source: registryCommands && registryCommands.length > 0 ? registryCommands : ownRegistry.entries
    readonly property var groupOrder: ["navigation", "note", "view", "insert", "vault", "editor"]
    readonly property var editorKeys: [
        { id: "find-next", title: qsTr("Next match in find"), keys: ["Ctrl+G", "Enter"], group: "editor" },
        { id: "find-previous", title: qsTr("Previous match in find"), keys: ["Shift+Enter"], group: "editor" },
        { id: "find-close", title: qsTr("Close find"), keys: ["Escape"], group: "editor" },
        { id: "follow-link", title: qsTr("Follow link or toggle task"), keys: ["Ctrl+Enter"], group: "editor" },
        { id: "zoom-scroll", title: qsTr("Change text size"), keys: ["Ctrl+scroll"], group: "editor" }
    ]
    readonly property var groupTitles: ({
        navigation: qsTr("Navigation"), note: qsTr("Note"), view: qsTr("View"),
        insert: qsTr("Insert"), vault: qsTr("Vault"), editor: qsTr("Editor")
    })

    // Rows: a group label, then that group's commands with keys.
    readonly property var shortcuts: {
        const q = filter.text.trim().toLowerCase();
        const all = source.filter(function(c) { return c.keys && c.keys.length > 0; }).concat(editorKeys);
        const matching = all.filter(function(c) {
            return q === "" || (c.title + " " + c.keys.join(" ")).toLowerCase().indexOf(q) >= 0;
        });
        let out = [];
        for (let g = 0; g < groupOrder.length; ++g) {
            const members = matching.filter(function(c) { return c.group === groupOrder[g]; });
            if (members.length === 0) continue;
            out.push({ header: true, title: groupTitles[groupOrder[g]] });
            members.forEach(function(c) { out.push({ header: false, id: c.id, title: c.title, keys: c.keys }); });
        }
        return out;
    }
    readonly property int commandCount: shortcuts.filter(function(r) { return !r.header; }).length

    function keyParts(sequence) {
        const parts = sequence.endsWith("++") ? sequence.slice(0, -2).split("+").concat(["+"]) : sequence.split("+");
        return parts.map(function(p) { return p === "Meta" ? "Super" : p; });
    }

    title: qsTr("Keyboard shortcuts")
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    implicitWidth: s(640)
    implicitHeight: s(600)
    width: Math.max(0, Math.min(implicitWidth, containerWidth - 32))
    height: Math.max(0, Math.min(implicitHeight, containerHeight - 32))
    x: Math.round((containerWidth - width) / 2)
    y: Math.round((containerHeight - height) / 2)
    padding: 0
    topPadding: 0
    bottomPadding: 0
    enter: Transition {}
    exit: Transition {}

    onOpened: { filter.text = ""; filter.forceActiveFocus(); }

    Overlay.modal: Rectangle { color: root.scrimColor }

    background: Rectangle {
        color: root.surfaceColor
        border.color: root.outlineColor
        border.width: 1
        radius: root.cornerRadius
    }

    header: ColumnLayout {
        spacing: 0
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: root.s(40)
            Layout.leftMargin: root.s(16)
            Layout.rightMargin: root.s(16)
            spacing: root.s(8)
            Label {
                text: root.title
                color: root.strongTextColor
                font.family: root.uiFont
                font.pixelSize: root.s(14)
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            Label {
                objectName: "versionLabel"
                text: root.versionText
                visible: Qt.application.version.length > 0
                color: root.ink(0.65)
                font.family: root.uiFont
                font.pixelSize: root.s(11)
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: root.ink(0.06) }
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: root.s(40)
            Layout.leftMargin: root.s(16)
            Layout.rightMargin: root.s(16)
            spacing: root.s(8)
            OutlineIcon {
                name: "search"
                color: root.ink(0.55)
                Layout.preferredWidth: root.s(14)
                Layout.preferredHeight: root.s(14)
            }
            TextInput {
                id: filter
                objectName: "shortcutSearch"
                Layout.fillWidth: true
                Layout.fillHeight: true
                verticalAlignment: TextInput.AlignVCenter
                color: root.strongTextColor
                selectionColor: root.ink(0.2)
                selectedTextColor: root.strongTextColor
                font.family: root.uiFont
                font.pixelSize: root.s(14)
                clip: true
                Accessible.name: filterPlaceholder.text
                Keys.onDownPressed: shortcutsScroll.ScrollBar.vertical.increase()
                Keys.onUpPressed: shortcutsScroll.ScrollBar.vertical.decrease()
                Label {
                    id: filterPlaceholder
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    visible: filter.text.length === 0
                    text: qsTr("Search shortcuts")
                    color: root.ink(0.65)
                    font: filter.font
                    elide: Text.ElideRight
                }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: root.ink(0.06) }
    }

    contentItem: ScrollView {
        id: shortcutsScroll
        objectName: "shortcutsScroll"
        clip: true
        contentWidth: availableWidth
        contentHeight: shortcutsGrid.implicitHeight + root.s(12)
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        Column {
            id: shortcutsGrid
            objectName: "shortcutsGrid"
            y: root.s(6)
            width: shortcutsScroll.availableWidth

            Repeater {
                model: root.shortcuts
                // Anchored rather than laid out, so a resized window never
                // leaves a row, or its title, at the old width.
                Item {
                    id: shortcutRow
                    objectName: "shortcutRow"
                    required property var modelData
                    x: root.s(16)
                    width: shortcutsGrid.width - root.s(32)
                    height: root.s(28)
                    Label {
                        id: rowTitle
                        anchors.left: parent.left
                        anchors.right: caps.visible ? caps.left : parent.right
                        anchors.rightMargin: caps.visible ? root.s(8) : 0
                        anchors.verticalCenter: shortcutRow.modelData.header ? undefined : parent.verticalCenter
                        anchors.bottom: shortcutRow.modelData.header ? parent.bottom : undefined
                        anchors.bottomMargin: shortcutRow.modelData.header ? root.s(6) : 0
                        text: shortcutRow.modelData.header ? shortcutRow.modelData.title.toUpperCase() : shortcutRow.modelData.title
                        color: shortcutRow.modelData.header ? Qt.rgba(root.activeButtonColor.r, root.activeButtonColor.g, root.activeButtonColor.b, 0.8)
                                                            : root.strongTextColor
                        font.family: root.uiFont
                        font.pixelSize: shortcutRow.modelData.header ? root.s(11) : root.s(13)
                        font.weight: shortcutRow.modelData.header ? Font.Medium : Font.Normal
                        font.letterSpacing: shortcutRow.modelData.header ? 0.4 : 0
                        elide: Text.ElideRight
                    }
                    // Each sequence as caps; alternatives separated by a thin gap.
                    Row {
                        id: caps
                        visible: !shortcutRow.modelData.header
                        spacing: root.s(8)
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, shortcutRow.width * 0.6)
                        layoutDirection: Qt.RightToLeft
                        clip: true
                        Repeater {
                            model: shortcutRow.modelData.header ? [] : shortcutRow.modelData.keys
                            delegate: Row {
                                id: sequenceCaps
                                required property string modelData
                                spacing: root.s(2)
                                Repeater {
                                    model: root.keyParts(sequenceCaps.modelData)
                                    delegate: Rectangle {
                                        required property string modelData
                                        height: root.s(16)
                                        width: Math.max(height, capText.implicitWidth + root.s(8))
                                        radius: Math.min(4, root.cornerRadius)
                                        color: root.ink(root.darkMode ? 0.08 : 0.056)
                                        Label {
                                            id: capText
                                            anchors.centerIn: parent
                                            text: parent.modelData
                                            color: root.ink(0.65)
                                            font.family: root.uiFont
                                            font.pixelSize: root.s(11)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            Label {
                visible: root.commandCount === 0
                width: shortcutsGrid.width
                height: root.s(56)
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: qsTr("No matching shortcuts")
                color: root.ink(0.65)
                font.family: root.uiFont
                font.pixelSize: root.s(12)
            }
        }
    }

    footer: Item {
        implicitHeight: root.s(32) + 1
        Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: root.ink(0.06) }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: 1
            anchors.left: parent.left
            anchors.leftMargin: root.s(16)
            spacing: root.s(6)
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                height: root.s(16)
                width: escText.implicitWidth + root.s(8)
                radius: Math.min(4, root.cornerRadius)
                color: root.ink(root.darkMode ? 0.08 : 0.056)
                Label {
                    id: escText
                    anchors.centerIn: parent
                    text: "Esc"
                    color: root.ink(0.65)
                    font.family: root.uiFont
                    font.pixelSize: root.s(11)
                }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Close")
                color: root.ink(0.65)
                font.family: root.uiFont
                font.pixelSize: root.s(11)
            }
        }
    }
}
