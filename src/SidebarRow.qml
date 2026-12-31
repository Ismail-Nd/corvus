import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One sidebar row (redesign spec §5.5): 28 px plus a 2 px gap that belongs to
// it, so hover and "here" fills never touch. 8 px from the sidebar's edges,
// 16 px of indent per level with a 1 px guide at each level, a 12 px fold
// chevron in a 16 px column, a 14 px icon at 0.55, the label in body type
// (folders medium) and a count at 0.65.
//
// Three looks, never mixed: hover is a 0.08 fill; "you are here" is a 0.14
// fill with a 2 px accent edge at the leading side; keyboard focus is the
// Omarchy selection (theme selection fill, 1 px foreground outline). A row
// being renamed swaps its label for a 24 px outlined field.
Item {
    id: row
    required property var ui
    property string label
    property string detail
    property string iconName
    property int depth: 0
    property bool expandable: false
    property bool expanded: false
    property bool marked: false
    property bool multiSelectable: false
    signal toggleSelection()
    property bool current: false
    // The row the tree's keyboard cursor is on, while the tree has focus.
    property bool keySelected: false
    property bool dropTarget: false
    property bool emphasized: false
    // A collapsed folder holding the current note tints its icon, so the way
    // back is visible without marking a second "here".
    property bool holdsCurrent: false
    property bool indentGuides: false
    // Lists without folders (the outline) leave out the chevron's column, so
    // their text lines up with the section headings.
    property bool disclosureColumn: true
    // Where the content starts, from the sidebar's edge: the 8 px margin and
    // the plate's 8 px padding.
    property int leadingInset: ui.s(16)
    property bool renaming: false
    property string renameText: label
    readonly property alias hovered: mouse.containsMouse
    readonly property int indentStep: ui.s(16)
    signal clicked()
    signal toggled()
    signal renameAccepted(string text)
    signal renameCanceled()

    Accessible.role: indentGuides || expandable ? Accessible.TreeItem : Accessible.ListItem
    Accessible.name: label
    Accessible.description: detail
    Accessible.selectable: true
    Accessible.selected: current || marked
    Accessible.focused: keySelected
    Accessible.expandable: expandable
    Accessible.expanded: expandable && expanded
    Accessible.onPressAction: press()
    // The list has the keyboard, not its rows, so each row says its own name
    // when the cursor comes to it.
    onKeySelectedChanged: if (keySelected && !renaming) Accessible.announce(label)
    function press() { if (expandable) toggled(); else clicked(); }
    function openMenu(event) {
        if (event.key !== Qt.Key_Menu && !(event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) return false;
        contextRequested(0, height);
        return true;
    }

    implicitHeight: ui.rowHeight + ui.s(2)
    implicitWidth: 200

    // Indent guides: a hairline down the middle of each ancestor's chevron
    // column, so deep trees read as levels.
    Repeater {
        model: row.indentGuides ? row.depth : 0
        delegate: Rectangle {
            required property int index
            x: row.leadingInset + index * row.indentStep + ui.s(8)
            y: 0
            width: 1
            height: row.height
            color: ui.hairline
        }
    }

    Rectangle {
        id: plate
        anchors.fill: parent
        anchors.leftMargin: ui.s(8)
        anchors.rightMargin: ui.s(8)
        anchors.bottomMargin: ui.s(2)
        radius: ui.radiusSmall
        color: row.marked || row.keySelected ? ui.selection
             : mouse.containsMouse && !row.renaming ? ui.hover : "transparent"
        border.width: row.marked || row.dropTarget ? 2 : row.keySelected ? 1 : 0
        border.color: row.marked || row.dropTarget ? ui.accent : ui.selectionOutline
        BloomDots {
            ui: row.ui
            show: row.current && !row.renaming
            anchors.right: parent.right
            anchors.rightMargin: ui.gap6
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, Math.min(parent.width * .4, rowTitle.width - rowTitle.implicitWidth))
            height: parent.height - ui.gap6
        }
        // "You are here" is a wash of accent that starts at the row's
        // leading edge and crumbles away about 40% of the way across: solid
        // at the edge, then broken into uneven grains with a ragged rim.
        Loader {
            id: wash
            objectName: "currentWash"
            active: row.current
            width: parent.width * 0.4
            height: parent.height
            readonly property color tint: ui.accent
            readonly property int grain: Math.max(2, Math.round(ui.s(2)))
            // A seed from the label keeps the same grain on every repaint.
            readonly property int seed: {
                let h = 7
                for (let i = 0; i < row.label.length; ++i) h = (h * 31 + row.label.charCodeAt(i)) % 2147483646
                return h + 1
            }
            onTintChanged: item?.requestPaint()
            onSeedChanged: item?.requestPaint()
            sourceComponent: Canvas {
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    let state = wash.seed
                    function random() {
                        state = state * 16807 % 2147483647
                        return state / 2147483647
                    }
                    const r = ui.radiusSmall
                    ctx.save()
                    ctx.beginPath()
                    ctx.moveTo(r, 0); ctx.lineTo(width, 0); ctx.lineTo(width, height)
                    ctx.lineTo(r, height); ctx.arcTo(0, height, 0, height - r, r)
                    ctx.lineTo(0, r); ctx.arcTo(0, 0, r, 0, r)
                    ctx.closePath()
                    ctx.clip()
                    ctx.fillStyle = wash.tint
                    const step = wash.grain
                    const p1 = random() * 6.28, p2 = random() * 6.28
                    for (let y = 0; y < height; y += step) {
                        const v = y / Math.max(1, height)
                        // Each line of grains gives out at its own point.
                        const rim = .72 + .16 * Math.sin(9 * v + p1) + .1 * Math.sin(23 * v + p2) + .08 * (random() - .5)
                        for (let x = 0; x < width; x += step) {
                            const u = x / width
                            if (u > rim) break
                            const fade = Math.pow(1 - u / rim, 1.25)
                            // Past the solid edge, grains drop out and vary.
                            const keep = u < .12 ? 1 : random() < .35 + .75 * fade
                            if (!keep) continue
                            ctx.globalAlpha = Math.min(.34, .34 * fade * (.55 + .7 * random()))
                            ctx.fillRect(x, y, step, step)
                        }
                    }
                    ctx.restore()
                }
            }
        }
    }

    RowLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: row.height - ui.s(2)
        anchors.leftMargin: row.leadingInset + row.depth * row.indentStep
        anchors.rightMargin: ui.s(16)
        spacing: ui.s(4)

        Item {
            Layout.preferredWidth: ui.ic(16)
            Layout.preferredHeight: ui.ic(16)
            visible: row.disclosureColumn
            OutlineIcon {
                anchors.centerIn: parent
                width: ui.smallIconSize; height: ui.smallIconSize
                visible: row.expandable
                name: row.expanded ? "chevron-down" : "chevron-right"
                color: ui.text
                opacity: 0.75
            }
        }
        OutlineIcon {
            visible: row.iconName !== ""
            Layout.preferredWidth: ui.iconSize
            Layout.preferredHeight: ui.iconSize
            Layout.rightMargin: ui.s(4)
            name: row.iconName
            color: row.current || row.holdsCurrent ? ui.accent : ui.text
            opacity: row.current || row.holdsCurrent ? 1 : 0.75
        }
        Label {
            id: rowTitle
            visible: !row.renaming
            horizontalAlignment: Text.AlignLeft
            Layout.fillWidth: true
            text: row.label
            elide: Text.ElideRight
            color: ui.text
            font.family: ui.uiFont
            font.pixelSize: ui.body
            font.weight: row.expandable || row.emphasized ? Font.Medium : Font.Normal
            textFormat: Text.PlainText
        }
        // Inline rename: Enter keeps, Esc or leaving the field puts it back.
        Rectangle {
            visible: row.renaming
            Layout.fillWidth: true
            Layout.preferredHeight: ui.s(24)
            radius: ui.radiusSmall
            color: ui.page
            border.width: 1
            border.color: ui.accent
            TextInput {
                id: renameField
                objectName: "renameField"
                anchors.fill: parent
                anchors.leftMargin: ui.s(6)
                anchors.rightMargin: ui.s(6)
                verticalAlignment: TextInput.AlignVCenter
                color: ui.text
                selectionColor: ui.accent
                selectedTextColor: ui.accentForeground
                font.family: ui.uiFont
                font.pixelSize: ui.body
                clip: true
                selectByMouse: true
                Accessible.name: qsTr("New name")
                property bool done: false
                Keys.onReturnPressed: finish(true)
                Keys.onEnterPressed: finish(true)
                Keys.onEscapePressed: finish(false)
                onActiveFocusChanged: if (!activeFocus && row.renaming) finish(false)
                function finish(keep) {
                    if (done) return;
                    done = true;
                    if (keep && text.trim() !== "" && text.trim() !== row.label) row.renameAccepted(text.trim());
                    else row.renameCanceled();
                }
            }
        }
        Label {
            visible: row.detail !== "" && !row.renaming
            text: row.detail
            color: ui.muted
            font.family: ui.uiFont
            font.pixelSize: ui.caption
            font.features: ui.tabularNumbers !== undefined ? ui.tabularNumbers : ({})
            textFormat: Text.PlainText
            elide: Text.ElideLeft
            Layout.maximumWidth: row.width * 0.4
        }
    }

    onRenamingChanged: {
        if (!renaming) return;
        renameField.done = false;
        renameField.text = renameText;
        renameField.forceActiveFocus();
        renameField.selectAll();
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: !row.renaming
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: function(event) { row.pressedAt(event.x, event.y); }
        onClicked: function(event) {
            if (event.button === Qt.RightButton) row.contextRequested(event.x, event.y);
            else if (row.expandable) row.toggled();
            else if (row.multiSelectable && (event.modifiers & Qt.ControlModifier)) row.toggleSelection();
            else row.clicked();
        }
    }
    signal pressedAt(real x, real y)
    signal contextRequested(real x, real y)
}
