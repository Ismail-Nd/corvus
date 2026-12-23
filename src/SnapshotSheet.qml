import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: sheet
    objectName: "snapshotSheet"
    required property var host
    required property var ui
    readonly property var workspace: host.workspace
    property var revisions: []
    readonly property string revision: revisions[list.currentIndex]?.id || ""
    readonly property var changes: revision ? workspace.snapshotDiff(revision) : []
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(host.width - ui.s(48), ui.s(960))
    height: Math.min(host.height - ui.s(64), ui.s(612))
    padding: ui.gap16
    modal: true
    focus: true
    Overlay.modal: Rectangle { color: sheet.ui.scrim }
    background: Island { ui: sheet.ui; color: ui.floating }
    onAboutToShow: {
        revisions = workspace.noteHistory();
        list.currentIndex = revisions.length ? 0 : -1;
    }
    onClosed: {
        revisions = [];
        host.returnFocus();
    }
    Connections {
        target: sheet.workspace
        function onActiveChanged() { if (sheet.visible) sheet.close(); }
    }
    component Caption: Label {
        color: sheet.ui.muted
        font.family: sheet.ui.uiFont
        font.pixelSize: sheet.ui.small
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }
    contentItem: ColumnLayout {
        spacing: sheet.ui.gap12
        RowLayout {
            spacing: sheet.ui.gap12
            Caption {
                text: qsTr("Note history")
                font.pixelSize: sheet.ui.s(18)
                font.weight: Font.DemiBold
                color: sheet.ui.text
            }
            Caption { text: sheet.host.current.fileName; Layout.fillWidth: true }
            OutlineIconButton {
                iconName: "close"; iconColor: sheet.ui.text
                iconSize: sheet.ui.iconSize
                implicitWidth: sheet.ui.iconButton; implicitHeight: sheet.ui.iconButton
                radius: height / 2
                tooltip: qsTr("Close")
                onClicked: sheet.close()
            }
        }
        Caption {
            Layout.fillWidth: true
            Layout.fillHeight: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            visible: !sheet.revisions.length
            text: qsTr("History starts when you save this note.")
        }
        RowLayout {
            visible: sheet.revisions.length > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: sheet.ui.islandGap
            Island {
                ui: sheet.ui
                Layout.preferredWidth: ui.s(210)
                Layout.fillHeight: true
                ListView {
                    id: list
                    anchors.fill: parent
                    anchors.margins: sheet.ui.gap8
                    clip: true
                    focus: true
                    model: sheet.revisions
                    spacing: sheet.ui.gap4
                    ScrollBar.vertical: ScrollBar {}
                    onCurrentIndexChanged: diff.positionViewAtBeginning()
                    delegate: Rectangle {
                        id: row
                        required property int index
                        required property var modelData
                        width: list.width
                        height: sheet.ui.s(58)
                        radius: sheet.ui.gap8
                        color: ListView.isCurrentItem ? sheet.ui.selected : hover.hovered ? sheet.ui.hover : "transparent"
                        HoverHandler { id: hover }
                        TapHandler { onTapped: list.currentIndex = row.index }
                        Column {
                            anchors.left: parent.left
                            anchors.leftMargin: sheet.ui.gap12
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: sheet.ui.gap4
                            Caption {
                                text: Qt.formatDateTime(row.modelData.time, "ddd, d MMM  ·  HH:mm")
                                color: sheet.ui.text
                                font.pixelSize: sheet.ui.body
                                font.weight: Font.Medium
                            }
                            Caption {
                                text: qsTr("%1 words").arg((row.modelData.delta > 0 ? "+" : "") + row.modelData.delta)
                                font.family: sheet.ui.systemFont
                            }
                        }
                    }
                }
            }
            Island {
                ui: sheet.ui
                Layout.fillWidth: true
                Layout.fillHeight: true
                ListView {
                    id: diff
                    anchors.fill: parent
                    anchors.margins: sheet.ui.gap12
                    clip: true
                    model: sheet.changes
                    ScrollBar.vertical: ScrollBar {}
                    delegate: Rectangle {
                        id: change
                        required property var modelData
                        readonly property int kind: modelData.kind
                        readonly property color ink: kind < 0 ? sheet.ui.danger : sheet.ui.dark ? "#88d5ae" : "#22744b"
                        width: diff.width
                        height: Math.max(sheet.ui.s(26), line.implicitHeight + sheet.ui.gap8)
                        color: kind ? sheet.ui.withAlpha(ink, 0.13) : "transparent"
                        radius: sheet.ui.gap4
                        Caption {
                            x: sheet.ui.gap8; y: sheet.ui.gap4
                            text: change.kind < 0 ? "−" : change.kind > 0 ? "+" : ""
                            color: change.ink
                            font.weight: Font.Bold
                        }
                        Text {
                            id: line
                            x: sheet.ui.gap24; y: sheet.ui.gap4
                            width: Math.max(0, parent.width - x - sheet.ui.gap12)
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: change.modelData.line
                            color: change.kind ? change.ink : sheet.ui.text
                            font.family: sheet.ui.systemFont
                            font.pixelSize: sheet.ui.body
                        }
                    }
                }
            }
        }
        RowLayout {
            visible: !!sheet.revision
            spacing: sheet.ui.gap8
            Caption {
                Layout.fillWidth: true
                text: qsTr("Changes if restored · − removed   + added")
            }
            DialogButton {
                ui: sheet.ui
                text: qsTr("Copy")
                onClicked: sheet.workspace.copySnapshot(sheet.revision)
            }
            DialogButton {
                ui: sheet.ui
                text: qsTr("Restore")
                primary: true
                onClicked: if (sheet.workspace.restoreSnapshot(sheet.revision)) sheet.close()
            }
        }
    }
}
