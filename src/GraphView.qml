import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Corvus.Editor 1.0

Rectangle {
    id: view
    required property var ui
    required property var library
    required property string path
    property bool local: false
    property bool expanded: false
    // The vault graph inside the narrow right panel: same controls, tighter.
    property bool compact: false
    property string section: "filters"
    readonly property bool keyboardInside: graph.activeFocus
    function focusGraph(reason) { graph.forceActiveFocus(reason === undefined ? Qt.OtherFocusReason : reason) }
    function describe(node) {
        const kind = node.kind === "tag" ? qsTr("Tag") : node.kind === "attachment" ? qsTr("Attachment")
            : node.kind === "missing" ? qsTr("Not created yet") : ""
        return [node.title, kind, qsTr("%n links", "", node.links)].filter(part => part).join(", ")
    }
    function filterNotes() {
        expanded = true
        search.forceActiveFocus()
        search.selectAll()
    }
    function zoomBy(factor) { if (factor) graph.magnify(factor); else graph.fit() }
    ListModel { id: groups }
    function groupFilters() {
        const filters = []
        for (let i = 0; i < groups.count; ++i) {
            const row = groups.get(i)
            filters.push({ query: row.query, color: view.ui.appearance.accents[row.shade] })
        }
        return filters
    }
    signal activated(url target, bool newTab)

    // The controls are kept between sessions, one set for the full graph and
    // one for the small graphs in the right panel.
    readonly property string storeKey: local ? "graphLocalSettings" : "graphSettings"
    property bool restoring: true
    function settingsSnapshot() {
        const rows = []
        for (let i = 0; i < groups.count; ++i) rows.push({ query: groups.get(i).query, shade: groups.get(i).shade })
        return {
            tags: tags.checked, attachments: attachments.checked, orphans: orphans.checked, existing: existing.checked,
            arrows: arrows.checked, fade: fade.value, diameter: diameter.value, thickness: thickness.value,
            gravity: gravity.value, repel: repel.value, spring: spring.value, distance: distance.value,
            depth: depth.value, query: search.text, section: view.section, groups: rows
        }
    }
    function restoreSettings() {
        let saved = {}
        try { saved = JSON.parse(typeof backend !== "undefined" ? backend.uiState(storeKey, "{}") : "{}") || {} } catch (e) { saved = {} }
        const flag = (key, item) => { if (typeof saved[key] === "boolean") item.checked = saved[key] }
        const num = (key, item) => { if (typeof saved[key] === "number") item.value = saved[key] }
        flag("tags", tags); flag("attachments", attachments); flag("orphans", orphans); flag("existing", existing); flag("arrows", arrows)
        num("fade", fade); num("diameter", diameter); num("thickness", thickness)
        num("gravity", gravity); num("repel", repel); num("spring", spring); num("distance", distance); num("depth", depth)
        if (typeof saved.query === "string") search.text = saved.query
        if (typeof saved.section === "string") view.section = saved.section
        if (Array.isArray(saved.groups))
            for (const row of saved.groups) groups.append({ query: String(row.query || ""), shade: Number(row.shade) || 0 })
        restoring = false
    }
    function saveSettingsSoon() { if (!restoring) saveTimer.restart() }
    Timer {
        id: saveTimer
        interval: 400
        onTriggered: if (typeof backend !== "undefined") backend.setUiState(view.storeKey, JSON.stringify(view.settingsSnapshot()))
    }
    Component.onCompleted: restoreSettings()
    Component.onDestruction: if (!restoring && saveTimer.running && typeof backend !== "undefined")
                                 backend.setUiState(view.storeKey, JSON.stringify(view.settingsSnapshot()))
    Connections {
        target: groups
        function onCountChanged() { view.saveSettingsSoon() }
        function onDataChanged() { view.saveSettingsSoon() }
    }
    onSectionChanged: saveSettingsSoon()

    color: local ? ui.stripe : ui.page
    radius: compact ? 0 : ui.islandRadius
    clip: true

    GraphItem {
        id: graph
        objectName: view.local ? "localGraph" : "globalGraph"
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Graph")
        Accessible.description: qsTr("Arrows go from note to note, Shift and arrows follow links, Enter opens. Type a name to find it.")
        Accessible.focusable: true
        Accessible.focused: activeFocus
        activeFocusOnTab: true
        property string spoken: ""
        onSelectionChanged: {
            const key = selection.key || ""
            if (key && key !== spoken) Accessible.announce(view.describe(selection))
            spoken = key
        }
        anchors.fill: parent
        anchors.bottomMargin: view.local ? view.ui.s(34) : 0
        library: view.library
        currentPath: view.path
        filters: ({
            center: view.local ? view.path : "", depth: view.local ? depth.value : 0,
            accent: view.ui.accent, hue: view.ui.appearance.hue,
            query: search.text, tags: tags.checked, attachments: attachments.checked,
            orphans: orphans.checked, missing: !existing.checked, groups: view.groupFilters()
        })
        forces: ({ center: gravity.value, repel: repel.value, link: spring.value, distance: distance.value })
        display: ({
            ink: view.ui.text, accent: view.ui.accent, family: view.ui.uiFont, pixels: view.ui.caption,
            arrows: arrows.checked, threshold: fade.value, size: diameter.value * view.ui.textScale,
            width: thickness.value
        })
        onActivated: (target, newTab) => view.activated(target, newTab)
        onPreview: (path, point, modifiers) => {
            const preview = view.Window.window.pagePreview
            if (!preview) return
            if (path) preview.track(graph, point.x, point.y, path, 0, modifiers, 600)
            else preview.leave(graph)
        }
    }
    component Caption: Text {
        font.family: view.ui.uiFont
        font.pixelSize: view.ui.small
        color: view.ui.muted
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    component Pill: AbstractButton {
        implicitHeight: view.ui.rowHeight
        implicitWidth: Math.max(implicitHeight, contentItem.implicitWidth + view.ui.gap16)
        Accessible.name: text
        background: Rectangle {
            radius: height / 2
            color: parent.down || parent.activeFocus ? view.ui.selected : parent.hovered ? view.ui.hover : "transparent"
        }
        contentItem: Caption {
            text: parent.text
            color: view.ui.text
            horizontalAlignment: Text.AlignHCenter
            font.weight: Font.Medium
        }
    }
    component Fold: Pill {
        required property string key
        width: parent.width
        onClicked: view.section = view.section === key ? "" : key
        contentItem: RowLayout {
            Caption { Layout.leftMargin: view.ui.gap8; text: parent.parent.text; color: view.ui.text; Layout.fillWidth: true }
            OutlineIcon {
                Layout.rightMargin: view.ui.gap8
                Layout.preferredWidth: view.ui.smallIconSize
                Layout.preferredHeight: view.ui.smallIconSize
                name: view.section === parent.parent.key ? "chevron-down" : "chevron-right"
                color: view.ui.muted
            }
        }
    }
    component Toggle: RowLayout {
        id: toggle
        required property string label
        property bool checked: false
        onCheckedChanged: view.saveSettingsSoon()
        width: parent.width
        height: view.ui.rowHeight
        Caption { Layout.leftMargin: view.ui.gap8; Layout.fillWidth: true; text: toggle.label }
        SettingsSwitch {
            ui: view.ui
            Layout.rightMargin: view.ui.gap8
            Accessible.name: toggle.label
            checked: toggle.checked
            onToggled: checked => toggle.checked = checked
        }
    }
    component ScaleRow: RowLayout {
        id: setting
        required property string label
        property alias value: slider.value
        property alias from: slider.from
        property alias to: slider.to
        property alias step: slider.stepSize
        onValueChanged: view.saveSettingsSoon()
        width: parent.width
        height: view.ui.rowHeight
        Caption { Layout.leftMargin: view.ui.gap8; text: setting.label; Layout.preferredWidth: parent.width * 0.43 }
        Slider {
            id: slider
            Layout.fillWidth: true
            Layout.rightMargin: view.ui.gap8
            Layout.preferredHeight: view.ui.rowHeight
            padding: 0
            Accessible.name: setting.label
            from: 0
            to: 3
            value: 1
            background: Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                height: view.ui.gap4
                radius: height / 2
                color: view.ui.outline
                Rectangle { width: slider.visualPosition * parent.width; height: parent.height; radius: parent.radius; color: view.ui.accent }
            }
            handle: Rectangle {
                width: view.ui.gap16
                height: width
                radius: width / 2
                x: slider.visualPosition * (slider.width - width)
                anchors.verticalCenter: parent.verticalCenter
                color: slider.activeFocus ? view.ui.accent : view.ui.text
            }
        }
    }
    Caption {
        anchors.centerIn: graph
        visible: !graph.count && graph.settled
        text: graph.error || qsTr("No matching notes")
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
    }
    // The keys, for as long as they are what moves through the graph.
    Rectangle {
        objectName: "graphKeys"
        visible: !view.local && !view.compact && !!graph.selection.key && x + width < zoomIsland.x
        x: view.ui.gap16
        anchors.verticalCenter: zoomIsland.verticalCenter
        width: keys.implicitWidth + view.ui.gap24
        height: view.ui.rowHeight
        radius: height / 2
        color: view.ui.floating
        border.color: view.ui.outline
        Caption {
            id: keys
            anchors.centerIn: parent
            text: qsTr("Arrows move · Shift+arrows follow links · Enter opens · Space previews · Type to find")
        }
    }
    ScaleRow {
        id: depth
        anchors.bottom: parent.bottom
        visible: view.local
        label: qsTr("Depth %1").arg(value)
        from: 1
        to: 3
        step: 1
    }
    Island {
        id: controls
        visible: !view.local
        ui: view.ui
        color: ui.floating
        border.color: ui.outline
        shadow: null
        anchors.margins: view.compact ? ui.gap8 : ui.gap16
        anchors.left: parent.left
        anchors.top: parent.top
        width: view.expanded ? Math.min(ui.s(240), view.width - 2 * anchors.margins) : header.implicitWidth + ui.gap16
        height: header.height + ui.gap16 + (view.expanded ? body.height + ui.gap8 : 0)
        radius: view.expanded ? ui.islandRadius : height / 2
        MouseArea { anchors.fill: parent; hoverEnabled: true; onWheel: wheel => wheel.accepted = true }
        RowLayout {
            id: header
            x: view.ui.gap8
            y: x
            width: parent.width - 2 * x
            spacing: view.ui.gap6
            OutlineIcon {
                Layout.leftMargin: view.ui.gap4
                Layout.preferredWidth: view.ui.iconSize
                Layout.preferredHeight: view.ui.iconSize
                name: "link"
                color: view.ui.accent
            }
            Caption { text: qsTr("Graph"); color: view.ui.text; font.weight: Font.DemiBold; Layout.fillWidth: true }
            Caption { text: graph.count; font.family: view.ui.systemFont; font.pixelSize: view.ui.caption }
            OutlineIconButton {
                objectName: "graphControls"
                iconName: view.expanded ? "chevron-up" : "settings"
                iconSize: view.ui.iconSize
                implicitWidth: view.ui.iconButton; implicitHeight: view.ui.iconButton
                iconColor: view.ui.text
                radius: height / 2
                tooltip: qsTr("Graph controls")
                onClicked: view.expanded = !view.expanded
            }
        }
        Flickable {
            id: body
            visible: view.expanded
            x: view.ui.gap8
            y: header.y + header.height + view.ui.gap8
            width: parent.width - 2 * x
            height: Math.max(0, Math.min(contentHeight, view.height - y - view.ui.s(76)))
            contentHeight: options.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            ScrollBar.vertical: ScrollBar {}
            Column {
                id: options
                width: body.width
                spacing: view.ui.gap4
                TextField {
                    id: search
                    objectName: "graphSearchInput"
                    width: parent.width
                    height: view.ui.fieldHeight
                    verticalAlignment: TextInput.AlignVCenter
                    padding: 0
                    leftPadding: view.ui.gap12
                    rightPadding: leftPadding
                    color: view.ui.text
                    font.family: view.ui.uiFont
                    font.pixelSize: view.ui.body
                    Accessible.name: qsTr("Filter notes")
                    Caption {
                        visible: !search.text
                        anchors.left: parent.left
                        anchors.leftMargin: search.leftPadding
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Filter notes")
                    }
                    background: Rectangle {
                        color: view.ui.chip
                        radius: height / 2
                        border.color: search.activeFocus ? view.ui.accent : view.ui.outline
                    }
                    onTextChanged: view.saveSettingsSoon()
                    Keys.onEscapePressed: { view.expanded = false; graph.forceActiveFocus() }
                }
                Caption { visible: !!graph.error; text: graph.error; width: parent.width; color: view.ui.danger }
                Fold { key: "filters"; text: qsTr("Filters") }
                Column {
                    visible: view.section === "filters"
                    width: parent.width
                    Toggle { id: tags; label: qsTr("Tags"); checked: true }
                    Toggle { id: attachments; label: qsTr("Attachments") }
                    Toggle { id: orphans; label: qsTr("Orphans"); checked: true }
                    Toggle { id: existing; label: qsTr("Existing files only"); checked: true }
                }
                Fold { key: "groups"; text: qsTr("Groups") }
                Column {
                    visible: view.section === "groups"
                    width: parent.width
                    spacing: view.ui.gap4
                    Repeater {
                        model: groups
                        RowLayout {
                            id: group
                            required property int index
                            required property int shade
                            required property string query
                            width: parent.width
                            Pill {
                                text: ""
                                Accessible.name: qsTr("Change group colour")
                                onClicked: groups.setProperty(group.index, "shade", (group.shade + 1) % view.ui.appearance.accents.length)
                                Rectangle {
                                    id: dot
                                    anchors.centerIn: parent
                                    width: view.ui.iconSize
                                    height: width
                                    radius: width / 2
                                    color: view.ui.appearance.accents[group.shade]
                                }
                            }
                            SettingsField {
                                id: term
                                ui: view.ui
                                Layout.fillWidth: true
                                placeholder: qsTr("Group query")
                                text: group.query
                                onCommitted: text => groups.setProperty(group.index, "query", text)
                            }
                            OutlineIconButton {
                                iconName: "close"
                                iconSize: view.ui.iconSize
                                implicitWidth: view.ui.iconButton; implicitHeight: view.ui.iconButton
                                tooltip: qsTr("Remove group")
                                iconColor: view.ui.text
                                onClicked: groups.remove(group.index)
                            }
                        }
                    }
                    Pill { text: qsTr("Add group"); onClicked: groups.append({query: "", shade: groups.count % view.ui.appearance.accents.length}) }
                }
                Fold { key: "display"; text: qsTr("Display") }
                Column {
                    width: parent.width
                    visible: view.section === "display"
                    Toggle { id: arrows; label: qsTr("Arrows") }
                    ScaleRow { id: fade; label: qsTr("Label fade"); value: 1.5 }
                    ScaleRow { id: diameter; label: qsTr("Node size"); from: 0.4 }
                    ScaleRow { id: thickness; label: qsTr("Link width"); from: 0.5 }
                }
                Fold { key: "forces"; text: qsTr("Forces") }
                Column {
                    width: parent.width
                    visible: view.section === "forces"
                    ScaleRow { id: gravity; label: qsTr("Centre") }
                    ScaleRow { id: repel; label: qsTr("Repulsion") }
                    ScaleRow { id: spring; label: qsTr("Link force") }
                    ScaleRow { id: distance; label: qsTr("Link distance"); from: 20; to: 180; value: 68 }
                    Pill { text: qsTr("Release pinned nodes"); onClicked: graph.unpin() }
                }
            }
        }
    }
    Island {
        id: zoomIsland
        visible: !view.local
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: view.compact ? ui.gap8 : ui.gap16
        ui: view.ui
        color: ui.floating
        shadow: ui.shadowDock
        width: zoomRow.implicitWidth + ui.gap16
        height: zoomRow.height + ui.gap8
        radius: height / 2
        RowLayout {
            id: zoomRow
            anchors.centerIn: parent
            spacing: view.ui.gap4
            Pill { text: "−"; Accessible.name: qsTr("Zoom out"); onClicked: graph.magnify(0.8) }
            Caption { text: Math.round(graph.zoom * 100) + "%"; font.family: view.ui.systemFont }
            Pill { text: "+"; Accessible.name: qsTr("Zoom in"); onClicked: graph.magnify(1.25) }
            Pill { text: qsTr("Fit"); onClicked: graph.fit() }
        }
    }
}
