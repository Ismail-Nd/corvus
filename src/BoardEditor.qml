import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import Corvus.Editor 1.0

// The drawing board, over the note it belongs to. Everything drawn saves
// itself into the board's own file. At rest there is a short tool bar and
// undo; what can be done to a thing shows by the thing, once it is picked.
Rectangle {
    id: editor
    objectName: "boardEditor"
    required property var ui
    required property var host
    property var pane: null
    property alias path: board.path
    signal closed()
    color: ui.page

    function focusBoard() { if (!words.visible) board.forceActiveFocus() }
    function close() {
        words.commit()
        if (board.save()) closed()
    }

    // Nothing under the board gets a click or a scroll meant for it.
    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

    BoardItem {
        id: board
        objectName: "boardCanvas"
        anchors.fill: parent
        editable: true
        focus: true
        accent: editor.ui.accent
        fontFamily: editor.ui.uiFont
        inks: editor.ui.boardInks
        paper: editor.ui.page
        onCloseRequested: editor.close()
        onSaveFailed: editor.host.showToast(qsTr("Could not save the board."))
        onViewChanged: words.commit()
        onTextRequested: (area, text, pixelSize, centered, ink) => words.start(area, text, pixelSize, centered, ink)
        onNoteRequested: name => { if (editor.pane && save()) editor.pane.openWikiLink(name) }
        onHelpRequested: keys.open()
        onInsertRequested: what => what === "note" ? editor.chooseNote() : editor.choosePicture()
        onMenuRequested: view => { words.commit(); (selected > 0 ? itemMenu : boardMenu).popup(board, view.x, view.y) }
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Drawing board")
        Accessible.description: qsTr("Tab goes through what is on it, F6 to the tools, question mark lists the keys.")
        Accessible.focusable: true
        Accessible.focused: activeFocus
        onSelectionChanged: if (activeFocus && !busy) Accessible.announce(describe())
        onToolChanged: if (activeFocus && tool !== "select") Accessible.announce(editor.toolNames[tool])
        onActiveFocusChanged: if (activeFocus) Accessible.announce(summary())
        onBarRequested: (options.visible ? options : toolBar).enter()
        PinchHandler {
            target: null
            onScaleChanged: delta => board.zoomAt(delta, centroid.position)
        }
    }
    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: drop => {
            editor.commitWords()
            if (board.addPictures(drop.urls, Qt.point(drop.x, drop.y))) drop.accept(Qt.CopyAction)
            else editor.host.showToast(qsTr("Only pictures can be dropped on a board."))
        }
    }
    TextEdit {
        id: words
        objectName: "boardText"
        property rect area
        property bool centered: false
        visible: false
        x: area.x
        y: centered ? area.y + (area.height - height) / 2 : area.y
        width: centered ? area.width : Math.max(editor.ui.s(24), contentWidth + 2)
        property int ink: 0
        color: editor.ui.boardInks[ink]
        selectionColor: editor.ui.selection
        selectedTextColor: editor.ui.selectionText
        horizontalAlignment: centered ? TextEdit.AlignHCenter : TextEdit.AlignLeft
        wrapMode: centered ? TextEdit.Wrap : TextEdit.NoWrap
        font.family: editor.ui.uiFont
        textFormat: TextEdit.PlainText
        selectByMouse: true
        function start(where, was, size, middle, hue) {
            ink = hue
            area = where
            centered = middle
            font.pixelSize = Math.max(1, Math.round(size))
            text = was
            visible = true
            forceActiveFocus()
            selectAll()
        }
        function commit() {
            if (!visible) return
            visible = false
            board.commitText(text)
        }
        onActiveFocusChanged: if (!activeFocus) commit()
        Keys.onPressed: event => {
            const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter
            if (event.key !== Qt.Key_Escape && (!enter || event.modifiers & Qt.ShiftModifier)) return
            event.accepted = true
            commit()
            board.forceActiveFocus()
        }
        Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Escape
    }

    Text {
        anchors.centerIn: parent
        visible: board.status !== "" && !words.visible
        horizontalAlignment: Text.AlignHCenter
        text: board.status === "empty" ? qsTr("Double-click to write, pick a tool to draw,\nor paste a picture.")
            : board.status === "missing" ? qsTr("Board not found") : qsTr("This board can't be read, so it is left as it is.")
        color: editor.ui.muted
        font.family: editor.ui.uiFont
        font.pixelSize: editor.ui.body
        lineHeight: 1.4
    }

    // Narrow panes get narrower buttons, so nothing falls off the end.
    readonly property int toolSize: Math.min(ui.dockButton, Math.floor((width - done.width - ui.s(44)) / 8))
    readonly property int optionSize: Math.min(ui.ic(32), Math.floor((width - ui.s(84)) / 10))
    component Tool: OutlineIconButton {
        iconColor: editor.ui.text
        iconSize: editor.ui.dockIcon
        radius: width / 2
        fillScale: editor.ui.light ? 0.7 : 1
        implicitWidth: editor.toolSize
        implicitHeight: implicitWidth
    }
    // A button on the bar by the selection, a size smaller.
    component Option: Tool {
        iconSize: editor.ui.iconSize
        implicitWidth: editor.optionSize
    }
    component Rule: Rectangle {
        Layout.leftMargin: editor.ui.gap4
        Layout.rightMargin: editor.ui.gap4
        implicitWidth: 1
        implicitHeight: editor.ui.s(16)
        color: editor.ui.outline
    }
    component Bar: Island {
        id: bar
        ui: editor.ui
        shadow: ui.shadowDock
        radius: height / 2
        color: ui.floating
        height: ui.dockHeight
        // The bar's buttons, in the order they show.
        property Item strip
        Accessible.role: Accessible.ToolBar
        function buttons() { return Array.from(strip.children).filter(b => b.visible && b.enabled && b.click && b.width > 0) }
        function enter() { const first = buttons()[0]; if (first) first.forceActiveFocus(Qt.TabFocusReason) }
        function step(by) {
            const all = buttons(), at = all.findIndex(b => b.activeFocus)
            if (all.length > 0) all[(at + by + all.length) % all.length].forceActiveFocus(Qt.TabFocusReason)
        }
        Keys.onPressed: event => {
            const forward = event.key === Qt.Key_Right || event.key === Qt.Key_Tab
            if (forward || event.key === Qt.Key_Left || event.key === Qt.Key_Backtab) step(forward ? 1 : -1)
            else if (event.key === Qt.Key_F6) editor.leave(bar)
            else if (event.key === Qt.Key_Escape) board.forceActiveFocus()
            else return
            event.accepted = true
        }
        Keys.onShortcutOverride: event => event.accepted = [Qt.Key_Escape, Qt.Key_F6].includes(event.key)
        // The gaps between buttons are the bar's, not the board's.
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
    }
    // A few choices that drop from a button. The board keeps the keyboard.
    component Choices: Popup {
        padding: editor.ui.gap6
        margins: editor.ui.gap8
        // Opened from the keyboard, it takes the keyboard and hands it back.
        property bool keyed: false
        focus: keyed
        // Its button going away takes it along, or it would come back with it.
        readonly property bool anchored: !!parent && parent.visible
        onAnchoredChanged: if (!anchored) close()
        onAboutToShow: keyed = parent.visualFocus
        onOpened: if (keyed) contentItem.children[0].forceActiveFocus(Qt.TabFocusReason)
        onClosed: if (keyed) { if (parent.visible) parent.forceActiveFocus(Qt.TabFocusReason); else board.forceActiveFocus() }
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        x: parent ? Math.round((parent.width - width) / 2) : 0
        y: parent ? parent.height + editor.ui.gap12 : 0
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: editor.ui.ms(100) } }
        exit: Transition {}
        background: Island { ui: editor.ui; color: ui.floating; shadow: ui.shadowDock; radius: ui.islandRadius }
    }

    readonly property var toolKinds: ({ pen: "pen", marker: "pen", rect: "shape", ellipse: "shape", diamond: "shape",
                                        arrow: "line", line: "line", note: "note", text: "text" })
    readonly property bool choosing: board.tool === "select"
    readonly property string kind: choosing ? board.picked.kind : toolKinds[board.tool] || ""
    readonly property var toolNames: ({ pen: qsTr("Pen"), marker: qsTr("Highlighter"), rect: qsTr("Box"), ellipse: qsTr("Circle"),
        diamond: qsTr("Diamond"), arrow: qsTr("Arrow"), line: qsTr("Line"), note: qsTr("Sticky note"), text: qsTr("Text"), eraser: qsTr("Eraser") })
    // F6 goes on to the next bar, and from the last one back to the board.
    function leave(bar) {
        const bars = [options, toolBar, history].filter(b => b.visible)
        const next = bars[bars.indexOf(bar) + 1]
        if (next) next.enter(); else board.forceActiveFocus()
    }
    // The shape, line or pen each of those tools last was.
    property string shapeTool: "rect"
    property string lineTool: "arrow"
    property string penTool: "pen"
    Connections {
        target: board
        function onToolChanged() {
            const kind = editor.toolKinds[board.tool]
            if (kind === "shape") editor.shapeTool = board.tool
            else if (kind === "line") editor.lineTool = board.tool
            else if (kind === "pen") editor.penTool = board.tool
        }
    }
    function commitWords() { words.commit(); board.forceActiveFocus() }
    function pick(tool) { commitWords(); board.tool = tool }
    // Sticky notes and the highlighter are yellow until another colour is picked.
    readonly property int shownInk: !choosing && board.ink === 0 && (board.tool === "note" || board.tool === "marker") ? 2 : board.ink
    function setKind(type) { if (choosing) board.setKind(type); else board.tool = type }
    function choosePicture() { commitWords(); pictureDialog.open() }
    function chooseNote() { commitWords(); notePicker.open() }

    Bar {
        id: toolBar
        objectName: "boardTools"
        strip: tools
        Accessible.name: qsTr("Tools")
        readonly property bool roomy: editor.width > width + 2 * (done.width + editor.ui.gap24)
        x: roomy ? Math.round((editor.width - width) / 2) : editor.ui.gap8
        y: editor.ui.gap12
        width: tools.width + editor.ui.gap12
        Row {
            id: tools
            anchors.centerIn: parent
            Repeater {
                model: [
                    { kind: "select", id: "select", icon: "cursor", name: qsTr("Select"), key: "V" },
                    { kind: "pen", id: editor.penTool, icon: editor.penTool, name: editor.penTool === "pen" ? qsTr("Pen") : qsTr("Highlighter"), key: editor.penTool === "pen" ? "P" : "H" },
                    { kind: "shape", id: editor.shapeTool, icon: "shape-" + editor.shapeTool, name: qsTr("Shapes"), key: "R, C, D" },
                    { kind: "line", id: editor.lineTool, icon: "shape-" + editor.lineTool, name: qsTr("Arrows and lines"), key: "A, L" },
                    { kind: "text", id: "text", icon: "shape-text", name: qsTr("Text"), key: "T" },
                    { kind: "note", id: "note", icon: "sticky", name: qsTr("Sticky note"), key: "S" },
                    { kind: "eraser", id: "eraser", icon: "eraser", name: qsTr("Eraser"), key: "E" }
                ]
                delegate: Tool {
                    required property var modelData
                    objectName: "boardTool-" + modelData.kind
                    iconName: modelData.icon
                    tooltip: qsTr("%1 (%2)").arg(modelData.name).arg(modelData.key)
                    checkedLook: board.tool === modelData.id
                    onClicked: editor.pick(modelData.id)
                    // Twice keeps the tool for the next one too.
                    onDoubleClicked: if (modelData.kind !== "select") board.keepTool = true
                    Rectangle {
                        visible: parent.checkedLook && board.keepTool
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: editor.ui.gap2
                        width: editor.ui.gap4
                        height: width
                        radius: width / 2
                        color: editor.ui.accent
                    }
                }
            }
            Tool {
                objectName: "boardInsert"
                iconName: "plus"
                tooltip: qsTr("Insert a picture or a note")
                checkedLook: insertMenu.visible
                onClicked: { editor.commitWords(); insertMenu.popup(this, 0, height + editor.ui.gap12) }
            }
        }
    }

    Bar {
        id: done
        anchors.right: parent.right
        anchors.rightMargin: editor.ui.gap12
        y: editor.ui.gap12
        width: doneText.implicitWidth + editor.ui.gap24 * 1.5
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Done")
        Accessible.onPressAction: editor.close()
        color: doneArea.containsMouse ? Qt.lighter(ui.accent, 1.08) : ui.accent
        Text {
            id: doneText
            anchors.centerIn: parent
            text: qsTr("Done")
            color: editor.ui.accentForeground
            font.family: editor.ui.uiFont
            font.pixelSize: editor.ui.body
            font.weight: Font.DemiBold
        }
        MouseArea {
            id: doneArea
            objectName: "boardDone"
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: editor.close()
        }
    }

    // What can be done to the selection, by the selection; or, with a tool
    // in hand, how it will draw, under the tools.
    Bar {
        id: options
        objectName: "boardOptions"
        strip: row
        Accessible.name: qsTr("Style")
        readonly property var at: board.picked
        // Room for the dots around a shape; nothing else has any.
        readonly property real clear: editor.ui.s(["shape", "note", "image", "link"].includes(editor.kind) ? 34 : 16)
        readonly property real roof: toolBar.y + toolBar.height + editor.ui.gap8
        readonly property real above: at.y - clear - height
        readonly property real below: at.y + at.height + clear
        visible: editor.kind !== "" && !board.busy && !words.visible
        height: editor.optionSize + editor.ui.s(10)
        width: row.implicitWidth + editor.ui.gap12
        x: Math.round(Math.max(editor.ui.gap8, Math.min(editor.width - width - editor.ui.gap8,
            editor.choosing ? at.x + at.width / 2 - width / 2 : toolBar.x + (toolBar.width - width) / 2)))
        y: Math.round(!editor.choosing ? roof : above >= roof ? above
            : Math.max(roof, Math.min(below, history.y - height - editor.ui.gap8)))
        RowLayout {
            id: row
            anchors.centerIn: parent
            spacing: editor.ui.gap2
            Repeater {
                model: board.picked.locked && editor.choosing ? []
                    : editor.kind === "shape" || (editor.kind === "note" && editor.choosing) ? [["rect", "shape-rect", qsTr("Box")], ["ellipse", "shape-ellipse", qsTr("Circle")], ["diamond", "shape-diamond", qsTr("Diamond")]].concat(editor.choosing ? [["note", "sticky", qsTr("Sticky note")]] : [])
                    : editor.kind === "line" ? [["arrow", "shape-arrow", qsTr("Arrow")], ["line", "shape-line", qsTr("Line")]]
                    : editor.kind === "pen" ? [["pen", "pen", qsTr("Pen")], ["marker", "marker", qsTr("Highlighter")]] : []
                delegate: Option {
                    required property var modelData
                    objectName: "boardKind-" + modelData[0]
                    iconName: modelData[1]
                    tooltip: modelData[2]
                    checkedLook: (editor.choosing ? board.picked.type : board.tool) === modelData[0]
                    onClicked: editor.setKind(modelData[0])
                }
            }
            Rule { visible: !(editor.choosing && board.picked.locked) && ["shape", "line", "pen"].includes(editor.kind) || (editor.kind === "note" && editor.choosing && !board.picked.locked) }
            Option {
                iconName: "file"
                tooltip: qsTr("Open the note")
                visible: editor.kind === "link"
                onClicked: board.editText()
            }
            Option {
                objectName: "boardColour"
                tooltip: qsTr("Colour")
                visible: editor.kind !== "image" && !board.picked.locked
                checkedLook: colours.visible
                onClicked: colours.visible ? colours.close() : colours.open()
                Rectangle {
                    anchors.centerIn: parent
                    width: editor.ui.iconSize
                    height: width
                    radius: width / 2
                    color: editor.ui.boardInks[editor.shownInk]
                }
                Choices {
                    id: colours
                    objectName: "boardColours"
                    Row {
                        Repeater {
                            model: [qsTr("Ink"), qsTr("Red"), qsTr("Yellow"), qsTr("Green"), qsTr("Blue"), qsTr("Purple")]
                            delegate: Option {
                                id: dot
                                required property string modelData
                                required property int index
                                objectName: "boardInk-" + index
                                tooltip: modelData
                                onClicked: { board.ink = index; colours.close() }
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: editor.ui.ic(26)
                                    height: width
                                    radius: width / 2
                                    color: "transparent"
                                    border.width: 1.5
                                    border.color: editor.shownInk === dot.index ? editor.ui.text : "transparent"
                                }
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: editor.ui.ic(18)
                                    height: width
                                    radius: width / 2
                                    color: editor.ui.boardInks[dot.index]
                                }
                            }
                        }
                    }
                }
            }
            Option {
                objectName: "boardStroke"
                tooltip: qsTr("Line style")
                visible: ["shape", "line", "pen"].includes(editor.kind) && !board.picked.locked
                iconName: "line-dash"
                checkedLook: stroke.visible
                onClicked: stroke.visible ? stroke.close() : stroke.open()
                Choices {
                    id: stroke
                    Row {
                        Repeater {
                            model: [qsTr("Thin"), qsTr("Medium"), qsTr("Thick")]
                            delegate: Option {
                                required property string modelData
                                required property int index
                                objectName: "boardWeight-" + index
                                tooltip: modelData
                                checkedLook: board.weight === index
                                onClicked: board.weight = index
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: editor.ui.ic(18)
                                    height: [1.5, 3, 5][parent.index]
                                    radius: height / 2
                                    color: editor.ui.text
                                }
                            }
                        }
                        Option {
                            objectName: "boardDashed"
                            visible: editor.kind !== "pen"
                            iconName: "line-dash"
                            tooltip: qsTr("Dashed")
                            checkedLook: board.dashed
                            onClicked: board.dashed = !board.dashed
                        }
                    }
                }
            }
            Option {
                iconName: "shape-fill"
                tooltip: qsTr("Fill shapes")
                visible: editor.kind === "shape" && !board.picked.locked
                checkedLook: board.filled
                onClicked: board.filled = !board.filled
            }
            Option {
                objectName: "boardRoute"
                visible: editor.kind === "line" && !board.picked.locked
                iconName: ["shape-line", "route-elbow", "route-curve"][board.bend]
                tooltip: qsTr("Route")
                checkedLook: routes.visible
                onClicked: routes.visible ? routes.close() : routes.open()
                Choices {
                    id: routes
                    Row {
                        Repeater {
                            model: [["shape-line", qsTr("Straight")], ["route-elbow", qsTr("Elbow")], ["route-curve", qsTr("Curved")]]
                            delegate: Option {
                                required property var modelData
                                required property int index
                                objectName: "boardRoute-" + index
                                iconName: modelData[0]
                                tooltip: modelData[1]
                                checkedLook: board.bend === index
                                onClicked: { board.bend = index; routes.close() }
                            }
                        }
                    }
                }
            }
            Option {
                iconName: "shape-text"
                tooltip: qsTr("Label (Enter)")
                visible: editor.kind === "line" && editor.choosing && !board.picked.locked
                onClicked: board.editText()
            }
            Option {
                objectName: "boardSize"
                iconName: "text-size"
                tooltip: qsTr("Text size")
                visible: (editor.kind === "text" || (editor.choosing && ["shape", "note"].includes(editor.kind))) && !board.picked.locked
                checkedLook: sizes.visible
                onClicked: sizes.visible ? sizes.close() : sizes.open()
                Choices {
                    id: sizes
                    Row {
                        Repeater {
                            model: [qsTr("Small"), qsTr("Medium"), qsTr("Large")]
                            delegate: Option {
                                required property string modelData
                                required property int index
                                objectName: "boardSize-" + index
                                tooltip: modelData
                                checkedLook: board.wordSize === index
                                onClicked: { board.wordSize = index; sizes.close() }
                                Text {
                                    anchors.centerIn: parent
                                    text: "A"
                                    color: editor.ui.text
                                    font.family: editor.ui.uiFont
                                    font.pixelSize: editor.ui.s([11, 14, 18][parent.index])
                                }
                            }
                        }
                    }
                }
            }
            Option {
                objectName: "boardGroup"
                visible: editor.kind === "many"
                iconName: "group"
                tooltip: board.picked.grouped ? qsTr("Ungroup (Ctrl+G)") : qsTr("Group (Ctrl+G)")
                checkedLook: board.picked.grouped === true
                onClicked: board.toggleGroup()
            }
            Option {
                objectName: "boardAlign"
                visible: editor.kind === "many" && !board.picked.grouped
                iconName: "align-left"
                tooltip: qsTr("Line up")
                checkedLook: aligns.visible
                onClicked: aligns.visible ? aligns.close() : aligns.open()
                Choices {
                    id: aligns
                    Grid {
                        columns: 4
                        Repeater {
                            model: [["left", qsTr("Left edges")], ["center", qsTr("Centres, side to side")], ["right", qsTr("Right edges")], ["across", qsTr("Even gaps across")],
                                    ["top", qsTr("Top edges")], ["middle", qsTr("Middles, up and down")], ["bottom", qsTr("Bottom edges")], ["down", qsTr("Even gaps down")]]
                            delegate: Option {
                                required property var modelData
                                objectName: "boardAlign-" + modelData[0]
                                iconName: modelData[0] === "across" || modelData[0] === "down" ? "spread-" + modelData[0] : "align-" + modelData[0]
                                tooltip: modelData[1]
                                enabled: iconName.startsWith("align") || board.picked.count > 2
                                onClicked: board.align(modelData[0])
                            }
                        }
                    }
                }
            }
            Option {
                visible: editor.choosing && (board.picked.locked || editor.kind === "image")
                iconName: "lock"
                tooltip: board.picked.locked ? qsTr("Unlock (Ctrl+L)") : qsTr("Lock in place (Ctrl+L)")
                checkedLook: board.picked.locked
                onClicked: board.toggleLock()
            }
            Rule { visible: editor.choosing }
            Option {
                objectName: "boardMore"
                visible: editor.choosing
                iconName: "more"
                tooltip: qsTr("More")
                checkedLook: itemMenu.visible
                onClicked: itemMenu.popup(this, 0, height + editor.ui.gap12)
            }
            Option {
                visible: editor.choosing && !board.picked.locked
                iconName: "trash"
                tooltip: qsTr("Delete (Del)")
                onClicked: board.removeSelection()
            }
        }
    }

    Bar {
        id: history
        objectName: "boardHistory"
        strip: past
        Accessible.name: qsTr("History and zoom")
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: editor.ui.gap12
        height: editor.optionSize + editor.ui.s(10)
        width: past.implicitWidth + editor.ui.gap12
        RowLayout {
            id: past
            anchors.centerIn: parent
            spacing: 0
            Option { iconName: "undo"; tooltip: qsTr("Undo (Ctrl+Z)"); enabled: board.canUndo; onClicked: { editor.commitWords(); board.undo() } }
            Option { iconName: "redo"; tooltip: qsTr("Redo (Ctrl+Shift+Z)"); enabled: board.canRedo; onClicked: { editor.commitWords(); board.redo() } }
            AbstractButton {
                id: zoomLabel
                implicitWidth: editor.ui.s(52)
                implicitHeight: editor.ui.s(28)
                focusPolicy: Qt.TabFocus
                Keys.onReturnPressed: click()
                background: Rectangle { color: "transparent"; radius: height / 2; border.width: zoomLabel.visualFocus ? 2 : 0; border.color: editor.ui.text }
                Accessible.name: qsTr("Fit the drawing (Ctrl+0)")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Fit the drawing (Ctrl+0)")
                ToolTip.delay: 450
                onClicked: { editor.commitWords(); board.fit() }
                contentItem: Text {
                    text: Math.round(board.zoom * 100) + "%"
                    color: zoomLabel.hovered ? editor.ui.text : editor.ui.muted
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.family: editor.ui.uiFont
                    font.pixelSize: editor.ui.small
                    font.features: editor.ui.tabularNumbers
                }
            }
            Option {
                iconName: "more"
                tooltip: qsTr("Board menu")
                checkedLook: boardMenu.visible
                onClicked: { editor.commitWords(); boardMenu.popup(this, 0, -boardMenu.height - editor.ui.gap12) }
            }
        }
    }

    component BoardMenu: IslandMenu { ui: editor.ui; onClosed: if (!words.visible && !keys.visible && !notePicker.visible) board.forceActiveFocus() }
    BoardMenu {
        id: insertMenu
        objectName: "boardInsertMenu"
        IslandMenuItem { text: qsTr("Picture…"); iconName: "image"; shortcut: "I"; onTriggered: editor.choosePicture() }
        IslandMenuItem { text: qsTr("Link to a note…"); iconName: "file"; shortcut: "N"; onTriggered: editor.chooseNote() }
    }
    BoardMenu {
        id: itemMenu
        objectName: "boardItemMenu"
        minimumWidth: editor.ui.s(250)
        readonly property bool free: !board.picked.locked
        IslandMenuItem { text: qsTr("Copy"); iconName: "copy"; shortcut: "Ctrl+C"; onTriggered: board.copy() }
        IslandMenuItem { text: qsTr("Duplicate"); iconName: "file-plus"; shortcut: "Ctrl+D"; onTriggered: board.duplicate() }
        IslandMenuItem { text: qsTr("Copy as image"); iconName: "image"; shortcut: "Ctrl+Shift+C"; onTriggered: board.copyImage() }
        IslandMenuSeparator { ui: editor.ui }
        IslandMenuItem { text: qsTr("Bring to front"); shortcut: "]"; enabled: itemMenu.free; onTriggered: board.arrange(true) }
        IslandMenuItem { text: qsTr("Send to back"); shortcut: "["; enabled: itemMenu.free; onTriggered: board.arrange(false) }
        IslandMenuItem { text: board.picked.grouped ? qsTr("Ungroup") : qsTr("Group"); shortcut: "Ctrl+G"; visible: board.selected > 1; onTriggered: board.toggleGroup() }
        IslandMenuItem { text: itemMenu.free ? qsTr("Lock in place") : qsTr("Unlock"); iconName: "lock"; shortcut: "Ctrl+L"; onTriggered: board.toggleLock() }
        IslandMenuItem { text: qsTr("Zoom to selection"); shortcut: "Ctrl+2"; onTriggered: board.zoomToSelection() }
        IslandMenuSeparator { ui: editor.ui }
        IslandMenuItem { text: qsTr("Delete"); iconName: "trash"; shortcut: "Del"; danger: true; enabled: itemMenu.free; onTriggered: board.removeSelection() }
    }
    BoardMenu {
        id: boardMenu
        objectName: "boardMenu"
        minimumWidth: editor.ui.s(264)
        IslandMenuItem { text: qsTr("Paste"); iconName: "callout-clipboard"; shortcut: "Ctrl+V"; onTriggered: board.paste() }
        IslandMenuItem { text: qsTr("Select all"); shortcut: "Ctrl+A"; enabled: board.status === ""; onTriggered: board.selectAll() }
        IslandMenuItem { text: qsTr("Copy board as image"); iconName: "image"; shortcut: "Ctrl+Shift+C"; enabled: board.status === ""; onTriggered: board.copyImage(true) }
        IslandMenuSeparator { ui: editor.ui }
        IslandMenuItem { text: qsTr("Zoom in"); iconName: "zoom-in"; shortcut: "Ctrl++"; onTriggered: board.zoomBy(1.2) }
        IslandMenuItem { text: qsTr("Zoom out"); iconName: "zoom-out"; shortcut: "Ctrl+-"; onTriggered: board.zoomBy(1 / 1.2) }
        IslandMenuItem { text: qsTr("Fit the drawing"); shortcut: "Ctrl+0"; onTriggered: board.fit() }
        IslandMenuSeparator { ui: editor.ui }
        IslandMenuItem { text: qsTr("Board shortcuts"); iconName: "keyboard"; shortcut: "?"; onTriggered: keys.open() }
    }

    Dialogs.FileDialog {
        id: pictureDialog
        title: qsTr("Choose a picture")
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.bmp *.avif)")]
        onAccepted: {
            if (!board.addPictures([selectedFile], Qt.point(board.width / 2, board.height / 2))) editor.host.showToast(qsTr("Could not read that picture."))
            board.forceActiveFocus()
        }
        onRejected: board.forceActiveFocus()
    }

    component Sheet: Popup {
        parent: editor
        anchors.centerIn: parent
        padding: editor.ui.gap16
        focus: true
        modal: true
        dim: false
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onClosed: if (!words.visible) board.forceActiveFocus()
        background: Island { ui: editor.ui; color: ui.floating; shadow: ui.shadowDock; radius: ui.islandRadius }
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: editor.ui.exitDuration } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: editor.ui.ms(100) } }
    }
    // Pick a note to put on the board.
    Sheet {
        id: notePicker
        objectName: "boardNotePicker"
        readonly property var library: editor.pane ? editor.pane.library : null
        width: Math.min(editor.ui.s(360), editor.width - editor.ui.gap24)
        padding: editor.ui.gap8
        onOpened: { find.text = ""; if (library) library.quickQuery = ""; list.currentIndex = 0; find.forceActiveFocus() }
        function choose(row) {
            if (!row || !row.path) return
            const name = typeof vault !== "undefined" ? vault.linkTextFor(row.path, library.currentPath) : row.title
            close()
            board.addNote(name || row.title)
        }
        contentItem: Column {
            spacing: editor.ui.gap6
            TextField {
                id: find
                objectName: "boardNoteSearch"
                width: parent.width
                height: editor.ui.s(32)
                Accessible.name: qsTr("Find a note")
                color: editor.ui.text
                font.family: editor.ui.uiFont
                font.pixelSize: editor.ui.body
                leftPadding: editor.ui.gap8
                topPadding: 0
                bottomPadding: 0
                verticalAlignment: TextInput.AlignVCenter
                background: Rectangle {
                    radius: editor.ui.s(7)
                    color: editor.ui.rest
                    Text {
                        x: editor.ui.gap8
                        anchors.verticalCenter: parent.verticalCenter
                        visible: find.text === ""
                        text: qsTr("Find a note")
                        color: editor.ui.muted
                        font: find.font
                    }
                }
                onTextEdited: { if (notePicker.library) notePicker.library.quickQuery = text.trim(); list.currentIndex = 0 }
                Keys.onDownPressed: list.incrementCurrentIndex()
                Keys.onUpPressed: list.decrementCurrentIndex()
                onAccepted: if (notePicker.library) notePicker.choose(notePicker.library.quickResults.get(list.currentIndex))
            }
            ListView {
                id: list
                width: parent.width
                height: Math.min(count, 7) * editor.ui.s(30)
                clip: true
                model: notePicker.library ? notePicker.library.quickResults : null
                delegate: IslandMenuItem {
                    required property int index
                    readonly property var row: notePicker.library.quickResults.get(index)
                    ui: editor.ui
                    width: ListView.view.width
                    text: row.title || ""
                    iconName: "file"
                    highlighted: list.currentIndex === index
                    onHoveredChanged: if (hovered) list.currentIndex = index
                    onClicked: notePicker.choose(row)
                }
            }
            Text {
                visible: list.count === 0
                leftPadding: editor.ui.gap8
                bottomPadding: editor.ui.gap4
                text: qsTr("No notes found")
                color: editor.ui.muted
                font.family: editor.ui.uiFont
                font.pixelSize: editor.ui.body
            }
        }
    }
    Sheet {
        id: keys
        objectName: "boardKeys"
        width: Math.min(editor.ui.s(560), editor.width - editor.ui.gap24)
        height: Math.min(implicitHeight, editor.height - editor.ui.gap24)
        contentItem: Flickable {
            clip: true
            implicitHeight: sheet.implicitHeight
            contentHeight: sheet.implicitHeight
            Grid {
                id: sheet
                readonly property bool wide: parent.width > editor.ui.s(420)
                width: parent.width
                columns: wide ? 2 : 1
                columnSpacing: editor.ui.gap24
                rowSpacing: editor.ui.gap8
                Repeater {
                    model: [
                        [qsTr("Select, pen, highlighter"), "V, P, H"], [qsTr("Write in a shape or on a line"), "Enter"],
                        [qsTr("Box, circle, diamond"), "R, C, D"], [qsTr("Add a connected shape"), "Ctrl+" + qsTr("arrow")],
                        [qsTr("Arrow, line"), "A, L"], [qsTr("Copy while dragging"), "Alt"],
                        [qsTr("Text, sticky note, eraser"), "T, S, E"], [qsTr("Straight or square"), "Shift"],
                        [qsTr("Keep a tool"), qsTr("Double-click it")], [qsTr("Drag without lining up"), "Ctrl"],
                        [qsTr("Move around"), qsTr("Scroll, Space+drag")], [qsTr("Front, back"), "], ["],
                        [qsTr("Zoom"), qsTr("Ctrl+scroll")], [qsTr("Group, lock"), "Ctrl+G, Ctrl+L"],
                        [qsTr("Fit, 100%, selection"), "Ctrl+0, 1, 2"], [qsTr("Copy as image"), "Ctrl+Shift+C"],
                        [qsTr("Insert a picture, a note"), "I, N"],
                        [qsTr("Next, previous item"), "Tab, Shift+Tab"], [qsTr("Put the tool's shape down"), "Enter"],
                        [qsTr("Move, resize"), qsTr("Arrows, Alt+arrows")], [qsTr("Go to the bars, menu"), "F6, Shift+F10"]
                    ]
                    delegate: RowLayout {
                        required property var modelData
                        width: (sheet.width - (sheet.columns - 1) * sheet.columnSpacing) / sheet.columns
                        spacing: editor.ui.gap8
                        Text {
                            Layout.fillWidth: true
                            text: parent.modelData[0]
                            elide: Text.ElideRight
                            color: editor.ui.text
                            font.family: editor.ui.uiFont
                            font.pixelSize: editor.ui.small
                        }
                        Text {
                            text: parent.modelData[1]
                            color: editor.ui.muted
                            font.family: editor.ui.uiFont
                            font.pixelSize: editor.ui.small
                        }
                    }
                }
            }
        }
    }
}
