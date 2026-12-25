pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Corvus.Editor 1.0

Item {
    id: coverBand
    objectName: compact ? "previewCover" : editable ? "noteCover" : "readCover"
    required property var pane
    required property var cover
    required property string title
    property bool editable: false
    signal renamed(string name)
    readonly property bool titling: titleField.activeFocus
    property bool compact: false
    readonly property var ui: pane.ui
    readonly property var host: pane.hostWindow
    readonly property int hue: ui.appearance ? ui.appearance.hue : 210
    readonly property string root: pane.library ? pane.library.rootPath : ""
    readonly property bool repositioning: move.checked
    property real offset: .5
    readonly property var shown: repositioning ? Object.assign({}, cover, {"cover-y": offset})
                                : picker.item && picker.item.visible ? picker.item.draft : cover
    visible: !!shown.cover
    height: visible ? (compact ? ui.s(84) : pane.scaledSize(180)) : 0
    onCoverChanged: move.checked = false

    function choose() {
        picker.active = true
        picker.item.begin()
    }
    function save(values) {
        const change = Covers.change(pane.coverHeader, values)
        if (change.error) { host.showToast(change.error); return false }
        if (change.replacement !== pane.coverHeader) pane.applyProperty(change)
        return true
    }
    Loader {
        id: picker
        active: false
        sourceComponent: CoverPicker { band: coverBand }
    }
    Image {
        anchors.fill: parent
        sourceSize: Qt.size(Math.max(1, width), Math.max(1, height))
        source: coverBand.visible ? Covers.source(coverBand.shown, coverBand.root, coverBand.ui.accent, coverBand.hue,
                                              coverBand.compact ? coverBand.ui.radiusCard : coverBand.ui.islandRadius) : ""
        retainWhileLoading: true
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: .35; color: "transparent" }
            GradientStop { position: 1; color: "#ae0c0d18" }
        }
    }
    // The title is its own field: click it, type, Enter. The note is renamed.
    Rectangle {
        visible: coverBand.editable && !coverBand.repositioning && titleField.visible
        x: titleField.x - coverBand.ui.gap8
        y: titleField.y - coverBand.ui.gap4
        width: Math.min(titleField.width, Math.max(titleField.contentWidth, coverBand.ui.s(120))) + 2 * coverBand.ui.gap8
        height: titleField.height + 2 * coverBand.ui.gap4
        radius: coverBand.ui.gap8
        color: titleField.activeFocus ? "#73000000" : titleHover.hovered ? "#40000000" : "transparent"
        border.color: titleField.activeFocus ? "#b3ffffff" : "transparent"
    }
    TextInput {
        id: titleField
        objectName: "coverTitleField"
        visible: coverBand.editable && (text !== "" || activeFocus || coverBand.pane.draft && !coverBand.pane.bodyHasTitle)
        enabled: !coverBand.repositioning
        x: Math.max(coverBand.ui.gap16, Math.round((coverBand.width - coverBand.pane.editorWidth)/2))
        width: Math.max(0, coverBand.width - 2*x)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: coverBand.ui.gap12
        z: 1
        clip: true
        selectByMouse: true
        activeFocusOnTab: true
        color: "white"
        selectionColor: coverBand.ui.accent
        selectedTextColor: coverBand.ui.accentForeground
        font.family: coverBand.ui.headingFont
        font.pixelSize: coverBand.pane.scaledSize(32)
        font.weight: Font.DemiBold
        maximumLength: 100
        Accessible.name: qsTr("Note title")
        property bool dropped: false
        function show() { text = Qt.binding(() => coverBand.title); cursorPosition = 0; }
        Component.onCompleted: show()
        onActiveFocusChanged: {
            if (activeFocus) { dropped = false; return; }
            const name = text;
            show();
            if (!dropped && name.trim() !== "" && name !== coverBand.title) coverBand.renamed(name);
        }
        Keys.onReturnPressed: coverBand.pane.focusEditor()
        Keys.onEnterPressed: coverBand.pane.focusEditor()
        Keys.onEscapePressed: { dropped = true; coverBand.pane.focusEditor(); }
        HoverHandler { id: titleHover; cursorShape: Qt.IBeamCursor }
        ToolTip.visible: titleHover.hovered && !activeFocus
        ToolTip.delay: 450
        ToolTip.text: qsTr("Click to rename the note")
        Text {
            visible: !titleField.text
            text: qsTr("Untitled")
            color: "#b3ffffff"
            font: titleField.font
        }
    }
    Text {
        visible: !coverBand.editable
        objectName: "coverTitle"
        x: coverBand.compact ? coverBand.ui.gap12 : Math.max(coverBand.ui.gap16, Math.round((coverBand.width - coverBand.pane.editorWidth)/2))
        width: Math.max(0, coverBand.width - 2*x)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: coverBand.compact ? coverBand.ui.gap8 : coverBand.ui.gap12
        text: coverBand.title
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: "white"
        font.family: coverBand.ui.uiFont
        font.pixelSize: coverBand.compact ? coverBand.ui.s(17) : coverBand.pane.scaledSize(32)
        font.weight: Font.DemiBold
    }
    function place() {
        save({"cover": cover.cover, "cover-y": Math.round(offset * 1000) / 1000})
        move.checked = false
    }
    HoverHandler { id: hover; enabled: coverBand.editable }
    MouseArea {
        anchors.fill: parent
        enabled: coverBand.repositioning
        preventStealing: true
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        property real startY
        property real startPosition
        onPressed: mouse => { startY = mouse.y; startPosition = coverBand.offset }
        onPositionChanged: mouse => {
            if (pressed) coverBand.offset = Math.max(0, Math.min(1, startPosition + (startY - mouse.y) / height))
        }
        onReleased: coverBand.place()
    }
    component Action: AbstractButton {
        id: action
        height: coverBand.ui.pillHeight
        width: implicitContentWidth + coverBand.ui.gap16
        Keys.onReturnPressed: click()
        background: Rectangle {
            radius: height / 2
            color: action.hovered || action.checked ? coverBand.ui.islandFill : coverBand.ui.withAlpha(coverBand.ui.islandFill, .9)
            border.color: action.visualFocus ? coverBand.ui.accent : coverBand.ui.islandBorder
        }
        contentItem: Text {
            text: action.text
            color: coverBand.ui.text
            font.family: coverBand.ui.uiFont
            font.pixelSize: coverBand.ui.small
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }
    Flow {
        width: parent.width - 2 * coverBand.ui.gap12
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: coverBand.ui.gap12
        layoutDirection: Qt.RightToLeft
        spacing: coverBand.ui.gap4
        visible: coverBand.editable
        // Unseen until pointed at or tabbed to.
        opacity: hover.hovered || coverBand.repositioning || remove.activeFocus || move.activeFocus || change.activeFocus ? 1 : 0
        Action {
            visible: !coverBand.repositioning
            id: remove
            objectName: "removeCover"
            text: qsTr("Remove")
            onClicked: coverBand.save({})
        }
        Action {
            id: move
            objectName: "repositionCover"
            checkable: true
            text: checked ? qsTr("Drag to reposition · Cancel") : qsTr("Reposition")
            onCheckedChanged: if (checked) coverBand.offset = coverBand.cover["cover-y"] ?? .5
            Keys.onEscapePressed: checked = false
            // From the keyboard, Up and Down slide the picture and Enter keeps it.
            Accessible.description: qsTr("Up and Down move the picture, Enter keeps it.")
            Keys.onUpPressed: event => { event.accepted = checked; if (checked) coverBand.offset = Math.max(0, coverBand.offset - .05) }
            Keys.onDownPressed: event => { event.accepted = checked; if (checked) coverBand.offset = Math.min(1, coverBand.offset + .05) }
            Keys.onReturnPressed: if (checked) coverBand.place(); else click()
        }
        Action {
            visible: !coverBand.repositioning
            id: change
            objectName: "changeCover"
            text: qsTr("Change cover")
            onClicked: coverBand.choose()
        }
    }
}
