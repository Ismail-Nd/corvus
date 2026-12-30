pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Corvus.Editor 1.0

Item {
    id: embed
    objectName: "baseEmbed"
    required property var pane
    required property var descriptor
    required property string path
    required property bool reading
    readonly property var ui: pane.ui
    readonly property var host: pane.hostWindow
    readonly property bool missing: !!descriptor.target && !path
    readonly property string failure: missing ? qsTr("%1 not found").arg(descriptor.target) : base.error
    readonly property bool hasResults: !failure && results.rows.length > 0
    signal editSource()
    implicitHeight: message.y + (hasResults ? results.implicitHeight : message.implicitHeight) + ui.gap8

    BaseView {
        id: base
        objectName: "embeddedBaseView"
        active: embed.visible
        library: embed.missing ? null : embed.pane.library
        thisPath: decodeURIComponent(embed.pane.backend.fileUrl.toString().replace(/^file:\/\//, ""))
        source: embed.path ? "file://" + embed.path.split("/").map(encodeURIComponent).join("/") : ""
        definition: embed.descriptor.definition || ""
        viewName: embed.descriptor.anchor
    }

    RowLayout {
        id: header
        x: embed.ui.gap12
        y: embed.ui.gap8
        width: parent.width - 2 * x
        spacing: embed.ui.gap8
        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: embed.descriptor.target ? embed.descriptor.target.split("/").pop().replace(/\.base$/i, "") : qsTr("Base")
            color: embed.ui.text
            font.family: embed.ui.uiFont
            font.pixelSize: embed.ui.title
            font.weight: Font.DemiBold
            textFormat: Text.PlainText
            elide: Text.ElideRight
            MouseArea {
                anchors.fill: parent
                enabled: !embed.reading
                cursorShape: Qt.IBeamCursor
                onClicked: embed.editSource()
            }
        }
        HomePill {
            id: switcher
            objectName: "baseEmbedViews"
            ui: embed.ui
            visible: base.views.length > 1
            Layout.maximumWidth: Math.min(ui.s(158), header.width * 0.35)
            text: base.viewSpec.name || qsTr("View")
            symbol: "chevron-down"
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
            onClicked: views.popup(switcher, 0, height + ui.gap4)
            IslandMenu {
                id: views
                ui: embed.ui
                Instantiator {
                    model: switcher.visible ? base.views : []
                    delegate: IslandMenuItem {
                        required property int index
                        required property var modelData
                        ui: embed.ui
                        text: modelData.name
                        checkable: true
                        checked: base.viewIndex === index
                        onTriggered: base.viewIndex = index
                    }
                    onObjectAdded: (index, item) => views.insertItem(index, item)
                    onObjectRemoved: (index, item) => views.removeItem(item)
                }
            }
        }
        Text {
            visible: !embed.failure
            text: results.countText
            color: embed.ui.muted
            font.family: embed.ui.uiFont
            font.pixelSize: embed.ui.small
            font.features: embed.ui.tabularNumbers
        }
        HomePill {
            objectName: "openBase"
            ui: embed.ui
            visible: !!embed.path
            text: qsTr("Open")
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
            onClicked: embed.host.workspace.openFile(base.source)
        }
    }

    Text {
        id: message
        visible: !embed.hasResults
        x: embed.ui.gap12
        y: header.y + header.height + embed.ui.gap8
        width: parent.width - 2 * x
        text: embed.failure || qsTr("No notes match this view.")
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        maximumLineCount: 3
        elide: Text.ElideRight
        color: embed.failure ? embed.ui.danger : embed.ui.muted
        font.family: embed.ui.uiFont
        font.pixelSize: embed.ui.body
        bottomPadding: embed.ui.gap4
        MouseArea {
            anchors.fill: parent
            enabled: !embed.reading
            cursorShape: Qt.IBeamCursor
            onClicked: embed.editSource()
        }
    }
    BaseResults {
        id: results
        visible: embed.hasResults
        x: 1
        y: message.y
        width: parent.width - 2
        ui: embed.ui
        host: embed.host
        view: base
        embedded: true
    }
}
