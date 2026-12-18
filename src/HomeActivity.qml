pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

HomeCard {
    id: card
    required property var home
    readonly property var stats: home.stats
    heading: qsTr("Writing activity")
    icon: "calendar"
    component Caption: Text {
        font.family: card.ui.uiFont; font.pixelSize: card.ui.caption; color: card.ui.muted
        elide: Text.ElideRight
    }
    Item {
        id: chart
        width: parent.width
        readonly property real margin: card.ui.s(31)
        readonly property real step: Math.max(1, (width - margin) / 53)
        readonly property real pitch: Math.min(card.ui.s(15), step)
        height: card.ui.s(20) + pitch * 7
        Repeater {
            model: [1, 3, 5]
            Caption {
                required property int modelData
                x: 0; y: card.ui.s(20) + chart.pitch * (modelData - .5) - height/2
                text: Qt.locale().dayName(modelData, Locale.ShortFormat)
                width: chart.margin
            }
        }
        Repeater {
            model: card.stats.days || []
            Rectangle {
                id: cell
                required property int index
                required property var modelData
                x: chart.margin + Math.floor(index / 7) * chart.step
                y: card.ui.s(20) + index % 7 * chart.pitch
                width: Math.max(1, chart.pitch - card.ui.gap2); height: width
                radius: Math.min(width / 4, card.ui.s(3))
                color: modelData.level ? card.ui.withAlpha(card.ui.accent, [.0,.28,.51,.75,1][modelData.level]) : card.ui.chip
                opacity: modelData.future ? .25 : 1
                border.width: hover.hovered ? 1 : 0
                border.color: card.ui.text
                Caption {
                    visible: cell.modelData.date.getDate() === 1 && !cell.modelData.future
                    x: Math.min(0, chart.width - cell.x - implicitWidth)
                    y: -cell.y
                    text: Qt.formatDate(cell.modelData.date, "MMM")
                }
                HoverHandler { id: hover; enabled: !cell.modelData.future; cursorShape: Qt.PointingHandCursor }
                ToolTip.visible: hover.hovered
                ToolTip.text: qsTr("%n words", "", modelData.words) + " · " + qsTr("%n notes edited", "", modelData.edits)
                              + " · " + Qt.formatDate(modelData.date, "ddd d MMM")
                TapHandler {
                    enabled: !cell.modelData.future
                    onTapped: {
                        const day = cell.modelData.iso
                        const path = card.home.library.existingDaily(day)
                        if (path) card.home.library.openNote(path)
                        else {
                            edits.rows = card.home.worker.edits(day)
                            const pos = cell.mapToItem(card, 0, cell.height)
                            edits.x = Math.max(0, Math.min(pos.x, card.width - edits.width))
                            edits.y = pos.y
                            edits.open()
                        }
                    }
                }
            }
        }
        Popup {
            id: edits
            parent: card
            property var rows: []
            width: Math.min(card.width, card.ui.s(270))
            padding: card.ui.gap12
            background: Island { ui: card.ui; color: ui.floating }
            contentItem: ListView {
                implicitHeight: Math.min(card.ui.s(200), Math.max(1, count) * card.ui.rowHeight)
                clip: true
                model: edits.rows
                Caption { visible: !edits.rows.length; text: qsTr("No edits recorded") }
                delegate: HomePill {
                    required property var modelData
                    width: ListView.view.width; height: card.ui.rowHeight
                    ui: card.ui; text: modelData.title
                    onClicked: { edits.close(); card.home.host.workspace.openFile(modelData.url) }
                }
            }
        }
    }
    Row {
        width: parent.width
        Repeater {
            model: [[qsTr("Current streak"), qsTr("%n days", "", card.stats.streak || 0)],
                    [qsTr("Longest streak"), qsTr("%n days", "", card.stats.longest || 0)],
                    [qsTr("Words this year"), card.home.number(card.stats.yearWords)],
                    [qsTr("Most active"), card.stats.weekday ? Qt.locale().dayName(card.stats.weekday, Locale.LongFormat) : "—"]]
            Column {
                required property var modelData
                width: parent.width / 4
                spacing: card.ui.gap2
                Caption { text: parent.modelData[0]; width: parent.width }
                Caption { text: parent.modelData[1]; width: parent.width; color: card.ui.text; font.pixelSize: card.ui.title; font.weight: Font.DemiBold }
            }
        }
    }
}
