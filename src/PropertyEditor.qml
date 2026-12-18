pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Templates as T

Popup {
    id: propertyPopup
    objectName: "propertyEditor"
    required property var ui
    required property var pane
    required property var writer
    readonly property var index: typeof vault === "undefined" ? null : vault
    property int revision: 0
    readonly property var rows: {
        // The vault supplies registered types. Read values from the open
        // document so undo and unsaved changes are reflected immediately.
        const version = revision;
        const local = writer.rows;
        if (!index || !local.length) return local;
        const typesByKey = new Map();
        for (let i = 0; i < index.properties.count; ++i) {
            const stored = index.properties.get(i);
            if (!stored.inferred) typesByKey.set(stored.key, stored.type);
        }
        return local.map(row => {
            const type = typesByKey.get(row.key) || overrides.get(row.key.toLowerCase()) || row.type;
            return { key: row.key, value: row.value, text: row.text, type: type };
        });
    }
    readonly property var overrides: new Map()
    Connections {
        target: propertyPopup.index ? propertyPopup.index.properties : null
        function onModelReset() { ++propertyPopup.revision; }
    }

    Connections {
        target: propertyPopup.index ? propertyPopup.index.propertyKeys : null
        function onModelReset() { ++propertyPopup.revision; }
    }

    readonly property var types: [
        { id: "text", label: qsTr("Text"), icon: "text-size" },
        { id: "list", label: qsTr("List"), icon: "list" },
        { id: "number", label: qsTr("Number"), icon: "hash" },
        { id: "checkbox", label: qsTr("Checkbox"), icon: "task" },
        { id: "date", label: qsTr("Date"), icon: "calendar" },
        { id: "datetime", label: qsTr("Date & time"), icon: "clock" },
        { id: "tags", label: qsTr("Tags"), icon: "tag" },
        { id: "aliases", label: qsTr("Aliases"), icon: "link" }
    ]
    readonly property string kind: types[Math.max(0, picker.currentIndex)].id
    readonly property bool listing: ["tags", "aliases", "list"].includes(kind)
    readonly property bool dating: kind === "date" || kind === "datetime"
    property string originalKey
    property string originalType
    property string originalHeader
    property string originalValue
    property var items: []
    property string error
    property date month: new Date()
    property int choice: -1
    property bool manualType: false
    readonly property var completions: {
        const version = revision;
        if (!index || !keyField.activeFocus || originalKey !== "") return [];
        const prefix = keyField.text.toLowerCase();
        let matches = [];
        for (let i = 0; i < index.propertyKeys.count && matches.length < 4; ++i) {
            const name = index.propertyKeys.get(i).key;
            if (name.startsWith(prefix) && name !== prefix && !rows.some(r => r.key.toLowerCase() === name))
                matches.push(name);
        }
        return matches;
    }

    parent: Overlay.overlay
    focus: true
    modal: true
    dim: false
    padding: ui.gap12
    margins: ui.gap8
    width: ui.s(280)
    height: Math.min(form.implicitHeight + 2 * padding, parent ? parent.height - 2 * margins : ui.s(480))
    enter: Transition {}
    exit: Transition {}
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onClosed: if (pane.visible) pane.focusEditor()

    function setType(type) {
        picker.currentIndex = Math.max(0, types.findIndex(t => t.id === type));
    }
    function suggestType() {
        if (manualType || originalKey) return;
        const key = keyField.text.trim().toLowerCase();
        let type = index ? index.propertyType(key) : "text";
        if (type === "text") {
            if (key === "goal") type = "number";
            else if (key === "tags" || key === "tag") type = "tags";
            else if (key === "aliases" || key === "alias") type = "aliases";
        }
        setType(type);
    }
    function focusValue() {
        if (kind === "checkbox") check.forceActiveFocus();
        else {
            field.forceActiveFocus();
            field.selectAll();
        }
    }
    function showFor(anchor, key) {
        if (pane.viewMode === "read") return;
        const row = rows.find(r => r.key === key);
        originalHeader = writer.header;
        originalKey = row ? key : "";
        originalType = row ? row.type : "";
        error = "";
        choice = -1;
        manualType = false;
        keyField.text = key;
        if (row) setType(row.type);
        else suggestType();
        items = listing && row && row.text ? (typeof row.value === "string" ? [row.text] : Array.from(row.value)) : [];
        field.text = row && !listing ? row.text : "";
        check.checked = !!row && (row.value === true || row.text === "true");
        originalValue = JSON.stringify(value());
        const date = new Date(field.text.slice(0, 10) + "T00:00:00");
        month = isNaN(date.getTime()) ? new Date() : date;
        const rtl = Qt.application.layoutDirection === Qt.RightToLeft;
        const point = anchor.mapToItem(parent, rtl ? anchor.width - width : 0, anchor.height);
        x = Math.max(margins, Math.min(point.x, parent.width - width - margins));
        y = point.y + ui.gap4;
        open();
        if (key) focusValue();
        else keyField.forceActiveFocus();
        if (y + height > parent.height - margins && point.y - anchor.height - height > margins)
            y = point.y - anchor.height - height - ui.gap4;
    }
    function complete(key) {
        keyField.text = key;
        suggestType();
        focusValue();
    }
    function value() {
        if (kind === "checkbox") return check.checked;
        if (!listing) return field.text;
        const tail = field.text.trim();
        return tail ? items.concat([tail]) : items;
    }
    function commit(remove) {
        const key = remove ? "" : keyField.text.trim();
        if (!remove && !key) {
            error = qsTr("Enter a property name");
            keyField.forceActiveFocus();
            return;
        }
        if (writer.header !== originalHeader || pane.viewMode === "read") {
            error = qsTr("Properties changed. Reopen the editor.");
            return;
        }
        const unchanged = kind === originalType && JSON.stringify(value()) === originalValue;
        if (!remove && key === originalKey && unchanged) { close(); return; }
        const change = writer.change(originalHeader, originalKey, key, unchanged ? "" : kind, value());
        if (change.error) { error = change.error; return; }
        if (!remove && index && pane.library && pane.library.rootPath && (manualType || key !== originalKey)
                && !index.setPropertyType(key, kind)) {
            error = qsTr("Could not save the property type");
            return;
        }
        if (!remove && (manualType || key !== originalKey)) {
            overrides.set(key.toLowerCase(), kind);
            ++revision;
        }
        pane.applyProperty(change);
        close();
    }

    component Field: T.TextField {
        id: input
        height: propertyPopup.ui.fieldHeight
        leftPadding: propertyPopup.ui.gap8
        rightPadding: propertyPopup.ui.gap8
        verticalAlignment: Text.AlignVCenter
        color: propertyPopup.ui.text
        selectionColor: propertyPopup.ui.selection
        selectedTextColor: propertyPopup.ui.selectionText
        placeholderTextColor: propertyPopup.ui.muted
        font.family: propertyPopup.ui.uiFont
        font.pixelSize: propertyPopup.ui.body
        selectByMouse: true
        Text {
            anchors.fill: parent
            leftPadding: input.leftPadding
            rightPadding: input.rightPadding
            text: input.placeholderText
            visible: !input.length && !input.preeditText
            color: input.placeholderTextColor
            font: input.font
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: propertyPopup.ui.radiusSmall
            color: propertyPopup.ui.stripe
            border.color: parent.activeFocus ? propertyPopup.ui.accent : propertyPopup.ui.outline
        }
    }

    component Action: AbstractButton {
        id: action
        property bool caution: false
        property bool selected: false
        property string glyph: ""
        height: propertyPopup.ui.tabHeight
        width: implicitContentWidth + propertyPopup.ui.gap16
        Keys.onReturnPressed: checkable ? propertyPopup.commit(false) : click()
        Keys.onEnterPressed: checkable ? propertyPopup.commit(false) : click()
        ToolTip.visible: glyph !== "" && hovered
        ToolTip.text: text
        background: Rectangle {
            radius: propertyPopup.ui.radiusSmall
            border.color: action.visualFocus ? propertyPopup.ui.accent : "transparent"
            color: action.caution ? propertyPopup.ui.withAlpha(propertyPopup.ui.danger, action.hovered ? 0.22 : 0.14)
                 : action.selected ? propertyPopup.ui.selection : action.hovered ? propertyPopup.ui.hoverStrong : propertyPopup.ui.rest
        }
        contentItem: Item {
            implicitWidth: caption.implicitWidth
            Text {
                id: caption
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width)
                text: action.glyph ? "" : action.text
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: action.caution ? propertyPopup.ui.danger : propertyPopup.ui.text
                font.family: propertyPopup.ui.uiFont
                font.pixelSize: propertyPopup.ui.small
            }
            OutlineIcon {
                anchors.centerIn: parent
                width: propertyPopup.ui.iconSize
                height: width
                name: action.glyph
                color: propertyPopup.ui.text
            }
        }
    }

    background: Item {
        RectangularShadow {
            anchors.fill: parent
            offset.y: propertyPopup.ui.shadowPopover.y
            blur: propertyPopup.ui.shadowPopover.blur
            spread: propertyPopup.ui.shadowPopover.spread
            radius: propertyPopup.ui.radiusCard
            color: Qt.rgba(0, 0, 0, propertyPopup.ui.shadowPopover.opacity)
        }
        Rectangle {
            anchors.fill: parent
            color: propertyPopup.ui.floating
            border.color: propertyPopup.ui.outline
            radius: propertyPopup.ui.radiusCard
        }
    }

    contentItem: Flickable {
        clip: true
        contentHeight: form.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        Column {
            id: form
            width: propertyPopup.availableWidth
            spacing: propertyPopup.ui.gap8
            Field {
                id: keyField
                objectName: "propertyKey"
                width: parent.width
                placeholderText: qsTr("Property name")
                onTextEdited: { propertyPopup.choice = -1; propertyPopup.suggestType(); }
                Keys.onDownPressed: propertyPopup.choice = Math.min(propertyPopup.completions.length - 1, propertyPopup.choice + 1)
                Keys.onUpPressed: propertyPopup.choice = Math.max(-1, propertyPopup.choice - 1)
                Keys.onTabPressed: event => {
                    if (propertyPopup.choice >= 0) propertyPopup.complete(propertyPopup.completions[propertyPopup.choice]);
                    else event.accepted = false;
                }
                onAccepted: {
                    if (propertyPopup.choice >= 0) propertyPopup.complete(propertyPopup.completions[propertyPopup.choice]);
                    else if (propertyPopup.originalKey || field.text) propertyPopup.commit(false);
                    else propertyPopup.focusValue();
                }
            }
            Column {
                width: parent.width
                visible: propertyPopup.completions.length > 0
                spacing: propertyPopup.ui.gap2
                Repeater {
                    model: propertyPopup.completions
                    delegate: Action {
                        required property int index
                        required property string modelData
                        width: form.width
                        text: modelData
                        focusPolicy: Qt.NoFocus
                        selected: propertyPopup.choice === index
                        onClicked: propertyPopup.complete(modelData)
                    }
                }
            }
            T.ComboBox {
                id: picker
                objectName: "propertyType"
                width: parent.width
                height: propertyPopup.ui.fieldHeight
                model: propertyPopup.types
                textRole: "label"
                leftPadding: propertyPopup.ui.gap8
                rightPadding: propertyPopup.ui.gap8
                onActivated: {
                    propertyPopup.manualType = true;
                    if (!propertyPopup.listing && propertyPopup.items.length) {
                        field.text = propertyPopup.items.join(", ");
                        propertyPopup.items = [];
                    }
                    if (propertyPopup.dating && !field.text)
                        field.text = Qt.formatDateTime(new Date(), propertyPopup.kind === "date" ? "yyyy-MM-dd" : "yyyy-MM-ddThh:mm");
                    propertyPopup.focusValue();
                }
                background: Rectangle {
                    radius: propertyPopup.ui.radiusSmall
                    color: propertyPopup.ui.rest
                    border.color: picker.visualFocus ? propertyPopup.ui.accent : propertyPopup.ui.outline
                }
                contentItem: Row {
                    spacing: propertyPopup.ui.gap8
                    OutlineIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        width: propertyPopup.ui.iconSize
                        height: width
                        color: propertyPopup.ui.text
                        name: propertyPopup.types[Math.max(0, picker.currentIndex)].icon
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: picker.displayText
                        font.family: propertyPopup.ui.uiFont
                        font.pixelSize: propertyPopup.ui.small
                        color: propertyPopup.ui.text
                    }
                }
                indicator: OutlineIcon {
                    anchors.right: parent.right
                    anchors.rightMargin: propertyPopup.ui.gap8
                    anchors.verticalCenter: parent.verticalCenter
                    width: propertyPopup.ui.smallIconSize
                    height: width
                    color: propertyPopup.ui.icon
                    name: "chevron-down"
                }
                popup: Popup {
                    y: picker.height + propertyPopup.ui.gap4
                    padding: propertyPopup.ui.gap6
                    margins: propertyPopup.ui.gap8
                    width: picker.width
                    implicitHeight: propertyPopup.types.length * propertyPopup.ui.rowHeight + 2 * padding
                    enter: Transition {}
                    exit: Transition {}
                    background: Rectangle {
                        radius: propertyPopup.ui.radiusCard
                        color: propertyPopup.ui.floating
                        border.color: propertyPopup.ui.outline
                    }
                    contentItem: ListView {
                        clip: true
                        model: picker.delegateModel
                        currentIndex: picker.highlightedIndex
                    }
                }
                delegate: ItemDelegate {
                    id: option
                    padding: 0
                    leftPadding: propertyPopup.ui.gap8
                    required property var modelData
                    required property int index
                    width: picker.width - 2 * propertyPopup.ui.gap6
                    height: propertyPopup.ui.rowHeight
                    highlighted: index === picker.highlightedIndex
                    background: Rectangle {
                        color: option.highlighted || option.hovered ? propertyPopup.ui.selection : "transparent"
                        radius: propertyPopup.ui.radiusSmall
                    }
                    contentItem: Row {
                        spacing: propertyPopup.ui.gap8
                        OutlineIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            width: propertyPopup.ui.iconSize
                            height: width
                            color: propertyPopup.ui.icon
                            name: option.modelData.icon
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: option.modelData.label
                            font.family: propertyPopup.ui.uiFont
                            font.pixelSize: propertyPopup.ui.small
                            color: propertyPopup.ui.text
                        }
                    }
                }
            }
            Flow {
                width: form.width
                spacing: propertyPopup.ui.gap4
                visible: propertyPopup.listing && propertyPopup.items.length > 0
                Repeater {
                    model: propertyPopup.items
                    delegate: Action {
                        required property var modelData
                        required property int index
                        width: Math.min(form.width, implicitContentWidth + propertyPopup.ui.gap16)
                        text: (propertyPopup.kind === "tags" ? "#" : "") + String(modelData).replace(/^#/, "") + " ×"
                        onClicked: propertyPopup.items = propertyPopup.items.filter((item, i) => i !== index)
                    }
                }
            }
            Field {
                id: field
                objectName: "propertyValue"
                visible: propertyPopup.kind !== "checkbox"
                width: form.width
                placeholderText: propertyPopup.kind === "date" ? "YYYY-MM-DD" : propertyPopup.kind === "datetime" ? "YYYY-MM-DDThh:mm"
                               : propertyPopup.listing ? qsTr("Add an item") : qsTr("Value")
                onAccepted: propertyPopup.commit(false)
                onTextEdited: {
                    if (propertyPopup.listing && text.endsWith(",")) {
                        const item = text.slice(0, -1).trim();
                        if (item) propertyPopup.items = propertyPopup.items.concat([item]);
                        text = "";
                    }
                    if (propertyPopup.dating) {
                        const date = new Date(text.slice(0, 10) + "T00:00:00");
                        if (!isNaN(date.getTime())) propertyPopup.month = date;
                    }
                }
                Keys.onPressed: event => {
                    if (event.key !== Qt.Key_Backspace) return;
                    if (propertyPopup.listing && !text && propertyPopup.items.length) {
                        event.accepted = true;
                        text = propertyPopup.items[propertyPopup.items.length - 1];
                        propertyPopup.items = propertyPopup.items.slice(0, -1);
                    } else event.accepted = false;
                }
            }
            Action {
                id: check
                objectName: "propertyCheckbox"
                width: form.width
                visible: propertyPopup.kind === "checkbox"
                checkable: true
                text: checked ? "✓ " + qsTr("Checked") : "□ " + qsTr("Unchecked")
                selected: checked
            }
            Loader {
                active: propertyPopup.dating && propertyPopup.visible
                visible: active
                anchors.horizontalCenter: parent.horizontalCenter
                width: 7 * propertyPopup.ui.rowHeight
                sourceComponent: calendar
            }
            Component {
                id: calendar
                Column {
                    spacing: propertyPopup.ui.gap4
                    Row {
                        Action {
                            width: propertyPopup.ui.tabHeight
                            glyph: "chevron-left"
                            text: qsTr("Previous month")
                            onClicked: propertyPopup.month = new Date(grid.year, grid.month - 1, 1)
                        }
                        Text {
                            width: grid.width - 2 * propertyPopup.ui.tabHeight
                            height: propertyPopup.ui.tabHeight
                            text: Qt.formatDate(propertyPopup.month, "MMMM yyyy")
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: propertyPopup.ui.text
                            font.family: propertyPopup.ui.uiFont
                            font.pixelSize: propertyPopup.ui.small
                        }
                        Action {
                            width: propertyPopup.ui.tabHeight
                            glyph: "chevron-right"
                            text: qsTr("Next month")
                            onClicked: propertyPopup.month = new Date(grid.year, grid.month + 1, 1)
                        }
                    }
                    DayOfWeekRow {
                        width: parent.width
                        height: propertyPopup.ui.tabHeight
                        spacing: 0
                        delegate: Text {
                            required property var model
                            text: model.narrowName
                            color: propertyPopup.ui.muted
                            font.family: propertyPopup.ui.uiFont
                            font.pixelSize: propertyPopup.ui.caption
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    MonthGrid {
                        id: grid
                        width: parent.width
                        height: 6 * propertyPopup.ui.rowHeight
                        month: propertyPopup.month.getMonth()
                        year: propertyPopup.month.getFullYear()
                        spacing: 0
                        padding: 0
                        delegate: Rectangle {
                            required property var model
                            readonly property bool selected: Qt.formatDate(model.date, "yyyy-MM-dd") === field.text.slice(0, 10)
                            color: selected ? propertyPopup.ui.selection : hover.hovered ? propertyPopup.ui.hover : "transparent"
                            border.color: selected ? propertyPopup.ui.selectionOutline : "transparent"
                            radius: propertyPopup.ui.radiusSmall
                            HoverHandler { id: hover }
                            Text {
                                anchors.centerIn: parent
                                text: parent.model.day
                                font.family: propertyPopup.ui.uiFont
                                font.pixelSize: propertyPopup.ui.small
                                color: parent.model.month === grid.month ? propertyPopup.ui.text : propertyPopup.ui.muted
                            }
                        }
                        onClicked: date => {
                            field.text = Qt.formatDate(date, "yyyy-MM-dd") + (propertyPopup.kind === "datetime"
                                ? (field.text.slice(10) || "T00:00") : "");
                            propertyPopup.month = date;
                            field.forceActiveFocus();
                        }
                    }
                }
            }
            Text {
                width: form.width
                visible: text !== ""
                text: propertyPopup.error
                color: propertyPopup.ui.danger
                wrapMode: Text.Wrap
                font.family: propertyPopup.ui.uiFont
                font.pixelSize: propertyPopup.ui.small
            }
            Item {
                width: form.width
                height: propertyPopup.ui.tabHeight
                Action {
                    objectName: "deleteProperty"
                    visible: propertyPopup.originalKey !== ""
                    caution: true
                    text: qsTr("Delete property")
                    width: Math.min(implicitContentWidth + propertyPopup.ui.gap16, parent.width - save.width - propertyPopup.ui.gap8)
                    onClicked: propertyPopup.commit(true)
                }
                Action {
                    id: save
                    anchors.right: parent.right
                    text: qsTr("Apply")
                    onClicked: propertyPopup.commit(false)
                }
            }
        }
    }
}
