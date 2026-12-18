import QtQuick
import QtQuick.Controls

// Focus mode over one document pane (spec §5.13, notes-ui "Focus &
// typewriter"). Two layers on top of the editor, both drawn, never written:
//
// - Dimming: every paragraph but the caret's (or every sentence but the
//   caret's) sits under the page colour at 0.65, so it reads at 0.35 ink
//   (iA Writer). The lit span comes from Backend.focusSpan() and its shape
//   from the editor's own layout (positionToRectangle), like the block
//   decorations, so the text, its formats and the undo stack are untouched.
// - The HUD: a 2 px goal line in the accent along the bottom edge and an
//   11 px caption bottom-right (goal ring, words or goal progress, the
//   clock, the dimming level), shown on pointer movement and gone 2 s later.
//
// The pane hosts it over its editor; the window supplies `focusDimming`
// ("paragraph", "sentence" or "off") and `goals` (the stats popover).
Item {
    id: overlay
    objectName: "focusOverlay"
    required property var ui
    required property var pane
    required property var editor
    required property var flick
    required property var document
    property var host: null
    property bool active: false

    readonly property string dimming: host && host.focusDimming !== undefined ? host.focusDimming : "paragraph"
    readonly property var goals: host && host.goals !== undefined ? host.goals : null
    // While a selection, a popover or the find bar is up, everything shows.
    readonly property bool dimmed: active && visible && dimming !== "off" && pane.viewMode !== "read"
        && !pane.searchOpen && pane.popoverKind === "" && editor.selectionStart === editor.selectionEnd

    // The lit span in document positions. The comma terms tie the binding to
    // edits and caret moves.
    readonly property var span: dimmed
        ? (editor.length, editor.cursorPosition, document.focusSpan(editor.cursorPosition, dimming === "sentence"))
        : null
    function layoutRect(position) {
        // Re-read on layout changes as well (wrapping, block spacing, zoom).
        editor.cursorRectangle; editor.contentHeight; editor.width;
        return editor.positionToRectangle(position);
    }
    readonly property rect startRect: span ? layoutRect(span.start) : Qt.rect(0, 0, 0, 0)
    readonly property rect endRect: span ? layoutRect(span.end) : Qt.rect(0, 0, 0, 0)
    // Into this item's coordinates.
    readonly property real originX: editor.x - flick.contentX
    readonly property real originY: editor.y - flick.contentY
    readonly property real litTop: Math.round(originY + startRect.y)
    readonly property real firstBottom: Math.round(originY + startRect.y + startRect.height)
    readonly property real lastTop: Math.round(originY + endRect.y)
    readonly property real litBottom: Math.round(originY + endRect.y + endRect.height)
    readonly property color veil: ui.withAlpha(pane.pageColor, 0.65)

    Item {
        id: dimLayer
        objectName: "focusDimLayer"
        anchors.fill: parent
        clip: true
        visible: opacity > 0
        opacity: overlay.dimmed ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: overlay.ui.exitDuration; easing.type: Easing.OutCubic } }

        Rectangle {
            objectName: "focusDimAbove"
            width: parent.width
            height: Math.max(0, overlay.litTop)
            color: overlay.veil
        }
        Rectangle {
            objectName: "focusDimBelow"
            y: overlay.litBottom
            width: parent.width
            height: Math.max(0, parent.height - y)
            color: overlay.veil
        }
        // A sentence starts and ends inside lines: dim the rest of those.
        Rectangle {
            visible: overlay.dimming === "sentence"
            y: overlay.litTop
            width: Math.max(0, Math.round(overlay.originX + overlay.startRect.x))
            height: Math.max(0, overlay.firstBottom - overlay.litTop)
            color: overlay.veil
        }
        Rectangle {
            visible: overlay.dimming === "sentence"
            x: Math.round(overlay.originX + overlay.endRect.x)
            y: overlay.lastTop
            width: Math.max(0, parent.width - x)
            height: Math.max(0, overlay.litBottom - overlay.lastTop)
            color: overlay.veil
        }
    }

    // ── HUD ───────────────────────────────────────────────────────────────
    property bool hudShown: false
    property date now: new Date()
    onActiveChanged: {
        if (active) { now = new Date(); hudShown = true; hudTimer.restart(); }
        else hudShown = false;
    }
    Timer { interval: 30000; repeat: true; running: overlay.active; onTriggered: overlay.now = new Date() }
    Timer {
        id: hudTimer
        interval: 2000
        onTriggered: if (!hudHover.hovered) overlay.hudShown = false
    }
    HoverHandler {
        enabled: overlay.active
        onPointChanged: { overlay.hudShown = true; hudTimer.restart(); }
    }
    Connections {
        target: overlay.active ? overlay.editor : null
        function onTextChanged() { if (overlay.hudShown && !hudTimer.running) hudTimer.restart(); }
    }

    Item {
        id: hud
        objectName: "focusHud"
        anchors.fill: parent
        visible: overlay.active && opacity > 0
        opacity: overlay.hudShown ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: overlay.hudShown ? overlay.ui.enterDuration : overlay.ui.exitDuration; easing.type: Easing.OutCubic } }

        Rectangle {
            objectName: "focusGoalLine"
            anchors.bottom: parent.bottom
            visible: overlay.goals && overlay.goals.goalTarget > 0
            width: Math.round(parent.width * (overlay.goals ? overlay.goals.progress : 0))
            height: overlay.ui.gap2
            color: overlay.ui.accent
        }
        Row {
            id: caption
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: overlay.ui.gap16
            anchors.bottomMargin: overlay.ui.gap12
            spacing: overlay.ui.gap6
            HoverHandler { id: hudHover }

            StatsPopover.GoalRing {
                ui: overlay.ui
                anchors.verticalCenter: parent.verticalCenter
                visible: overlay.goals && overlay.goals.goalTarget > 0
                implicitWidth: overlay.ui.s(11)
                progress: overlay.goals ? overlay.goals.progress : 0
            }
            Label {
                objectName: "focusHudWords"
                anchors.verticalCenter: parent.verticalCenter
                text: overlay.goals && overlay.goals.goalTarget > 0 ? overlay.goals.goalText
                    : qsTr("%Ln words", "", overlay.document ? overlay.document.wordCount : 0)
                color: overlay.ui.muted
                font.family: overlay.ui.uiFont
                font.pixelSize: overlay.ui.caption
                font.features: overlay.ui.tabularNumbers
            }
            Label { anchors.verticalCenter: parent.verticalCenter; text: "·"; color: overlay.ui.disabled; font.family: overlay.ui.uiFont; font.pixelSize: overlay.ui.caption }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: overlay.now.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
                color: overlay.ui.muted
                font.family: overlay.ui.uiFont
                font.pixelSize: overlay.ui.caption
                font.features: overlay.ui.tabularNumbers
            }
            Label { anchors.verticalCenter: parent.verticalCenter; text: "·"; color: overlay.ui.disabled; font.family: overlay.ui.uiFont; font.pixelSize: overlay.ui.caption }
            Label {
                objectName: "focusDimmingButton"
                anchors.verticalCenter: parent.verticalCenter
                text: overlay.dimming === "sentence" ? qsTr("Sentence") : overlay.dimming === "off" ? qsTr("No dimming") : qsTr("Paragraph")
                color: dimMouse.containsMouse ? overlay.ui.text : overlay.ui.muted
                font.family: overlay.ui.uiFont
                font.pixelSize: overlay.ui.caption
                ToolTip.visible: dimMouse.containsMouse
                ToolTip.delay: 450
                ToolTip.text: qsTr("Change what stays lit")
                MouseArea {
                    id: dimMouse
                    anchors.fill: parent
                    anchors.margins: -overlay.ui.gap4
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (overlay.host && overlay.host.cycleFocusDimming) overlay.host.cycleFocusDimming()
                }
            }
        }
    }
}
