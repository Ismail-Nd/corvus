import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects

// Settings (redesign spec §5.11): one sheet, 720 × 560, a 180 px list of
// pages on the left and the chosen page on the right, one setting per row
// with its control at the end. Every change is written at once and shows at
// once; there is no Apply.
//
// Keys: ↑↓ move between pages while the list has focus, Tab walks the page's
// controls, ←→ change a segmented choice, Space flips a switch, Esc closes.
// On Hotkeys, a click on a key cap (or ↩ on a focused row) records a new key:
// the next key pressed with Ctrl, Alt or Super becomes the command's key,
// Backspace removes it, Esc stops recording. A key another command uses
// asks first, and ↩ takes it over.
Popup {
    id: sheet
    objectName: "settingsSheet"
    required property var ui
    // SettingsStore: the values every page edits.
    required property var store
    property var registry: null
    property var host: null
    property var workspace: null
    property int containerWidth: 1280
    property int containerHeight: 820

    property string page: "editor"
    readonly property var pages: [
        { id: "editor", title: qsTr("Editor") },
        { id: "files", title: qsTr("Files & links") },
        { id: "appearance", title: qsTr("Appearance") },
        { id: "daily", title: qsTr("Daily & templates") },
        { id: "hotkeys", title: qsTr("Hotkeys") },
        { id: "sync", title: qsTr("Sync") },
        { id: "about", title: qsTr("About") }
    ]
    readonly property int pageIndex: Math.max(0, pages.findIndex(function(p) { return p.id === page; }))
    readonly property var current: host ? host.current : (typeof backend !== "undefined" ? backend : null)

    function show(pageId) {
        if (pageId) page = pageId;
        if (!opened) open();
        nav.forceActiveFocus();
    }

    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: Math.min(ui.s(page === "appearance" ? 820 : 720), containerWidth - ui.s(48))
    height: Math.min(ui.s(page === "appearance" ? 780 : 560), containerHeight - ui.s(48))
    x: Math.round((containerWidth - width) / 2)
    y: Math.round((containerHeight - height) / 2)
    onClosed: stopRecording()

    Overlay.modal: Rectangle { color: sheet.ui.scrim }
    // Sheets are the one thing that moves: in 200 ms, out in 150 (§7.4).
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: sheet.ui.enterDuration; easing.type: Easing.OutQuint } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: sheet.ui.exitDuration; easing.type: Easing.OutQuint } }

    background: Item {
        RectangularShadow {
            anchors.fill: parent
            offset.y: sheet.ui.shadowSheet.y
            blur: sheet.ui.shadowSheet.blur
            spread: sheet.ui.shadowSheet.spread
            radius: sheet.ui.radiusCard
            color: Qt.rgba(0, 0, 0, sheet.ui.shadowSheet.opacity)
        }
        Rectangle {
            anchors.fill: parent
            color: sheet.ui.floating
            radius: sheet.ui.radiusCard
            border.color: sheet.ui.outline
            border.width: 1
        }
    }

    // ---- Hotkey recording -------------------------------------------------
    property string recordingId: ""
    property int recordingIndex: -1
    property string pendingSequence: ""
    property string conflictId: ""
    property string recordingHint: ""
    readonly property string conflictTitle: {
        const e = registry && conflictId !== "" ? registry.entry(conflictId) : null;
        return e ? e.title : "";
    }
    function beginRecording(id, index) {
        recordingId = id;
        recordingIndex = index;
        pendingSequence = "";
        conflictId = "";
        recordingHint = "";
        recorder.forceActiveFocus();
    }
    function stopRecording() {
        const wasRecording = recordingId !== "";
        recordingId = "";
        recordingIndex = -1;
        pendingSequence = "";
        conflictId = "";
        recordingHint = "";
        return wasRecording;
    }
    function normalize(sequence) {
        const parts = sequence.endsWith("++") ? sequence.slice(0, -2).split("+").concat(["+"]) : sequence.split("+");
        const key = parts.pop();
        return parts.map(function(p) { return p.toLowerCase(); }).sort().concat([key.toLowerCase()]).join("+");
    }
    // The other command a sequence already belongs to, or "".
    function ownerOf(sequence, exceptId) {
        if (!registry) return "";
        const n = normalize(sequence);
        const list = registry.entries;
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === exceptId) continue;
            if (list[i].keys.some(function(k) { return normalize(k) === n; })) return list[i].id;
        }
        return "";
    }
    // Sequences more than one command has, so the list can mark them.
    readonly property var clashes: {
        const seen = {}, out = {};
        if (!registry) return out;
        registry.entries.forEach(function(e) {
            e.keys.forEach(function(k) {
                const n = sheet.normalize(k);
                if (seen[n] !== undefined && seen[n] !== e.id) out[n] = true;
                seen[n] = e.id;
            });
        });
        return out;
    }
    function sequenceFor(event) {
        const k = event.key;
        if ([Qt.Key_Control, Qt.Key_Shift, Qt.Key_Alt, Qt.Key_Meta, Qt.Key_AltGr, Qt.Key_Super_L, Qt.Key_Super_R,
             Qt.Key_Hyper_L, Qt.Key_Hyper_R, Qt.Key_unknown].indexOf(k) >= 0)
            return "";
        const names = {};
        names[Qt.Key_Left] = "Left"; names[Qt.Key_Right] = "Right"; names[Qt.Key_Up] = "Up"; names[Qt.Key_Down] = "Down";
        names[Qt.Key_Home] = "Home"; names[Qt.Key_End] = "End"; names[Qt.Key_PageUp] = "PgUp"; names[Qt.Key_PageDown] = "PgDown";
        names[Qt.Key_Tab] = "Tab"; names[Qt.Key_Backtab] = "Tab"; names[Qt.Key_Backspace] = "Backspace";
        names[Qt.Key_Delete] = "Del"; names[Qt.Key_Insert] = "Ins"; names[Qt.Key_Space] = "Space";
        names[Qt.Key_Return] = "Return"; names[Qt.Key_Enter] = "Enter"; names[Qt.Key_Escape] = "Esc";
        let name = names[k];
        if (!name) {
            if (k >= Qt.Key_F1 && k <= Qt.Key_F35) name = "F" + (k - Qt.Key_F1 + 1);
            else if (k >= 0x21 && k <= 0x7e) name = String.fromCharCode(k).toUpperCase();
            else return "";
        }
        const parts = [];
        if (event.modifiers & Qt.ControlModifier) parts.push("Ctrl");
        if (event.modifiers & Qt.AltModifier) parts.push("Alt");
        if ((event.modifiers & Qt.ShiftModifier) && k !== Qt.Key_Backtab || k === Qt.Key_Backtab) parts.push("Shift");
        if (event.modifiers & Qt.MetaModifier) parts.push("Meta");
        return parts.concat([name]).join("+");
    }
    // Takes a recorded sequence: straight in when it's free, else asks.
    function record(sequence) {
        const other = ownerOf(sequence, recordingId);
        pendingSequence = sequence;
        conflictId = other;
        if (other === "") commitRecording();
    }
    function commitRecording() {
        if (recordingId === "" || pendingSequence === "") return;
        if (conflictId !== "") {
            const n = normalize(pendingSequence);
            store.setKeys(conflictId, registry.keysFor(conflictId).filter(function(k) { return normalize(k) !== n; }));
        }
        const keys = registry.keysFor(recordingId).slice();
        if (recordingIndex >= 0 && recordingIndex < keys.length) keys[recordingIndex] = pendingSequence;
        else keys.push(pendingSequence);
        store.setKeys(recordingId, keys);
        stopRecording();
        hotkeyFocus();
    }
    function removeRecorded() {
        const keys = registry.keysFor(recordingId).slice();
        if (recordingIndex >= 0 && recordingIndex < keys.length) {
            keys.splice(recordingIndex, 1);
            store.setKeys(recordingId, keys);
        }
        stopRecording();
        hotkeyFocus();
    }
    function hotkeyFocus() { if (pageLoader.item && pageLoader.item.list) pageLoader.item.list.forceActiveFocus(); }

    // Holds the keyboard while a key is recorded: it takes every key before
    // the window's shortcuts and the sheet's own Esc can.
    Item {
        id: recorder
        objectName: "hotkeyRecorder"
        parent: sheet.contentItem
        width: 0
        height: 0
        Keys.onShortcutOverride: function(event) { event.accepted = sheet.recordingId !== ""; }
        Keys.onPressed: function(event) {
            if (sheet.recordingId === "") return;
            event.accepted = true;
            const bare = (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) === 0;
            if (event.key === Qt.Key_Escape && bare) { sheet.stopRecording(); sheet.hotkeyFocus(); return; }
            if (sheet.conflictId !== "" && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && bare) {
                sheet.commitRecording();
                return;
            }
            if ((event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete) && bare) { sheet.removeRecorded(); return; }
            const sequence = sheet.sequenceFor(event);
            if (sequence === "") return;
            if (bare && !(event.key >= Qt.Key_F1 && event.key <= Qt.Key_F35)) {
                sheet.recordingHint = qsTr("Add Ctrl, Alt or Super: plain keys type text.");
                return;
            }
            sheet.recordingHint = "";
            sheet.record(sequence);
        }
    }

    // ---- Layout -------------------------------------------------------------
    contentItem: RowLayout {
        spacing: 0
        // A popup doesn't inherit the window's mirroring; its content does.
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        // The page list: "you are here" is a 0.14 fill with the accent edge
        // mark; with the keys here it takes the Omarchy selection.
        ColumnLayout {
            Layout.preferredWidth: sheet.ui.s(180)
            Layout.maximumWidth: sheet.ui.s(180)
            Layout.fillWidth: false
            Layout.fillHeight: true
            spacing: 0
            Text {
                Layout.preferredHeight: sheet.ui.barHeight
                Layout.leftMargin: sheet.ui.gap16
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Settings")
                color: sheet.ui.text
                font.family: sheet.ui.uiFont
                font.pixelSize: sheet.ui.title
                font.weight: Font.DemiBold
            }
            ListView {
                id: nav
                objectName: "settingsPages"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.leftMargin: sheet.ui.gap8
                Layout.rightMargin: sheet.ui.gap8
                spacing: sheet.ui.gap2
                model: sheet.pages
                currentIndex: sheet.pageIndex
                activeFocusOnTab: true
                interactive: false
                keyNavigationEnabled: false
                Keys.onUpPressed: sheet.page = sheet.pages[Math.max(0, sheet.pageIndex - 1)].id
                Keys.onDownPressed: sheet.page = sheet.pages[Math.min(sheet.pages.length - 1, sheet.pageIndex + 1)].id
                delegate: Rectangle {
                    id: navRow
                    required property var modelData
                    required property int index
                    readonly property bool here: index === sheet.pageIndex
                    readonly property bool keys: here && nav.activeFocus
                    objectName: "settingsPage:" + modelData.id
                    width: nav.width
                    height: sheet.ui.rowHeight
                    radius: sheet.ui.radiusSmall
                    color: keys ? sheet.ui.selection : here ? sheet.ui.selected : navHover.containsMouse ? sheet.ui.hover : "transparent"
                    border.width: keys ? 1 : 0
                    border.color: sheet.ui.selectionOutline
                    Rectangle {
                        visible: navRow.here
                        width: 2
                        height: parent.height
                        radius: 1
                        color: sheet.ui.accent
                    }
                    Text {
                        anchors.fill: parent
                        anchors.leftMargin: sheet.ui.gap8 + 2
                        anchors.rightMargin: sheet.ui.gap8
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: Text.AlignLeft
                        elide: Text.ElideRight
                        text: navRow.modelData.title
                        color: navRow.here ? sheet.ui.text : sheet.ui.muted
                        font.family: sheet.ui.uiFont
                        font.pixelSize: sheet.ui.body
                    }
                    MouseArea {
                        id: navHover
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: { sheet.page = navRow.modelData.id; nav.forceActiveFocus(Qt.MouseFocusReason); }
                    }
                }
            }
        }
        Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: sheet.ui.hairline }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: sheet.ui.barHeight
                Layout.leftMargin: sheet.ui.gap24
                Layout.rightMargin: sheet.ui.gap8
                Text {
                    Layout.fillWidth: true
                    text: sheet.pages[sheet.pageIndex].title
                    color: sheet.ui.text
                    font.family: sheet.ui.uiFont
                    font.pixelSize: sheet.ui.title
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignLeft
                }
                AbstractButton {
                    id: restore
                    objectName: "restoreAppearance"
                    visible: sheet.page === "appearance"
                    text: qsTr("Restore defaults")
                    padding: sheet.ui.gap6
                    onClicked: sheet.appearance.restoreDefaults()
                    background: Rectangle {
                        radius: height / 2
                        color: restore.hovered ? sheet.ui.hoverStrong : "transparent"
                        border.color: restore.visualFocus ? sheet.ui.accent : "transparent"
                    }
                    contentItem: Text {
                        text: restore.text
                        color: sheet.ui.muted
                        font.family: sheet.ui.uiFont
                        font.pixelSize: sheet.ui.small
                    }
                }
                IconButton {
                    objectName: "closeSettings"
                    iconName: "close"
                    tooltip: qsTr("Close (Esc)")
                    onClicked: sheet.close()
                }
            }
            Loader {
                id: pageLoader
                Layout.fillWidth: true
                Layout.fillHeight: true
                sourceComponent: ({ editor: editorPage, files: filesPage, appearance: appearancePage,
                                    daily: dailyPage, hotkeys: hotkeysPage, sync: syncPage, about: aboutPage })[sheet.page] || editorPage
            }
        }
    }

    FontPicker {
        id: fontPicker
        objectName: "fontPicker"
        parent: sheet.contentItem
        x: Math.round((sheet.width - width) / 2)
        y: Math.round((sheet.height - height) / 2)
        width: Math.min(sheet.width - sheet.ui.s(32), sheet.ui.s(320))
        maximumHeight: sheet.height - sheet.ui.s(48)
        fonts: typeof backend !== "undefined" ? backend.availableFonts : []
        currentFont: sheet.store.editorFont
        defaultFont: sheet.store.monoFont
        darkMode: sheet.ui.dark
        surfaceColor: sheet.ui.floating
        outlineColor: sheet.ui.outline
        cornerRadius: sheet.ui.radiusCard
        textScale: sheet.ui.textScale
        textColor: sheet.ui.text
        mutedColor: sheet.ui.muted
        highlightColor: sheet.ui.accent
        onFontChosen: function(family) { if (typeof backend !== "undefined") backend.editorFont = family; }
    }
    function chooseFont() { fontPicker.open(); }

    // A slider with its value beside it, for the text spacing rows.
    component SpacingSlider: RowLayout {
        id: spacing
        property real from: 0
        property real to: 100
        property real stepSize: 1
        property real value: 0
        property string suffix: "%"
        property real shown: value
        signal moved(real value)
        spacing: sheet.ui.gap8
        Slider {
            id: slider
            Layout.preferredWidth: sheet.ui.s(170)
            from: spacing.from; to: spacing.to; stepSize: spacing.stepSize
            snapMode: Slider.SnapAlways
            value: spacing.value
            onMoved: spacing.moved(value)
        }
        Text {
            Layout.preferredWidth: sheet.ui.s(48)
            horizontalAlignment: Text.AlignRight
            text: (spacing.shown > 0 && spacing.from < 0 ? "+" : "") + Math.round(spacing.shown) + spacing.suffix
            color: sheet.ui.text
            font.family: sheet.ui.uiFont
            font.pixelSize: sheet.ui.small
            font.features: sheet.ui.tabularNumbers
        }
    }

    component IconButton: OutlineIconButton {
        iconColor: sheet.ui.text
        radius: sheet.ui.radiusSmall
        fillScale: sheet.ui.dark ? 1 : 0.7
        implicitWidth: sheet.ui.iconButton
        implicitHeight: sheet.ui.iconButton
        iconSize: sheet.ui.iconSize
    }

    // A scrolling page of setting rows, 24 px from the sheet's edges.
    component PageColumn: Flickable {
        id: flick
        default property alias rows: column.data
        contentWidth: width
        contentHeight: column.implicitHeight + column.anchors.topMargin * 2
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        ColumnLayout {
            id: column
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: flick.width > 0 ? Math.round(flick.width * 0.045) : 0
            anchors.rightMargin: anchors.leftMargin
            anchors.topMargin: 0
            spacing: 0
        }
    }

    // ---- Editor -------------------------------------------------------------
    Component {
        id: editorPage
        PageColumn {
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Font")
                description: qsTr("Inter and Poppins come with Corvus. Other… picks any installed font.")
                SettingsSegmented {
                    ui: sheet.ui
                    objectName: "fontPreset"
                    value: sheet.store.fontPreset
                    options: [{ value: "mono", label: qsTr("Mono") }, { value: "sans", label: qsTr("Sans") },
                              { value: "serif", label: qsTr("Serif") }, { value: "inter", label: "Inter" },
                              { value: "poppins", label: "Poppins" }, { value: "custom", label: qsTr("Other…") }]
                    onPicked: function(v) { if (v === "custom") sheet.chooseFont(); else sheet.store.setFontPreset(v); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Font family")
                description: sheet.store.editorFont
                DialogButton {
                    ui: sheet.ui
                    objectName: "chooseFont"
                    text: qsTr("Choose…")
                    onClicked: sheet.chooseFont()
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Text size")
                description: qsTr("Also Ctrl+= and Ctrl+-. The interface follows the desktop's text size.")
                Row {
                    spacing: sheet.ui.gap4
                    IconButton {
                        iconName: "zoom-out"; tooltip: qsTr("Smaller")
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: if (sheet.current) sheet.current.decreaseTextSize()
                    }
                    Text {
                        objectName: "textSizeValue"
                        anchors.verticalCenter: parent.verticalCenter
                        width: sheet.ui.s(44)
                        horizontalAlignment: Text.AlignHCenter
                        text: sheet.current && sheet.current.desktopTextScale > 0
                              ? Math.round(sheet.current.textScale / sheet.current.desktopTextScale * 100) + "%" : "100%"
                        color: sheet.ui.text
                        font.family: sheet.ui.uiFont
                        font.pixelSize: sheet.ui.small
                        font.features: sheet.ui.tabularNumbers
                    }
                    IconButton {
                        iconName: "zoom-in"; tooltip: qsTr("Larger")
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: if (sheet.current) sheet.current.increaseTextSize()
                    }
                    DialogButton {
                        ui: sheet.ui
                        text: qsTr("Reset")
                        onClicked: if (sheet.current) sheet.current.resetTextSize()
                    }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Line width")
                description: qsTr("Characters per line. Full uses the whole window.")
                SettingsSegmented {
                    ui: sheet.ui
                    objectName: "measure"
                    value: sheet.store.measure
                    options: [{ value: 60, label: "60" }, { value: 72, label: "72" },
                              { value: 88, label: "88" }, { value: 0, label: qsTr("Full") }]
                    onPicked: function(v) { sheet.store.set("measure", v); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Line spacing")
                description: qsTr("Room between the lines of a paragraph.")
                SpacingSlider {
                    objectName: "lineSpacing"
                    from: 100; to: 220; stepSize: 5
                    value: sheet.store.lineSpacing
                    onMoved: v => sheet.store.setLineSpacing(v)
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Paragraph spacing")
                description: qsTr("Extra room at the blank line between paragraphs.")
                SpacingSlider {
                    objectName: "paragraphSpacing"
                    from: 0; to: 200; stepSize: 10
                    value: sheet.store.paragraphSpacing
                    onMoved: v => sheet.store.set("paragraphSpacing", v)
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Letter spacing")
                description: qsTr("Room between letters, as a share of the text size.")
                SpacingSlider {
                    objectName: "letterSpacing"
                    from: -5; to: 15; stepSize: 1
                    value: sheet.store.letterSpacing
                    onMoved: v => sheet.store.set("letterSpacing", v)
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Word spacing")
                description: qsTr("Extra room between words, as a share of the text size.")
                SpacingSlider {
                    objectName: "wordSpacing"
                    from: 0; to: 60; stepSize: 5
                    value: sheet.store.wordSpacing
                    onMoved: v => sheet.store.set("wordSpacing", v)
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Reset spacing")
                description: qsTr("Back to Corvus's own spacing.")
                DialogButton {
                    ui: sheet.ui
                    objectName: "resetSpacing"
                    text: qsTr("Reset")
                    enabled: sheet.store.lineSpacing !== 140 || sheet.store.letterSpacing !== 0
                             || sheet.store.wordSpacing !== 0 || sheet.store.paragraphSpacing !== 0
                    onClicked: sheet.store.resetSpacing()
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Open notes in")
                description: qsTr("The view a new window starts in.")
                SettingsSegmented {
                    ui: sheet.ui
                    objectName: "defaultViewMode"
                    value: sheet.store.defaultViewMode
                    options: [{ value: "last", label: qsTr("Last used") }, { value: "live", label: qsTr("Live") },
                              { value: "source", label: qsTr("Source") }, { value: "read", label: qsTr("Read") }]
                    onPicked: function(v) { sheet.store.set("defaultViewMode", v); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Tab key")
                description: qsTr("What Tab types outside a list. In a list it nests the item.")
                SettingsSegmented {
                    ui: sheet.ui
                    objectName: "indent"
                    value: sheet.store.indent
                    options: [{ value: "tab", label: qsTr("Tab") }, { value: "2", label: qsTr("2 spaces") },
                              { value: "4", label: qsTr("4 spaces") }]
                    onPicked: function(v) { sheet.store.set("indent", v); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                visible: sheet.host !== null && sheet.host.focusDimming !== undefined
                label: qsTr("Focus mode")
                description: qsTr("Everything but the paragraph or sentence you're in fades in focus mode (Ctrl+Shift+Return).")
                SettingsSegmented {
                    objectName: "focusDimming"
                    ui: sheet.ui
                    value: sheet.host ? sheet.host.focusDimming : "paragraph"
                    options: [{ value: "paragraph", label: qsTr("Paragraph") },
                              { value: "sentence", label: qsTr("Sentence") }, { value: "off", label: qsTr("Off") }]
                    onPicked: function(v) { sheet.host.focusDimming = v; }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Open a note's source automatically")
                SettingsSwitch {
                    ui: sheet.ui
                    objectName: "autoOpenSource"
                    checked: sheet.store.autoOpenSource
                    onToggled: function(on) { sheet.store.set("autoOpenSource", on); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Show created and edited dates")
                description: qsTr("A line under the note's title.")
                SettingsSwitch {
                    ui: sheet.ui
                    objectName: "showMetaLine"
                    checked: sheet.store.showMetaLine
                    onToggled: function(on) { sheet.store.set("showMetaLine", on); }
                }
            }
        }
    }

    // ---- Files & links -------------------------------------------------------
    Component {
        id: filesPage
        PageColumn {
            SettingsRow {
                ui: sheet.ui
                label: qsTr("New notes go in")
                description: qsTr("The open folder is the one last clicked in the sidebar, or the one the open note is in.")
                SettingsSegmented {
                    ui: sheet.ui
                    objectName: "newNoteLocation"
                    value: sheet.store.newNoteLocation
                    options: [{ value: "root", label: qsTr("Vault") }, { value: "current", label: qsTr("Open folder") },
                              { value: "folder", label: qsTr("A folder") }]
                    onPicked: function(v) { sheet.store.set("newNoteLocation", v); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                visible: sheet.store.newNoteLocation === "folder"
                label: qsTr("Folder for new notes")
                description: qsTr("Inside your notes folder. Created when needed.")
                SettingsField {
                    ui: sheet.ui
                    objectName: "newNoteFolder"
                    text: sheet.store.newNoteFolder
                    placeholder: qsTr("Inbox")
                    onCommitted: function(t) { sheet.store.set("newNoteFolder", t); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Attachments folder")
                description: qsTr("Where pasted and dropped images are saved, inside your notes folder.")
                SettingsField {
                    ui: sheet.ui
                    objectName: "attachmentsFolder"
                    text: sheet.store.attachmentsFolder
                    placeholder: "attachments"
                    onCommitted: function(t) { sheet.store.set("attachmentsFolder", t === "" ? "attachments" : t); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Links")
                description: sheet.store.linkStyle === "wiki" ? "[[Roadmap]]" : "[Roadmap](Roadmap.md)"
                SettingsSegmented {
                    ui: sheet.ui
                    objectName: "linkStyle"
                    value: sheet.store.linkStyle
                    options: [{ value: "wiki", label: qsTr("Wiki links") }, { value: "markdown", label: qsTr("Markdown links") }]
                    onPicked: function(v) { sheet.store.set("linkStyle", v); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Link path")
                description: sheet.store.linkFormat === "shortest" ? qsTr("The shortest name that finds the note.")
                           : sheet.store.linkFormat === "relative" ? qsTr("The path from the note you're writing in.")
                           : qsTr("The path from your notes folder.")
                SettingsSegmented {
                    ui: sheet.ui
                    objectName: "linkFormat"
                    value: sheet.store.linkFormat
                    options: [{ value: "shortest", label: qsTr("Shortest") }, { value: "relative", label: qsTr("Relative") },
                              { value: "absolute", label: qsTr("From vault") }]
                    onPicked: function(v) { sheet.store.set("linkFormat", v); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Open Home at startup")
                SettingsSwitch {
                    ui: sheet.ui
                    objectName: "openHome"
                    checked: sheet.store.openHome
                    onToggled: on => sheet.store.set("openHome", on)
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Update links when renaming")
                description: qsTr("Rewrites links in other notes when a note gets a new name.")
                SettingsSwitch {
                    ui: sheet.ui
                    objectName: "updateLinksOnRename"
                    checked: sheet.store.updateLinksOnRename
                    onToggled: function(on) { sheet.store.set("updateLinksOnRename", on); }
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Ask before moving to the trash")
                description: qsTr("Notes go to the desktop's trash either way, where you can restore them.")
                SettingsSwitch {
                    ui: sheet.ui
                    objectName: "confirmTrash"
                    checked: sheet.store.confirmTrash
                    onToggled: function(on) { sheet.store.set("confirmTrash", on); }
                }
            }
        }
    }

    // ---- Appearance -------------------------------------------------------
    readonly property var appearance: ui.appearance

    component AppearanceGroup: Rectangle {
        default property alias rows: groupRows.data
        Layout.fillWidth: true
        implicitHeight: groupRows.implicitHeight + 2
        radius: sheet.ui.islandRadius
        border.color: sheet.ui.outline
        color: sheet.ui.stripe
        ColumnLayout {
            id: groupRows
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: sheet.ui.gap16
            y: 1
            spacing: 0
        }
    }

    component SyncText: Text {
        color: sheet.ui.muted
        font.family: sheet.ui.uiFont
        font.pixelSize: sheet.ui.small
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    component GroupTitle: Text {
        Layout.leftMargin: sheet.ui.gap16
        Layout.topMargin: sheet.ui.gap12
        Layout.bottomMargin: sheet.ui.gap8
        font.family: sheet.ui.uiFont
        font.pixelSize: sheet.ui.body
        font.weight: Font.Medium
        color: sheet.ui.text
    }

    component AppearanceSlider: SettingsRow {
        id: row
        required property string setting
        property int minimum: 0
        property int maximum: 100
        property int increment: 1
        property string suffix: "%"
        ui: sheet.ui
        Row {
            spacing: sheet.ui.gap8
            Slider {
                id: slider
                objectName: "appearance:" + row.setting
                Accessible.name: row.label
                width: Math.min(sheet.ui.s(188), row.width * .37)
                height: sheet.ui.rowHeight
                padding: 0
                from: row.minimum
                to: row.maximum
                stepSize: row.increment
                snapMode: Slider.SnapAlways
                value: sheet.appearance[row.setting]
                onMoved: sheet.appearance.set(row.setting, Math.round(value))
                background: Rectangle {
                    x: slider.handle.width / 2
                    width: slider.width - slider.handle.width
                    y: Math.round((slider.height - height) / 2)
                    height: sheet.ui.gap4
                    radius: height / 2
                    color: sheet.ui.pressed
                    Rectangle {
                        width: parent.width * slider.position
                        height: parent.height
                        radius: parent.radius
                        color: sheet.ui.accent
                    }
                }
                handle: Rectangle {
                    x: slider.visualPosition * (slider.width - width)
                    y: (slider.height - height) / 2
                    width: sheet.ui.s(15)
                    height: width
                    radius: width / 2
                    color: sheet.ui.dark ? "#ffffff" : sheet.ui.accent
                    border.width: slider.visualFocus ? 2 : 1
                    border.color: slider.visualFocus ? sheet.ui.text : sheet.ui.outline
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: sheet.ui.s(38)
                text: sheet.appearance[row.setting] + row.suffix
                horizontalAlignment: Text.AlignRight
                color: sheet.ui.muted
                font.family: sheet.ui.uiFont
                font.pixelSize: sheet.ui.small
                font.features: sheet.ui.tabularNumbers
            }
        }
    }

    Component {
        id: appearancePage
        PageColumn {
            id: look
            readonly property var prefs: sheet.appearance
            readonly property bool system: prefs.preset === "system"
            // A tabbed-to control stays in view on short windows and at high zoom.
            Connections {
                target: look.Window.window
                function onActiveFocusItemChanged() {
                    const item = look.Window.window.activeFocusItem;
                    let ancestor = item;
                    while (ancestor && ancestor !== look.contentItem) ancestor = ancestor.parent;
                    if (!ancestor) return;
                    const y = item.mapToItem(look.contentItem, 0, 0).y;
                    if (y < look.contentY) look.contentY = Math.max(0, y - sheet.ui.gap12);
                    else if (y + item.height > look.contentY + look.height)
                        look.contentY = Math.min(look.contentHeight - look.height,
                                                 y + item.height + sheet.ui.gap12 - look.height);
                }
            }
            GroupTitle { text: qsTr("Theme") }
            AppearanceGroup {
                SettingsRow {
                    ui: sheet.ui
                    label: qsTr("Color preset")
                    description: look.system ? qsTr("Follows your Omarchy theme.") : ""
                    ComboBox {
                        id: presets
                        objectName: "themePreset"
                        Accessible.name: qsTr("Color preset")
                        width: sheet.ui.s(172)
                        height: sheet.ui.rowHeight
                        model: look.prefs.presets
                        currentIndex: model.indexOf(look.prefs.preset)
                        onActivated: function(index) { look.prefs.set("preset", model[index]); }
                        function title(name) {
                            return name === "system" ? qsTr("System (Omarchy)") :
                                   name ? name.charAt(0).toUpperCase() + name.slice(1) : "";
                        }
                        background: Rectangle {
                            color: presets.hovered ? sheet.ui.hoverStrong : sheet.ui.rest
                            radius: height / 2
                            border.width: presets.visualFocus ? 1 : 0
                            border.color: sheet.ui.accent
                        }
                        indicator: OutlineIcon {
                            name: "chevron-down"
                            color: sheet.ui.muted
                            x: presets.width - width - sheet.ui.gap8
                            y: (presets.height - height) / 2
                            width: sheet.ui.iconSize
                            height: width
                        }
                        contentItem: Row {
                            spacing: sheet.ui.gap8
                            leftPadding: sheet.ui.gap4
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: sheet.ui.small
                                height: width
                                radius: width / 2
                                color: look.prefs.accents[0]
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: presets.title(look.prefs.preset)
                                color: sheet.ui.text
                                font.family: sheet.ui.uiFont
                                font.pixelSize: sheet.ui.small
                            }
                        }
                        delegate: ItemDelegate {
                            id: presetRow
                            required property string modelData
                            required property int index
                            width: presets.width
                            height: sheet.ui.rowHeight
                            highlighted: presets.highlightedIndex === index
                            background: Rectangle {
                                radius: sheet.ui.gap6
                                color: presetRow.highlighted ? sheet.ui.hoverStrong : "transparent"
                            }
                            contentItem: Text {
                                text: presets.title(presetRow.modelData)
                                color: presetRow.index === presets.currentIndex ? sheet.ui.accent : sheet.ui.text
                                font.family: sheet.ui.uiFont
                                font.pixelSize: sheet.ui.small
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                }
                SettingsRow {
                    ui: sheet.ui
                    label: qsTr("Mode")
                    description: look.system ? qsTr("Choose a built-in preset to change the mode.")
                                             : qsTr("System follows the desktop.")
                    SettingsSegmented {
                        ui: sheet.ui
                        objectName: "themeMode"
                        enabled: !look.system
                        opacity: enabled ? 1 : .55
                        options: [{value: "system", label: qsTr("System")}, {value: "dark", label: qsTr("Dark")},
                                  {value: "light", label: qsTr("Light")}]
                        value: look.system ? "system" : look.prefs.mode
                        onPicked: function(v) { look.prefs.set("mode", v); }
                    }
                }
                SettingsRow {
                    ui: sheet.ui
                    visible: sheet.ui.bloom
                    label: qsTr("Square texture")
                    SettingsSegmented {
                        ui: sheet.ui
                        objectName: "bloomStrength"
                        options: [{value: 0, label: qsTr("Subtle")}, {value: 1, label: qsTr("Medium")},
                                  {value: 2, label: qsTr("Bold")}]
                        value: look.prefs.texture
                        onPicked: function(v) { look.prefs.set("texture", v); }
                    }
                }
                SettingsRow {
                    ui: sheet.ui
                    label: qsTr("Accent")
                    description: qsTr("Links, selection and controls.")
                    Row {
                        Repeater {
                            model: 7
                            delegate: AbstractButton {
                                id: swatch
                                required property int index
                                objectName: "swatch:" + index
                                readonly property color shade: look.prefs.accents[index]
                                readonly property bool chosen: look.prefs.swatch === index
                                width: sheet.ui.s(28)
                                height: width
                                Accessible.name: index ? shade.toString() : qsTr("Theme accent")
                                Accessible.checked: chosen
                                ToolTip.text: Accessible.name
                                ToolTip.visible: hovered
                                ToolTip.delay: 400
                                onClicked: look.prefs.set("swatch", index)
                                contentItem: Item {}
                                background: Rectangle {
                                    anchors.centerIn: parent
                                    width: sheet.ui.s(24)
                                    height: width
                                    radius: width / 2
                                    color: "transparent"
                                    border.width: swatch.chosen || swatch.hovered || swatch.visualFocus ? 1 : 0
                                    border.color: swatch.visualFocus ? sheet.ui.text : swatch.shade
                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: sheet.ui.s(18)
                                        height: width
                                        radius: width / 2
                                        color: swatch.shade
                                        Rectangle {
                                            anchors.centerIn: parent
                                            visible: swatch.chosen
                                            color: sheet.ui.accentForeground
                                            width: sheet.ui.gap6
                                            height: width
                                            radius: width / 2
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            GroupTitle { text: qsTr("Sidebar style") }
            AppearanceGroup {
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: sheet.ui.gap12
                    Layout.bottomMargin: sheet.ui.gap12
                    spacing: sheet.ui.gap8
                    Repeater {
                        model: ["classic", "nightly", "daylight", "aurora", "liftoff"]
                        delegate: AbstractButton {
                            id: option
                            required property string modelData
                            objectName: "sidebarStyle:" + modelData
                            readonly property bool chosen: look.prefs.sidebarStyle === modelData
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            implicitHeight: sheet.ui.s(76)
                            text: modelData.charAt(0).toUpperCase() + modelData.slice(1)
                            Accessible.checked: chosen
                            onClicked: look.prefs.set("sidebarStyle", modelData)
                            contentItem: Column {
                                spacing: sheet.ui.gap6
                                Rectangle {
                                    id: sample
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: Math.min(parent.width, sheet.ui.s(82))
                                    height: sheet.ui.s(54)
                                    color: sheet.ui.islandFill
                                    radius: sheet.ui.gap8
                                    SidebarArt {
                                        anchors.fill: parent
                                        ui: sheet.ui
                                        style: option.modelData
                                        preview: true
                                        corner: sample.radius
                                    }
                                    Column {
                                        x: parent.width * .1
                                        y: parent.height * .23
                                        width: parent.width * .8
                                        spacing: sheet.ui.gap4
                                        Repeater {
                                            model: [1, .58, .4, .52]
                                            Rectangle {
                                                required property int index
                                                required property real modelData
                                                width: parent.width * modelData
                                                height: index === 0 ? sheet.ui.gap6 : sheet.ui.s(3)
                                                radius: height / 2
                                                color: sheet.ui.ink(index === 0 ? .17 : .34)
                                            }
                                        }
                                    }
                                    Rectangle {
                                        anchors.fill: parent
                                        radius: parent.radius
                                        color: "transparent"
                                        border.width: option.visualFocus ? 2 : 1
                                        border.color: option.visualFocus ? sheet.ui.text : option.chosen ? sheet.ui.accent
                                                      : option.hovered ? sheet.ui.icon : sheet.ui.outline
                                    }
                                }
                                Text {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: option.text
                                    horizontalAlignment: Text.AlignHCenter
                                    font.family: sheet.ui.uiFont
                                    font.pixelSize: sheet.ui.small
                                    color: option.chosen ? sheet.ui.accent : sheet.ui.muted
                                }
                            }
                        }
                    }
                }
            }
            GroupTitle { text: qsTr("Desk and islands") }
            AppearanceGroup {
                AppearanceSlider { label: qsTr("Hue"); setting: "hue"; maximum: 360; suffix: "°" }
                AppearanceSlider {
                    label: qsTr("Saturation")
                    description: qsTr("Set to zero for a neutral background.")
                    setting: "saturation"
                }
                AppearanceSlider {
                    label: qsTr("Lightness")
                    setting: "lightness"
                    minimum: sheet.ui.dark ? 0 : 80
                    maximum: sheet.ui.dark ? 22 : 100
                }
                AppearanceSlider { label: qsTr("Window transparency"); setting: "transparency" }
                SettingsRow {
                    ui: sheet.ui
                    label: qsTr("Desk grain")
                    SettingsSwitch {
                        ui: sheet.ui
                        objectName: "deskGrain"
                        checked: look.prefs.grain
                        Accessible.name: qsTr("Desk grain")
                        onToggled: function(on) { look.prefs.set("grain", on); }
                    }
                }
            }
            GroupTitle { text: qsTr("Accessibility") }
            AppearanceGroup {
                SettingsRow {
                    ui: sheet.ui
                    label: qsTr("Icon size")
                    SettingsSegmented {
                        ui: sheet.ui
                        objectName: "iconSize"
                        value: look.prefs.iconSize
                        options: [{ value: 100, label: qsTr("Standard") }, { value: 115, label: qsTr("Large") },
                                  { value: 130, label: qsTr("Largest") }]
                        onPicked: function(v) { look.prefs.set("iconSize", v); }
                    }
                }
                SettingsRow {
                    ui: sheet.ui
                    label: qsTr("Higher contrast")
                    description: qsTr("Stronger secondary text and clearer edges.")
                    SettingsSwitch {
                        ui: sheet.ui
                        objectName: "contrast"
                        checked: look.prefs.contrast
                        Accessible.name: qsTr("Higher contrast")
                        onToggled: function(on) { look.prefs.set("contrast", on); }
                    }
                }
                SettingsRow {
                    ui: sheet.ui
                    label: qsTr("Reduce motion")
                    SettingsSwitch {
                        ui: sheet.ui
                        objectName: "reduceMotion"
                        checked: look.prefs.reduceMotion
                        Accessible.name: qsTr("Reduce motion")
                        onToggled: function(on) { look.prefs.set("reduceMotion", on); }
                    }
                }
            }
            GroupTitle { text: qsTr("Interface") }
            AppearanceGroup {
                Layout.bottomMargin: sheet.ui.gap16
                SettingsRow {
                    ui: sheet.ui
                    label: qsTr("Interface text size")
                    description: qsTr("Document text stays the same size.")
                    Row {
                        spacing: sheet.ui.gap4
                        Repeater {
                            model: [-1, 0, 1]
                            delegate: AbstractButton {
                                id: step
                                required property int modelData
                                objectName: "interfaceSize:" + modelData
                                width: sheet.ui.s(modelData ? 28 : 56)
                                height: sheet.ui.rowHeight
                                enabled: modelData === 0 || (modelData > 0 ? look.prefs.interfaceSize < 140
                                                                           : look.prefs.interfaceSize > 85)
                                Accessible.name: modelData === 0 ? qsTr("Reset interface text size") :
                                                 modelData > 0 ? qsTr("Increase interface text size") : qsTr("Decrease interface text size")
                                ToolTip.text: Accessible.name
                                ToolTip.visible: hovered
                                ToolTip.delay: 400
                                onClicked: look.prefs.set("interfaceSize", modelData ? look.prefs.interfaceSize + modelData * 5 : 100)
                                background: Rectangle {
                                    radius: height / 2
                                    color: step.hovered ? sheet.ui.hoverStrong : sheet.ui.rest
                                    border.color: step.visualFocus ? sheet.ui.accent : "transparent"
                                }
                                contentItem: Text {
                                    text: step.modelData === 0 ? look.prefs.interfaceSize + "%" : step.modelData > 0 ? "+" : "−"
                                    font.family: sheet.ui.uiFont
                                    font.pixelSize: step.modelData === 0 ? sheet.ui.small : sheet.ui.title
                                    color: step.enabled ? sheet.ui.text : sheet.ui.disabled
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- Daily notes & templates (W2-E's per-vault settings on workspace) -------
    Component {
        id: dailyPage
        PageColumn {
            id: daily
            readonly property bool available: sheet.workspace !== null && sheet.workspace.dailyFolder !== undefined
            Text {
                visible: !daily.available
                Layout.fillWidth: true
                Layout.topMargin: sheet.ui.gap8
                text: qsTr("Open a notes folder to set up daily notes and templates.")
                color: sheet.ui.muted
                font.family: sheet.ui.uiFont
                font.pixelSize: sheet.ui.small
                wrapMode: Text.Wrap
            }
            SettingsRow {
                ui: sheet.ui
                visible: daily.available
                label: qsTr("Daily note folder")
                description: qsTr("Today's note is made here, in this notes folder.")
                SettingsField {
                    ui: sheet.ui
                    objectName: "dailyFolder"
                    text: sheet.workspace && sheet.workspace.dailyFolder !== undefined ? sheet.workspace.dailyFolder : ""
                    placeholder: "Daily"
                    onCommitted: function(t) { sheet.workspace.dailyFolder = t; }
                }
            }
            SettingsRow {
                ui: sheet.ui
                visible: daily.available
                label: qsTr("Date format")
                description: qsTr("Names each daily note, as in YYYY-MM-DD.")
                SettingsField {
                    ui: sheet.ui
                    objectName: "dailyFormat"
                    text: sheet.workspace && sheet.workspace.dailyFormat !== undefined ? sheet.workspace.dailyFormat : ""
                    placeholder: "YYYY-MM-DD"
                    onCommitted: function(t) { sheet.workspace.dailyFormat = t; }
                }
            }
            SettingsRow {
                ui: sheet.ui
                visible: daily.available
                label: qsTr("Daily note template")
                description: qsTr("A note in the templates folder each new day starts from. Leave empty for none.")
                SettingsField {
                    ui: sheet.ui
                    objectName: "dailyTemplate"
                    text: sheet.workspace && sheet.workspace.dailyTemplate !== undefined ? sheet.workspace.dailyTemplate : ""
                    placeholder: "Daily.md"
                    onCommitted: function(t) { sheet.workspace.dailyTemplate = t; }
                }
            }
            SettingsRow {
                ui: sheet.ui
                visible: daily.available
                label: qsTr("Templates folder")
                description: qsTr("Notes here are offered by Insert template.")
                SettingsField {
                    ui: sheet.ui
                    objectName: "templateFolder"
                    text: sheet.workspace && sheet.workspace.templateFolder !== undefined ? sheet.workspace.templateFolder : ""
                    placeholder: "Templates"
                    onCommitted: function(t) { sheet.workspace.templateFolder = t; }
                }
            }
        }
    }

    // ---- Hotkeys ---------------------------------------------------------------
    Component {
        id: hotkeysPage
        ColumnLayout {
            id: hotkeys
            property alias list: list
            spacing: 0
            readonly property var rows: {
                if (!sheet.registry) return [];
                const q = search.currentText.trim().toLowerCase();
                return sheet.registry.entries.filter(function(e) {
                    return q === "" || (e.title + " " + e.keys.join(" ")).toLowerCase().indexOf(q) >= 0;
                });
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: sheet.ui.gap24
                Layout.rightMargin: sheet.ui.gap24
                Layout.bottomMargin: sheet.ui.gap8
                spacing: sheet.ui.gap8
                SettingsField {
                    ui: sheet.ui
                    id: search
                    objectName: "hotkeySearch"
                    Layout.fillWidth: true
                    placeholder: qsTr("Search commands or keys")
                }
                DialogButton {
                    ui: sheet.ui
                    objectName: "resetAllKeys"
                    text: qsTr("Reset all")
                    enabled: sheet.registry && Object.keys(sheet.registry.keyOverrides).length > 0
                    onClicked: sheet.store.resetAllKeys()
                }
            }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: sheet.ui.gap24
                Layout.rightMargin: sheet.ui.gap24
                Layout.bottomMargin: sheet.ui.gap4
                text: sheet.recordingId === ""
                      ? qsTr("Click a key to change it, or + to add one.")
                      : sheet.conflictId !== ""
                        ? qsTr("%1 is used by “%2”. ↩ Use it here instead · Esc Cancel").arg(sheet.pendingSequence).arg(sheet.conflictTitle)
                        : sheet.recordingHint !== "" ? sheet.recordingHint
                        : qsTr("Press the new keys. Backspace removes, Esc cancels.")
                objectName: "hotkeyHint"
                color: sheet.conflictId !== "" ? sheet.ui.danger : sheet.ui.muted
                font.family: sheet.ui.uiFont
                font.pixelSize: sheet.ui.caption
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignLeft
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: sheet.ui.hairline }
            ListView {
                id: list
                objectName: "hotkeyList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: hotkeys.rows
                activeFocusOnTab: true
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: 0
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                // Left and Right choose among the keys of a command, and past the
                // last of them the place for one more.
                property int cap: 0
                onCurrentIndexChanged: cap = 0
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Hotkeys")
                Keys.onLeftPressed: cap = Math.max(0, cap - 1)
                Keys.onRightPressed: if (currentItem) cap = Math.min(currentItem.modelData.keys.length, cap + 1)
                Keys.onReturnPressed: if (currentItem) currentItem.record()
                Keys.onEnterPressed: if (currentItem) currentItem.record()
                Keys.onDeletePressed: if (currentItem && currentItem.overridden) sheet.store.resetKeys(currentItem.modelData.id)
                delegate: Item {
                    id: keyRow
                    required property var modelData
                    required property int index
                    readonly property var definition: sheet.registry.definition(modelData.id)
                    readonly property bool editable: definition && definition.owner !== "editor"
                    readonly property bool overridden: sheet.registry.keyOverrides[modelData.id] !== undefined
                    readonly property bool recording: sheet.recordingId === modelData.id
                    readonly property bool keysHere: ListView.isCurrentItem && list.activeFocus
                    function record() { if (editable) sheet.beginRecording(modelData.id, list.cap); }
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.title
                    Accessible.description: modelData.keys.map(k => sheet.clashes[sheet.normalize(k)] === true
                        ? k + " (" + qsTr("Another command uses these keys too") + ")" : k).join(", ")
                    Accessible.selected: ListView.isCurrentItem
                    Accessible.onPressAction: { list.currentIndex = index; record(); }
                    onKeysHereChanged: if (keysHere) Accessible.announce(modelData.title + ". " + Accessible.description)
                    objectName: "hotkey:" + modelData.id
                    width: list.width
                    height: sheet.ui.s(36)
                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: sheet.ui.gap16
                        anchors.rightMargin: sheet.ui.gap16
                        radius: sheet.ui.radiusSmall
                        color: keyRow.keysHere ? sheet.ui.selection : rowHover.containsMouse ? sheet.ui.hover : "transparent"
                        border.width: keyRow.keysHere ? 1 : 0
                        border.color: sheet.ui.selectionOutline
                    }
                    MouseArea {
                        id: rowHover
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: list.currentIndex = keyRow.index
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: sheet.ui.gap24
                        anchors.rightMargin: sheet.ui.gap24
                        spacing: sheet.ui.gap8
                        Text {
                            Layout.fillWidth: true
                            text: keyRow.modelData.title
                            color: sheet.ui.text
                            font.family: sheet.ui.uiFont
                            font.pixelSize: sheet.ui.body
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignLeft
                        }
                        Text {
                            visible: !keyRow.editable
                            text: qsTr("Editor key")
                            color: sheet.ui.faint
                            font.family: sheet.ui.uiFont
                            font.pixelSize: sheet.ui.caption
                        }
                        // One cap group per sequence; the one being recorded
                        // shows the keys pressed so far, outlined in accent.
                        Repeater {
                            model: keyRow.recording && sheet.recordingIndex >= keyRow.modelData.keys.length
                                   ? keyRow.modelData.keys.concat([""]) : keyRow.modelData.keys
                            delegate: Rectangle {
                                id: capGroup
                                required property string modelData
                                required property int index
                                readonly property bool live: keyRow.recording && sheet.recordingIndex === index
                                readonly property bool clash: modelData !== "" && sheet.clashes[sheet.normalize(modelData)] === true
                                objectName: "keycap:" + keyRow.modelData.id + ":" + index
                                Layout.preferredHeight: sheet.ui.s(22)
                                Layout.preferredWidth: caps.implicitWidth + sheet.ui.gap8
                                radius: sheet.ui.radiusSmall
                                color: capHover.containsMouse && keyRow.editable ? sheet.ui.hover : "transparent"
                                readonly property bool keyed: keyRow.keysHere && keyRow.editable && list.cap === index
                                border.width: live || keyed ? 1 : 0
                                border.color: sheet.conflictId !== "" && live ? sheet.ui.danger : sheet.ui.accent
                                Row {
                                    id: caps
                                    anchors.centerIn: parent
                                    spacing: sheet.ui.gap2
                                    // A clash is a sign as well as a colour.
                                    Text {
                                        visible: capGroup.clash
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "⚠"
                                        color: sheet.ui.danger
                                        font.pixelSize: sheet.ui.caption
                                    }
                                    Repeater {
                                        model: capGroup.live
                                               ? (sheet.pendingSequence !== "" ? sheet.keyParts(sheet.pendingSequence) : [qsTr("Press keys…")])
                                               : sheet.keyParts(capGroup.modelData)
                                        delegate: Rectangle {
                                            required property string modelData
                                            height: sheet.ui.s(16)
                                            width: Math.max(height, capText.implicitWidth + sheet.ui.gap4 * 2)
                                            radius: sheet.ui.radiusSmall
                                            color: capGroup.clash ? sheet.ui.withAlpha(sheet.ui.danger, 0.14) : sheet.ui.rest
                                            Text {
                                                id: capText
                                                anchors.centerIn: parent
                                                text: parent.modelData
                                                color: capGroup.clash ? sheet.ui.danger : sheet.ui.muted
                                                font.family: sheet.ui.uiFont
                                                font.pixelSize: sheet.ui.caption
                                            }
                                        }
                                    }
                                }
                                MouseArea {
                                    id: capHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: keyRow.editable
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: { list.currentIndex = keyRow.index; sheet.beginRecording(keyRow.modelData.id, capGroup.index); }
                                }
                                ToolTip.visible: capHover.containsMouse && capGroup.clash
                                ToolTip.text: qsTr("Another command uses these keys too")
                            }
                        }
                        IconButton {
                            objectName: "addKey:" + keyRow.modelData.id
                            checkedLook: keyRow.keysHere && list.cap >= keyRow.modelData.keys.length
                            visible: keyRow.editable
                            iconName: "plus"
                            tooltip: qsTr("Add keys")
                            onClicked: { list.currentIndex = keyRow.index; sheet.beginRecording(keyRow.modelData.id, keyRow.modelData.keys.length); }
                        }
                        IconButton {
                            objectName: "resetKeys:" + keyRow.modelData.id
                            opacity: keyRow.overridden ? 1 : 0
                            enabled: keyRow.overridden
                            iconName: "undo"
                            tooltip: qsTr("Reset to default")
                            onClicked: sheet.store.resetKeys(keyRow.modelData.id)
                        }
                    }
                }
            }
        }
    }
    function keyParts(sequence) {
        const parts = sequence.endsWith("++") ? sequence.slice(0, -2).split("+").concat(["+"]) : sequence.split("+");
        return parts.map(function(p) { return p === "Meta" ? "Super" : p; });
    }

    // ---- Sync ---------------------------------------------------------------------
    // The vault as a private GitHub repository: backed up as you write and
    // brought back on any other computer.
    Component {
        id: syncPage
        PageColumn {
            id: syncColumn
            readonly property var sync: sheet.host ? sheet.host.vaultSync : null
            readonly property bool on: !!sync && sync.enabled
            property bool restoring: false
            property string chosenRepo: ""
            Component.onCompleted: if (sync) sync.refreshAccount()
            function when(date) {
                if (!date || isNaN(date.getTime())) return qsTr("never");
                const seconds = Math.round((Date.now() - date.getTime()) / 1000);
                if (seconds < 60) return qsTr("just now");
                if (seconds < 3600) return qsTr("%n min ago", "", Math.round(seconds / 60));
                if (seconds < 86400) return qsTr("%n h ago", "", Math.round(seconds / 3600));
                return Qt.formatDateTime(date, "d MMM yyyy, HH:mm");
            }

            // Status card
            Rectangle {
                objectName: "syncStatus"
                Layout.fillWidth: true
                Layout.topMargin: sheet.ui.gap8
                Layout.bottomMargin: sheet.ui.gap8
                implicitHeight: statusColumn.implicitHeight + sheet.ui.gap24
                radius: sheet.ui.islandRadius
                color: sheet.ui.stripe
                border.color: sheet.ui.outline
                ColumnLayout {
                    id: statusColumn
                    anchors.left: parent.left; anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: sheet.ui.gap12
                    spacing: sheet.ui.gap6
                    RowLayout {
                        spacing: sheet.ui.gap8
                        Rectangle {
                            width: sheet.ui.s(9); height: width; radius: width / 2
                            color: !syncColumn.sync || syncColumn.sync.state === "off" ? sheet.ui.faint
                                 : syncColumn.sync.state === "error" ? sheet.ui.danger
                                 : syncColumn.sync.state === "offline" || syncColumn.sync.state === "pending" ? "#d8a23a"
                                 : sheet.ui.accent
                            SequentialAnimation on opacity {
                                running: !!syncColumn.sync && syncColumn.sync.busy
                                loops: Animation.Infinite
                                alwaysRunToEnd: true
                                NumberAnimation { to: 0.3; duration: 500 }
                                NumberAnimation { to: 1; duration: 500 }
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: !syncColumn.sync ? qsTr("Sync is not available")
                                : !syncColumn.on ? qsTr("This vault is only on this computer")
                                : syncColumn.sync.state === "syncing" ? qsTr("Syncing…")
                                : syncColumn.sync.state === "offline" ? qsTr("Offline")
                                : syncColumn.sync.state === "error" ? qsTr("Sync needs attention")
                                : syncColumn.sync.state === "pending" ? qsTr("Changes waiting")
                                : qsTr("Backed up")
                            color: sheet.ui.text
                            font.family: sheet.ui.uiFont
                            font.pixelSize: sheet.ui.body
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        DialogButton {
                            ui: sheet.ui
                            visible: syncColumn.on
                            objectName: "syncNow"
                            text: qsTr("Sync now")
                            enabled: !syncColumn.sync.busy
                            onClicked: syncColumn.sync.syncNow()
                        }
                    }
                    SyncText {
                        visible: text !== ""
                        text: !syncColumn.sync ? "" : syncColumn.sync.message !== "" ? syncColumn.sync.message
                            : syncColumn.on ? qsTr("Last synced %1 · %2").arg(syncColumn.when(syncColumn.sync.lastSync)).arg(syncColumn.sync.remoteUrl.replace(/^https:\/\/github.com\//, "").replace(/\.git$/, ""))
                            : qsTr("Back it up to a private GitHub repository and every note, picture, board and setting follows you to your other computers.")
                    }
                }
            }

            SettingsRow {
                ui: sheet.ui
                label: qsTr("GitHub account")
                description: !syncColumn.sync ? "" : !syncColumn.sync.gitInstalled ? qsTr("Install git to use sync.")
                    : !syncColumn.sync.ghInstalled ? qsTr("Install the GitHub CLI (github-cli) to sign in.")
                    : syncColumn.sync.deviceCode !== "" ? qsTr("Enter %1 on the GitHub page that just opened.").arg(syncColumn.sync.deviceCode)
                    : syncColumn.sync.account !== "" ? qsTr("Signed in as %1").arg(syncColumn.sync.account)
                    : qsTr("Not signed in")
                DialogButton {
                    ui: sheet.ui
                    objectName: "syncSignIn"
                    visible: !!syncColumn.sync && syncColumn.sync.ghInstalled && syncColumn.sync.account === ""
                    primary: true
                    text: syncColumn.sync && syncColumn.sync.deviceCode !== "" ? syncColumn.sync.deviceCode : qsTr("Sign in…")
                    onClicked: syncColumn.sync.signIn()
                }
            }

            // ---- Not synced yet: create or connect ------------------------------
            GroupTitle { visible: !syncColumn.on; text: qsTr("Back up this vault") }
            SettingsRow {
                visible: !syncColumn.on
                ui: sheet.ui
                label: qsTr("Repository name")
                description: qsTr("Created on your GitHub account.")
                SettingsField {
                    id: repoName
                    objectName: "syncRepoName"
                    ui: sheet.ui
                    implicitWidth: sheet.ui.s(200)
                    text: syncColumn.sync ? syncColumn.sync.suggestedName() : ""
                    placeholder: qsTr("notes-vault")
                }
            }
            SettingsRow {
                visible: !syncColumn.on
                ui: sheet.ui
                label: qsTr("Private")
                description: qsTr("Only you can see a private repository.")
                SettingsSwitch { id: repoPrivate; ui: sheet.ui; checked: true; onToggled: checked => repoPrivate.checked = checked }
            }
            RowLayout {
                visible: !syncColumn.on
                Layout.fillWidth: true
                Layout.topMargin: sheet.ui.gap8
                Layout.bottomMargin: sheet.ui.gap8
                Item { Layout.fillWidth: true }
                DialogButton {
                    ui: sheet.ui
                    objectName: "syncCreate"
                    primary: true
                    enabled: !!syncColumn.sync && syncColumn.sync.account !== "" && !syncColumn.sync.busy && !!sheet.host.library && sheet.host.library.rootPath !== ""
                    text: repoPrivate.checked ? qsTr("Create private repository") : qsTr("Create public repository")
                    onClicked: syncColumn.sync.connectNew(repoName.currentText, repoPrivate.checked)
                }
            }
            SettingsRow {
                visible: !syncColumn.on
                ui: sheet.ui
                label: qsTr("Or use an existing repository")
                description: qsTr("owner/name or a git URL. What's there is merged with this vault.")
                SettingsField {
                    objectName: "syncExisting"
                    ui: sheet.ui
                    implicitWidth: sheet.ui.s(200)
                    placeholder: qsTr("you/notes")
                    onCommitted: text => { if (text.trim() !== "") syncColumn.sync.connectExisting(text) }
                }
            }

            // ---- Synced: how often, history -------------------------------------
            GroupTitle { visible: syncColumn.on; text: qsTr("Automatic sync") }
            SettingsRow {
                visible: syncColumn.on
                ui: sheet.ui
                label: qsTr("Save a version after")
                description: qsTr("How long writing pauses before a version is saved and sent to GitHub.")
                RowLayout {
                    spacing: sheet.ui.gap8
                    SettingsSegmented {
                        id: delayChoice
                        objectName: "syncDelayChoice"
                        ui: sheet.ui
                        property bool custom: false
                        readonly property var presets: ["30", "60", "300", "900"]
                        value: !custom && syncColumn.sync && presets.includes(String(syncColumn.sync.commitDelay))
                            ? String(syncColumn.sync.commitDelay) : syncColumn.sync ? "custom" : "60"
                        options: [{ value: "30", label: qsTr("30 s") }, { value: "60", label: qsTr("1 min") },
                                  { value: "300", label: qsTr("5 min") }, { value: "900", label: qsTr("15 min") },
                                  { value: "custom", label: qsTr("Custom") }]
                        onPicked: v => {
                            custom = v === "custom"
                            if (!custom) syncColumn.sync.commitDelay = Number(v)
                        }
                    }
                    SettingsField {
                        objectName: "syncDelayCustom"
                        visible: delayChoice.value === "custom"
                        ui: sheet.ui
                        implicitWidth: sheet.ui.s(80)
                        text: syncColumn.sync ? String(syncColumn.sync.commitDelay) : "60"
                        placeholder: qsTr("seconds")
                        onCommitted: text => {
                            const seconds = parseInt(text)
                            if (seconds > 0) syncColumn.sync.commitDelay = seconds
                        }
                    }
                    Text {
                        visible: delayChoice.value === "custom"
                        text: qsTr("s")
                        color: sheet.ui.muted
                        font.family: sheet.ui.uiFont
                        font.pixelSize: sheet.ui.small
                    }
                }
            }
            SettingsRow {
                visible: syncColumn.on
                ui: sheet.ui
                label: qsTr("Check for changes every")
                description: qsTr("Brings in what you wrote on other computers.")
                RowLayout {
                    spacing: sheet.ui.gap8
                    SettingsSegmented {
                        id: checkChoice
                        objectName: "syncCheckChoice"
                        ui: sheet.ui
                        property bool custom: false
                        readonly property var presets: ["1", "5", "15", "60"]
                        value: !custom && syncColumn.sync && presets.includes(String(syncColumn.sync.pushMinutes))
                            ? String(syncColumn.sync.pushMinutes) : syncColumn.sync ? "custom" : "5"
                        options: [{ value: "1", label: qsTr("1 min") }, { value: "5", label: qsTr("5 min") },
                                  { value: "15", label: qsTr("15 min") }, { value: "60", label: qsTr("1 h") },
                                  { value: "custom", label: qsTr("Custom") }]
                        onPicked: v => {
                            custom = v === "custom"
                            if (!custom) syncColumn.sync.pushMinutes = Number(v)
                        }
                    }
                    SettingsField {
                        objectName: "syncCheckCustom"
                        visible: checkChoice.value === "custom"
                        ui: sheet.ui
                        implicitWidth: sheet.ui.s(80)
                        text: syncColumn.sync ? String(syncColumn.sync.pushMinutes) : "5"
                        placeholder: qsTr("minutes")
                        onCommitted: text => {
                            const minutes = parseInt(text)
                            if (minutes > 0) syncColumn.sync.pushMinutes = minutes
                        }
                    }
                    Text {
                        visible: checkChoice.value === "custom"
                        text: qsTr("min")
                        color: sheet.ui.muted
                        font.family: sheet.ui.uiFont
                        font.pixelSize: sheet.ui.small
                    }
                }
            }
            SettingsRow {
                visible: syncColumn.on
                ui: sheet.ui
                label: qsTr("Sync settings too")
                description: qsTr("Theme, fonts, text size, graph and editor preferences.")
                SettingsSwitch {
                    ui: sheet.ui
                    checked: !!syncColumn.sync && syncColumn.sync.syncSettings
                    onToggled: checked => syncColumn.sync.syncSettings = checked
                }
            }
            RowLayout {
                visible: syncColumn.on
                Layout.fillWidth: true
                Layout.topMargin: sheet.ui.gap8
                spacing: sheet.ui.gap8
                DialogButton { ui: sheet.ui; text: qsTr("Open on GitHub"); onClicked: syncColumn.sync.openOnGitHub() }
                Item { Layout.fillWidth: true }
                DialogButton { ui: sheet.ui; danger: true; objectName: "syncOff"; text: qsTr("Turn off sync"); onClicked: syncColumn.sync.disconnectVault() }
            }
            GroupTitle { visible: syncColumn.on && !!syncColumn.sync && syncColumn.sync.history.length > 0; text: qsTr("Recent versions") }
            Repeater {
                model: syncColumn.on && syncColumn.sync ? syncColumn.sync.history.slice(0, 8) : []
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.preferredHeight: sheet.ui.rowHeight
                    spacing: sheet.ui.gap8
                    OutlineIcon { Layout.preferredWidth: sheet.ui.smallIconSize; Layout.preferredHeight: width; name: "clock"; color: sheet.ui.faint }
                    Text {
                        Layout.fillWidth: true
                        text: modelData.subject
                        color: sheet.ui.text
                        font.family: sheet.ui.uiFont
                        font.pixelSize: sheet.ui.small
                        elide: Text.ElideRight
                    }
                    Text {
                        text: syncColumn.when(modelData.when)
                        color: sheet.ui.muted
                        font.family: sheet.ui.uiFont
                        font.pixelSize: sheet.ui.caption
                    }
                }
            }

            // ---- New computer ---------------------------------------------------
            GroupTitle { text: qsTr("Set up on a new computer") }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Restore a vault")
                description: qsTr("Download a vault you backed up and open it here, with its settings.")
                DialogButton {
                    ui: sheet.ui
                    objectName: "syncFindVaults"
                    enabled: !!syncColumn.sync && syncColumn.sync.account !== ""
                    text: syncColumn.restoring ? qsTr("Hide") : qsTr("Find my vaults")
                    onClicked: { syncColumn.restoring = !syncColumn.restoring; if (syncColumn.restoring) syncColumn.sync.listRepos(); }
                }
            }
            Repeater {
                model: syncColumn.restoring && syncColumn.sync ? syncColumn.sync.repos.slice(0, 30) : []
                delegate: Rectangle {
                    id: repoRow
                    required property var modelData
                    readonly property bool chosen: syncColumn.chosenRepo === modelData.name
                    Layout.fillWidth: true
                    Layout.preferredHeight: sheet.ui.rowHeight + sheet.ui.gap8
                    radius: sheet.ui.radiusSmall
                    color: chosen ? sheet.ui.selected : repoMouse.containsMouse ? sheet.ui.hover : "transparent"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: sheet.ui.gap8; anchors.rightMargin: sheet.ui.gap8
                        spacing: sheet.ui.gap8
                        OutlineIcon { Layout.preferredWidth: sheet.ui.smallIconSize; Layout.preferredHeight: width; name: repoRow.modelData.private ? "lock" : "folder"; color: repoRow.modelData.vault ? sheet.ui.accent : sheet.ui.muted }
                        Text { Layout.fillWidth: true; text: repoRow.modelData.name; color: sheet.ui.text; font.family: sheet.ui.uiFont; font.pixelSize: sheet.ui.small; elide: Text.ElideRight }
                        Text { visible: repoRow.modelData.vault; text: qsTr("Corvus vault"); color: sheet.ui.accent; font.family: sheet.ui.uiFont; font.pixelSize: sheet.ui.caption }
                    }
                    MouseArea { id: repoMouse; anchors.fill: parent; hoverEnabled: true; onClicked: syncColumn.chosenRepo = repoRow.modelData.name }
                }
            }
            SyncText {
                visible: syncColumn.restoring && syncColumn.chosenRepo !== ""
                Layout.topMargin: sheet.ui.gap8
                text: qsTr("It will be downloaded to %1 and opened.").arg(syncColumn.sync ? syncColumn.sync.defaultRestoreFolder(syncColumn.chosenRepo) : "")
            }
            RowLayout {
                visible: syncColumn.restoring && syncColumn.chosenRepo !== ""
                Layout.fillWidth: true
                Layout.topMargin: sheet.ui.gap8
                Layout.bottomMargin: sheet.ui.gap16
                Item { Layout.fillWidth: true }
                DialogButton {
                    ui: sheet.ui
                    primary: true
                    objectName: "syncRestore"
                    enabled: !syncColumn.sync.busy
                    text: qsTr("Restore vault")
                    onClicked: syncColumn.sync.restore(syncColumn.chosenRepo, syncColumn.sync.defaultRestoreFolder(syncColumn.chosenRepo))
                }
            }
        }
    }

    // ---- About -------------------------------------------------------------------
    Component {
        id: aboutPage
        PageColumn {
            Text {
                Layout.topMargin: sheet.ui.gap8
                text: "Corvus"
                color: sheet.ui.text
                font.family: sheet.ui.uiFont
                font.pixelSize: sheet.ui.title
                font.weight: Font.DemiBold
            }
            Text {
                Layout.fillWidth: true
                Layout.bottomMargin: sheet.ui.gap8
                text: qsTr("Markdown notes for Omarchy, kept as plain files in a folder.")
                color: sheet.ui.muted
                font.family: sheet.ui.uiFont
                font.pixelSize: sheet.ui.small
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignLeft
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Version")
                Text {
                    objectName: "aboutVersion"
                    text: Qt.application.version
                    color: sheet.ui.muted
                    font.family: sheet.ui.uiFont
                    font.pixelSize: sheet.ui.small
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("License")
                description: qsTr("Free to use, change and share.")
                Text {
                    text: "MIT"
                    color: sheet.ui.muted
                    font.family: sheet.ui.uiFont
                    font.pixelSize: sheet.ui.small
                }
            }
            SettingsRow {
                ui: sheet.ui
                label: qsTr("Icons")
                description: qsTr("Hugeicons Stroke Rounded, under the MIT license.")
                Text {
                    text: "hugeicons.com"
                    color: sheet.ui.muted
                    font.family: sheet.ui.uiFont
                    font.pixelSize: sheet.ui.small
                }
            }
        }
    }
}
