import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

// The stats popover (spec §4: clicking the status bar's word count) and the
// writing goal it keeps (spec §5.13). On the Popover surface above the word
// count, 280 wide:
//
//   NOTE                         WRITTEN
//   Words               412      This session      126
//   Characters        2,301      Today             540
//     without spaces  1,902      GOAL
//   Sentences            31      ◔ 412 / 1,500 words · from the note's goal
//   Paragraphs           12      [ 500 ] words this session   Set  Clear
//   Reading time      2 min
//   Speaking time     4 min
//
// The goal is the note's `goal` front-matter property when it has one (the
// note's words against it), else the session goal set here (words written
// since the app started against it). The status bar and the focus HUD show
// `progress` as a ring; crossing the goal while writing shows a toast.
Popup {
    id: popover
    objectName: "statsPopover"
    required property var ui
    property var host: null          // the window: showToast()
    property var current: null       // the active document's Backend
    property var pane: null          // the active DocumentPane
    // Where it opens from: the status bar's word count, in the window.
    property real anchorRight: parent ? parent.width : 0
    property real anchorBottom: parent ? parent.height : 0

    // ── Goal ──────────────────────────────────────────────────────────────
    property int sessionGoal: 0
    property int noteGoal: 0
    readonly property string goalKind: noteGoal > 0 ? "note" : sessionGoal > 0 ? "session" : ""
    readonly property int goalTarget: goalKind === "note" ? noteGoal : goalKind === "session" ? sessionGoal : 0
    readonly property int goalValue: goalKind === "note" ? (current ? current.wordCount : 0)
        : goalKind === "session" ? (current ? current.wordsWrittenSession : 0) : 0
    readonly property real progress: goalTarget > 0 ? Math.min(1, goalValue / goalTarget) : 0
    readonly property bool reached: goalTarget > 0 && goalValue >= goalTarget
    readonly property string goalText: goalTarget > 0
        ? qsTr("%1 / %2").arg(goalValue.toLocaleString(Qt.locale(), 'f', 0)).arg(goalTarget.toLocaleString(Qt.locale(), 'f', 0))
        : ""

    // A toast when the goal is crossed by writing, not when a note that is
    // already past it opens or the goal changes.
    property string lastGoalKey: ""
    property bool reachedShown: false
    property int lastWritten: 0
    readonly property string goalKey: goalKind + "|" + goalTarget + "|" + (current ? current.fileUrl.toString() : "")
    onGoalKeyChanged: Qt.callLater(checkGoal)
    onGoalValueChanged: Qt.callLater(checkGoal)
    function checkGoal() {
        const written = current ? current.wordsWrittenSession : 0;
        const wrote = written > lastWritten;
        lastWritten = written;
        if (goalKey !== lastGoalKey) {
            lastGoalKey = goalKey;
            reachedShown = reached;
            return;
        }
        if (reached && !reachedShown && wrote) {
            reachedShown = true;
            if (host && host.showToast)
                host.showToast(goalKind === "note" ? qsTr("Reached this note's goal of %L1 words").arg(goalTarget)
                                                   : qsTr("Reached your session goal of %L1 words").arg(goalTarget));
        } else if (!reached) {
            reachedShown = false;
        }
    }

    // The note's `goal` property, from the index's front matter rows.
    Item {
        visible: false
        Repeater {
            id: propertyRows
            model: typeof vault !== "undefined" ? vault.properties : null
            delegate: Item {
                required property string key
                required property var value
            }
            onItemAdded: Qt.callLater(popover.readNoteGoal)
            onItemRemoved: Qt.callLater(popover.readNoteGoal)
        }
    }
    function readNoteGoal() {
        let goal = 0;
        for (let i = 0; i < propertyRows.count; ++i) {
            const row = propertyRows.itemAt(i);
            if (row && row.key.toLowerCase() === "goal") {
                const n = parseInt(String(row.value).replace(/[^0-9]/g, ""), 10);
                if (n > 0) goal = n;
            }
        }
        noteGoal = goal;
    }

    // ── Counts ────────────────────────────────────────────────────────────
    property var stats: ({})
    property var selectionStats: ({})
    readonly property bool hasSelection: !!(pane && pane.textEdit && pane.textEdit.selectionStart !== pane.textEdit.selectionEnd)
    function refresh() {
        if (!current || !pane || !pane.textEdit) { stats = ({}); selectionStats = ({}); return; }
        const editor = pane.textEdit;
        stats = current.textStatistics(editor.getText(0, editor.length));
        selectionStats = hasSelection ? current.textStatistics(editor.selectedText) : ({});
    }
    Timer { id: recount; interval: 150; onTriggered: popover.refresh() }
    Connections {
        target: popover.opened && popover.pane ? popover.pane.textEdit : null
        ignoreUnknownSignals: true
        function onTextChanged() { recount.restart(); }
        function onSelectedTextChanged() { recount.restart(); }
    }
    onOpened: { refresh(); goalField.text = sessionGoal > 0 ? String(sessionGoal) : ""; contentItem.forceActiveFocus(); }
    onCurrentChanged: if (opened) refresh()

    function number(n) { return (n || 0).toLocaleString(Qt.locale(), 'f', 0); }
    function minutes(n) { return n > 0 ? qsTr("%Ln min", "", n) : qsTr("under a minute"); }
    function setSessionGoal() {
        const n = parseInt(goalField.text.replace(/[^0-9]/g, ""), 10);
        sessionGoal = n > 0 ? n : 0;
    }

    modal: false
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    padding: ui.gap12
    width: ui.s(280)
    x: Math.round(Math.max(ui.gap8, anchorRight - width))
    y: Math.round(anchorBottom - height - ui.gap4)
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: popover.ui.enterDuration; easing.type: Easing.OutQuint } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: popover.ui.exitDuration; easing.type: Easing.OutQuint } }

    background: Rectangle {
        color: popover.ui.floating
        radius: popover.ui.radiusCard
        border.color: popover.ui.outline
        Rectangle {
            z: -1
            anchors.fill: parent
            anchors.topMargin: popover.ui.s(4)
            anchors.bottomMargin: -popover.ui.s(8)
            anchors.leftMargin: popover.ui.s(2)
            anchors.rightMargin: popover.ui.s(2)
            radius: parent.radius
            color: Qt.rgba(0, 0, 0, popover.ui.shadowPopover.opacity * 0.5)
        }
    }

    // A ring that fills clockwise with the goal's progress; the accent once
    // the goal is reached. Also used by the status bar and the focus HUD.
    component GoalRing: Item {
        id: ring
        required property var ui
        property real progress: 0
        property bool done: false
        property real stroke: Math.max(1.5, width / 7)
        implicitWidth: ui.s(12)
        implicitHeight: implicitWidth
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                fillColor: "transparent"
                strokeColor: ring.ui.ink(0.14)
                strokeWidth: ring.stroke
                PathAngleArc {
                    centerX: ring.width / 2; centerY: ring.height / 2
                    radiusX: (ring.width - ring.stroke) / 2; radiusY: radiusX
                    startAngle: 0; sweepAngle: 360
                }
            }
            ShapePath {
                fillColor: "transparent"
                strokeColor: ring.ui.accent
                strokeWidth: ring.stroke
                capStyle: ShapePath.FlatCap
                PathAngleArc {
                    centerX: ring.width / 2; centerY: ring.height / 2
                    radiusX: (ring.width - ring.stroke) / 2; radiusY: radiusX
                    startAngle: -90; sweepAngle: 360 * Math.max(0, Math.min(1, ring.progress))
                }
            }
        }
    }

    component SectionLabel: Label {
        color: popover.ui.sectionLabel
        font.family: popover.ui.uiFont
        font.pixelSize: popover.ui.caption
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        topPadding: popover.ui.gap4
        bottomPadding: popover.ui.gap2
    }
    component StatRow: Item {
        id: row
        property string label
        property string value
        property bool indent: false
        width: parent ? parent.width : 0
        implicitHeight: popover.ui.s(22)
        Label {
            anchors.left: parent.left
            anchors.leftMargin: row.indent ? popover.ui.gap12 : 0
            anchors.verticalCenter: parent.verticalCenter
            text: row.label
            color: popover.ui.muted
            font.family: popover.ui.uiFont
            font.pixelSize: popover.ui.small
        }
        Label {
            objectName: "stat_" + row.objectName
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: row.value
            color: popover.ui.text
            font.family: popover.ui.uiFont
            font.pixelSize: popover.ui.small
            font.features: popover.ui.tabularNumbers
        }
    }

    contentItem: Column {
        spacing: 0

        SectionLabel { text: qsTr("Note") }
        StatRow { objectName: "words"; label: qsTr("Words"); value: popover.number(popover.stats.words) }
        StatRow { objectName: "characters"; label: qsTr("Characters"); value: popover.number(popover.stats.characters) }
        StatRow { objectName: "charactersNoSpaces"; label: qsTr("without spaces"); indent: true; value: popover.number(popover.stats.charactersNoSpaces) }
        StatRow { objectName: "sentences"; label: qsTr("Sentences"); value: popover.number(popover.stats.sentences) }
        StatRow { objectName: "paragraphs"; label: qsTr("Paragraphs"); value: popover.number(popover.stats.paragraphs) }
        StatRow { objectName: "reading"; label: qsTr("Reading time"); value: popover.minutes(popover.stats.readingMinutes) }
        StatRow { objectName: "speaking"; label: qsTr("Speaking time"); value: popover.minutes(popover.stats.speakingMinutes) }

        SectionLabel { visible: popover.hasSelection; text: qsTr("Selection"); topPadding: popover.ui.gap8 }
        StatRow { objectName: "selectionWords"; visible: popover.hasSelection; label: qsTr("Words"); value: popover.number(popover.selectionStats.words) }
        StatRow { objectName: "selectionCharacters"; visible: popover.hasSelection; label: qsTr("Characters"); value: popover.number(popover.selectionStats.characters) }

        SectionLabel { text: qsTr("Written"); topPadding: popover.ui.gap8 }
        StatRow { objectName: "session"; label: qsTr("This session"); value: popover.number(popover.current ? popover.current.wordsWrittenSession : 0) }
        StatRow { objectName: "today"; label: qsTr("Today"); value: popover.number(popover.current ? popover.current.wordsWrittenToday : 0) }

        SectionLabel { text: qsTr("Goal"); topPadding: popover.ui.gap8 }
        Row {
            visible: popover.goalTarget > 0
            height: popover.ui.s(24)
            spacing: popover.ui.gap8
            GoalRing {
                ui: popover.ui
                anchors.verticalCenter: parent.verticalCenter
                implicitWidth: popover.ui.s(14)
                progress: popover.progress
            }
            Label {
                objectName: "goalProgress"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("%1 words").arg(popover.goalText)
                color: popover.ui.text
                font.family: popover.ui.uiFont
                font.pixelSize: popover.ui.small
                font.features: popover.ui.tabularNumbers
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: popover.goalKind === "note" ? qsTr("note goal") : qsTr("this session")
                color: popover.ui.muted
                font.family: popover.ui.uiFont
                font.pixelSize: popover.ui.caption
            }
        }
        Label {
            width: parent.width
            visible: popover.goalKind === "note"
            wrapMode: Text.Wrap
            text: qsTr("From the note's goal property.")
            color: popover.ui.muted
            font.family: popover.ui.uiFont
            font.pixelSize: popover.ui.caption
            bottomPadding: popover.ui.gap4
        }
        Item { width: 1; height: popover.ui.gap4 }
        Row {
            spacing: popover.ui.gap6
            TextField {
                id: goalField
                objectName: "sessionGoalField"
                Accessible.name: qsTr("Word goal")
                width: popover.ui.s(72)
                height: popover.ui.fieldHeight
                topPadding: 0; bottomPadding: 0
                leftPadding: popover.ui.gap8; rightPadding: popover.ui.gap8
                placeholderText: "500"
                placeholderTextColor: popover.ui.disabled
                inputMethodHints: Qt.ImhDigitsOnly
                validator: IntValidator { bottom: 0; top: 1000000 }
                color: popover.ui.text
                font.family: popover.ui.uiFont
                font.pixelSize: popover.ui.small
                font.features: popover.ui.tabularNumbers
                verticalAlignment: TextInput.AlignVCenter
                background: Rectangle {
                    color: "transparent"
                    radius: popover.ui.radiusSmall
                    border.color: goalField.activeFocus ? popover.ui.accent : popover.ui.outline
                }
                onAccepted: popover.setSessionGoal()
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("words this session")
                color: popover.ui.muted
                font.family: popover.ui.uiFont
                font.pixelSize: popover.ui.small
            }
        }
        Item { width: 1; height: popover.ui.gap8 }
        Row {
            spacing: popover.ui.gap6
            DialogButton {
                objectName: "setSessionGoal"
                ui: popover.ui
                text: qsTr("Set goal")
                onClicked: popover.setSessionGoal()
            }
            DialogButton {
                ui: popover.ui
                visible: popover.sessionGoal > 0
                text: qsTr("Clear")
                onClicked: { popover.sessionGoal = 0; goalField.text = ""; }
            }
            // The note's goal is its `goal` property, edited by the chips row.
            DialogButton {
                id: noteGoalButton
                objectName: "editNoteGoal"
                ui: popover.ui
                visible: !!(popover.pane && popover.pane.editProperty) && !!popover.current
                         && popover.current.fileUrl.toString() !== ""
                text: popover.noteGoal > 0 ? qsTr("Edit note goal…") : qsTr("Note goal…")
                onClicked: {
                    const pane = popover.pane;
                    popover.close();
                    pane.editProperty(null, "goal");
                }
            }
        }
    }
}
