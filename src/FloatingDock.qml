import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The full-width item positions the two quiet margins. The interactive pill
// always centres on the writing area, independently of the breadcrumb length.
Item {
    id: bar
    required property var ui
    required property var host
    required property var current
    required property var pane
    readonly property var library: host.library
    readonly property var workspace: host.workspace
    readonly property string viewMode: host.viewMode
    readonly property bool typewriter: host.typewriterMode
    readonly property bool saveFailed: !!(pane && pane.saveFailed)
    readonly property var goals: host.goals
    readonly property bool compact: width < ui.s(480)
    readonly property real sideSpace: Math.max(0, (width - pill.width) / 2 - ui.gap24)
    readonly property real buttonSize: compact ? ui.ic(29) : ui.dockButton
    signal folderClicked(string folderPath)
    signal linksClicked()
    signal retrySave()
    signal wordsClicked()
    signal viewModeRequested(string mode)
    signal openNoteMenu()
    onFolderClicked: folder => host.revealFolder(folder)
    onLinksClicked: host.showPanelTab("links")
    onRetrySave: current.save()
    onWordsClicked: host.toggleStats()
    onViewModeRequested: mode => host.viewMode = mode
    onOpenNoteMenu: host.showNoteMenu(noteMenuButton)

    implicitHeight: ui.dockHeight
    visible: !(pane && (pane.referenceKind || pane.boardOpen)) && !host.chromeHidden && !(host.graphDocument && current === host.graphDocument)
    enabled: visible && opacity > 0
    opacity: host.chromeOpacity * wakefulness
    property real wakefulness: typing.running && !saveFailed ? 0 : 1
    Behavior on wakefulness { NumberAnimation { duration: bar.ui.exitDuration; easing.type: Easing.OutCubic } }
    Timer { id: typing; interval: 1200 }
    // Qt resends hover events at a stationary pointer during text layout.
    // Only actual movement should interrupt the typing timeout.
    HoverHandler {
        parent: bar.host.contentItem
        blocking: false
        readonly property point cursor: point.scenePosition
        onCursorChanged: typing.stop()
    }
    onCurrentChanged: typing.stop()
    onViewModeChanged: typing.stop()
    Connections {
        target: bar.pane ? bar.pane.textEdit : null
        function onTextChanged() {
            if (target.activeFocus && bar.visible && bar.current && bar.current.modified)
                typing.restart();
        }
    }

    // Where the note lives in the notes folder, as path segments without the
    // extension.
    readonly property var crumbs: {
        if (!current) return [];
        const url = current.fileUrl.toString();
        if (url === "") return [current.fileName.replace(/\.(md|markdown)$/i, "")];
        const folder = workspace && workspace.folder.toString() !== "" ? workspace.folder.toString() + "/" : "";
        const inside = folder !== "" && url.indexOf(folder) === 0;
        const relative = decodeURIComponent(inside ? url.slice(folder.length) : url.slice(url.lastIndexOf("/") + 1));
        return relative.replace(/\.(md|markdown)$/i, "").split("/");
    }
    readonly property int wordCount: current ? current.wordCount : 0
    readonly property int minutes: !current ? 0 : current.readingMinutes !== undefined
        ? current.readingMinutes : Math.ceil(wordCount / 200)
    readonly property int selectedWords: pane && pane.selectedWordCount !== undefined ? pane.selectedWordCount : 0
    readonly property int linkCount: library && library.backlinks ? library.backlinks.count : 0
    readonly property bool showPosition: viewMode === "source" && pane && pane.cursorLine !== undefined


    component DockButton: OutlineIconButton {
        iconColor: bar.ui.text
        iconSize: bar.compact ? bar.ui.iconSize : bar.ui.dockIcon
        radius: width / 2
        fillScale: bar.ui.light ? 0.7 : 1
        implicitWidth: bar.buttonSize
        implicitHeight: bar.buttonSize
        Layout.alignment: Qt.AlignVCenter
    }
    component Rule: Rectangle {
        Layout.alignment: Qt.AlignVCenter
        Layout.leftMargin: bar.ui.gap4
        Layout.rightMargin: bar.ui.gap4
        implicitWidth: 1
        implicitHeight: bar.ui.s(16)
        color: bar.ui.outline
    }
    component Detail: Label {
        color: bar.ui.muted
        font.family: bar.ui.systemFont || "monospace"
        font.pixelSize: bar.ui.caption
        font.features: bar.ui.tabularNumbers
        textFormat: Text.PlainText
        elide: Text.ElideRight
        Layout.alignment: Qt.AlignVCenter
    }

    RowLayout {
        anchors.left: parent.left
        anchors.leftMargin: bar.ui.gap16
        anchors.verticalCenter: parent.verticalCenter
        // Give Retry its own line when a split leaves no room beside the pill.
        readonly property bool above: bar.saveFailed && bar.sideSpace < save.implicitWidth
        anchors.verticalCenterOffset: above ? -(bar.height + bar.ui.gap4) : 0
        width: above ? Math.max(0, bar.width - 2 * bar.ui.gap16) : bar.sideSpace
        height: bar.ui.rowHeight
        spacing: bar.ui.gap6
        visible: width >= bar.ui.s(64) || bar.saveFailed
        // Crumbs. When they don't fit, the leading folders give way first:
        // the row is right-aligned inside a clipped box.
        Item {
            id: crumbBox
            objectName: "statusCrumbs"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            Row {
                id: crumbRow
                anchors.verticalCenter: parent.verticalCenter
                x: Math.min(0, crumbBox.width - width)
                spacing: bar.ui.gap4
                Repeater {
                    model: bar.crumbs
                    delegate: Row {
                        id: crumb
                        required property string modelData
                        required property int index
                        readonly property bool last: index === bar.crumbs.length - 1
                        spacing: bar.ui.gap4
                        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: crumb.modelData
                            color: crumbMouse.containsMouse ? bar.ui.text : bar.ui.muted
                            font.family: bar.ui.uiFont
                            font.pixelSize: bar.ui.small
                            font.weight: crumb.last ? Font.Medium : Font.Normal
                            textFormat: Text.PlainText
                            MouseArea {
                                id: crumbMouse
                                anchors.fill: parent
                                enabled: !crumb.last
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: bar.folderClicked(bar.crumbs.slice(0, crumb.index + 1).join("/"))
                            }
                        }
                        OutlineIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: !crumb.last
                            width: bar.ui.smallIconSize; height: width
                            name: Qt.application.layoutDirection === Qt.RightToLeft ? "chevron-left" : "chevron-right"
                            color: bar.ui.disabled
                        }
                    }
                }
            }
        }

        // Save state.
        Row {
            id: save
            objectName: "saveState"
            Layout.alignment: Qt.AlignVCenter
            spacing: bar.ui.gap6
            readonly property string saveStatus: bar.saveFailed ? "error" : bar.current && bar.current.modified ? "dirty" : "saved"
            Rectangle {
                objectName: "saveDot"
                anchors.verticalCenter: parent.verticalCenter
                width: bar.ui.s(7); height: width; radius: parent.saveStatus === "error" ? 1 : width / 2
                // Told apart by shape too: a ring once saved, a dot while there
                // are changes, a square when saving failed.
                color: parent.saveStatus === "error" ? bar.ui.danger : parent.saveStatus === "dirty" ? bar.ui.accent : "transparent"
                border.width: parent.saveStatus === "saved" ? 1 : 0
                border.color: bar.ui.muted
                Accessible.role: Accessible.StaticText
                Accessible.name: ToolTip.text
                ToolTip.visible: dotMouse.containsMouse
                ToolTip.text: parent.saveStatus === "dirty" ? qsTr("Unsaved changes") : parent.saveStatus === "error" ? qsTr("Not saved") : qsTr("Saved")
                ToolTip.delay: 450
                MouseArea { id: dotMouse; anchors.fill: parent; anchors.margins: -bar.ui.gap6; hoverEnabled: true }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                visible: parent.saveStatus === "error" || bar.sideSpace > bar.ui.s(155)
                text: parent.saveStatus === "error" ? qsTr("Not saved") : parent.saveStatus === "dirty" ? qsTr("Unsaved changes") : qsTr("Saved")
                color: bar.saveFailed ? bar.ui.danger : bar.ui.muted
                font.family: bar.ui.uiFont
                font.pixelSize: bar.ui.small
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                visible: parent.saveStatus === "error"
                text: "·"
                color: bar.ui.disabled
                font.family: bar.ui.uiFont
                font.pixelSize: bar.ui.small
            }
            AbstractButton {
                id: retry
                objectName: "retrySave"
                anchors.verticalCenter: parent.verticalCenter
                visible: parent.saveStatus === "error"
                text: qsTr("Retry")
                focusPolicy: Qt.TabFocus
                Accessible.description: qsTr("Not saved")
                Keys.onReturnPressed: click()
                Keys.onEnterPressed: click()
                onClicked: bar.retrySave()
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                contentItem: Label {
                    text: retry.text
                    color: retry.hovered || retry.visualFocus ? bar.ui.text : bar.ui.muted
                    font.family: bar.ui.uiFont
                    font.pixelSize: bar.ui.small
                    font.underline: retry.hovered || retry.visualFocus
                }
            }
        }
    }
    RowLayout {
        anchors.right: parent.right
        anchors.rightMargin: bar.ui.gap16
        anchors.verticalCenter: parent.verticalCenter
        width: bar.sideSpace
        spacing: bar.ui.gap8
        clip: true
        Item { Layout.fillWidth: true }
        Detail { visible: bar.typewriter; text: qsTr("Typewriter") }
        Detail {
            objectName: "statusPosition"
            visible: bar.showPosition
            text: bar.showPosition ? qsTr("Ln %1, Col %2").arg(bar.pane.cursorLine.toLocaleString(Qt.locale(), 'f', 0))
                                       .arg(bar.pane.cursorColumn.toLocaleString(Qt.locale(), 'f', 0)) : ""
        }
        Detail {
            objectName: "statusMinutes"
            visible: bar.wordCount > 0 && bar.sideSpace > bar.ui.s(bar.showPosition || bar.typewriter ? 180 : 55)
            text: qsTr("%Ln min", "", Math.max(1, bar.minutes))
        }
    }

    Island {
        id: pill
        objectName: "dockPill"
        ui: bar.ui
        anchors.centerIn: parent
        height: bar.height
        // A split can be narrower than the compact controls. Keep the hit
        // targets and their background together inside this pane.
        width: row.implicitWidth + 2 * bar.ui.gap8
        scale: Math.min(1, Math.max(0, bar.width - bar.ui.gap8) / width)
        radius: height / 2
        shadow: bar.ui.shadowDock
        color: Qt.tint(bar.ui.islandFill, bar.ui.dark ? bar.ui.fill(0.06) : Qt.rgba(1, 1, 1, 0.5))
        border.color: bar.ui.outline

        // Do not pass clicks between buttons through to the writing surface.
        MouseArea { anchors.fill: parent }
        RowLayout {
            id: row
            anchors.centerIn: parent
            spacing: bar.compact ? 0 : bar.ui.gap2
            Row {
                objectName: "viewModeSwitch"
                Layout.alignment: Qt.AlignVCenter
                Accessible.role: Accessible.PageTabList
                Repeater {
                    model: [
                        { mode: "live", icon: "edit", label: qsTr("Live"), key: qsTr("Live preview (Ctrl+E)") },
                        { mode: "source", icon: "code", label: qsTr("Source"), key: qsTr("Markdown source (Ctrl+E)") },
                        { mode: "read", icon: "file", label: qsTr("Read"), key: qsTr("Reading view") }
                    ]
                    delegate: DockButton {
                        required property var modelData
                        objectName: "viewMode_" + modelData.mode
                        checkedLook: bar.viewMode === modelData.mode
                        iconName: modelData.icon
                        tooltip: modelData.key
                        Accessible.name: modelData.label
                        Accessible.role: Accessible.PageTab
                        Accessible.checked: checkedLook
                        onClicked: bar.viewModeRequested(modelData.mode)
                    }
                }
            }
            Rule {}
            RowLayout {
                Layout.alignment: Qt.AlignVCenter
                spacing: bar.ui.gap6
                StatsPopover.GoalRing {
                    objectName: "statusGoalRing"
                    ui: bar.ui
                    visible: !!bar.goals && bar.goals.goalTarget > 0
                    progress: bar.goals ? bar.goals.progress : 0
                    ToolTip.visible: ringHover.hovered && visible
                    ToolTip.delay: 450
                    ToolTip.text: bar.goals ? qsTr("%1 words toward your goal").arg(bar.goals.goalText) : ""
                    HoverHandler { id: ringHover }
                    TapHandler { onTapped: bar.wordsClicked() }
                }
                Detail {
                    objectName: "wordCountLabel"
                    Layout.maximumWidth: bar.ui.s(bar.compact ? 55 : 128)
                    font.pixelSize: bar.ui.small
                    color: wordsMouse.containsMouse ? bar.ui.text : bar.ui.muted
                    MouseArea {
                        id: wordsMouse
                        anchors.fill: parent
                        anchors.margins: -bar.ui.gap4
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: bar.wordsClicked()
                    }
                    text: bar.selectedWords > 0
                        ? qsTr("%1 of %Ln words", "", bar.wordCount).arg(bar.selectedWords.toLocaleString(Qt.locale(), 'f', 0))
                        : qsTr("%Ln words", "", bar.wordCount)
                }
            }
            Rule {}
            DockButton {
                objectName: "dockFocus"
                iconName: "focus"
                tooltip: qsTr("%1 (%2)").arg(qsTr("Focus mode")).arg("Ctrl+Shift+Return")
                onClicked: bar.host.runCommand("focus")
            }
            DockButton {
                objectName: "dockOutline"
                iconName: "outline"
                checkedLook: bar.host.panelShown && bar.host.panelTab === "outline"
                tooltip: qsTr("Outline")
                onClicked: bar.host.showPanelTab("outline")
            }
            DockButton {
                objectName: "statusLinks"
                iconName: "link"
                checkedLook: bar.host.panelShown && bar.host.panelTab === "links"
                tooltip: qsTr("%Ln links", "", bar.linkCount)
                onClicked: bar.linksClicked()
            }
            DockButton {
                objectName: "dockInfo"
                iconName: "callout-info"
                checkedLook: bar.host.panelShown && bar.host.panelTab === "info"
                tooltip: qsTr("Info")
                onClicked: bar.host.showPanelTab("info")
            }
            DockButton {
                id: noteMenuButton
                objectName: "noteMenuButton"
                iconName: "settings"
                tooltip: qsTr("Note menu")
                onClicked: bar.openNoteMenu()
            }
        }
    }
}
