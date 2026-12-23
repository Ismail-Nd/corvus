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
        // A year of days is one stop: the arrows go by day and by week.
        property int cursor: -1
        readonly property int last: {
            const days = card.stats.days || []
            let i = days.length - 1
            while (i > 0 && days[i].future) --i
            return i
        }
        activeFocusOnTab: last >= 0 || activeFocus
        Accessible.role: Accessible.List
        Accessible.name: card.heading
        onActiveFocusChanged: if (activeFocus) go(cursor < 0 ? last : cursor)
        function go(to) {
            cursor = Math.max(0, Math.min(last, to))
            const cell = cells.itemAt(cursor)
            if (cell) Accessible.announce(cell.words)
        }
        Keys.onPressed: event => {
            const by = { [Qt.Key_Left]: -7, [Qt.Key_Right]: 7, [Qt.Key_Up]: -1, [Qt.Key_Down]: 1 }[event.key]
            if (by) go(cursor + by)
            else if ([Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].includes(event.key)) cells.itemAt(cursor).open()
            else return
            event.accepted = true
        }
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
            id: cells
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
                readonly property bool keyed: chart.activeFocus && chart.cursor === index
                readonly property string words: qsTr("%n words", "", modelData.words) + " · " + qsTr("%n notes edited", "", modelData.edits)
                                                + " · " + Qt.formatDate(modelData.date, "ddd d MMM")
                Accessible.role: Accessible.ListItem
                Accessible.name: words
                Accessible.focused: keyed
                Accessible.onPressAction: open()
                border.width: keyed ? 2 : hover.hovered ? 1 : 0
                border.color: card.ui.text
                Caption {
                    visible: cell.modelData.date.getDate() === 1 && !cell.modelData.future
                    x: Math.min(0, chart.width - cell.x - implicitWidth)
                    y: -cell.y
                    text: Qt.formatDate(cell.modelData.date, "MMM")
                }
                HoverHandler { id: hover; enabled: !cell.modelData.future; cursorShape: Qt.PointingHandCursor }
                ToolTip.visible: hover.hovered || keyed
                ToolTip.text: words
                TapHandler {
                    enabled: !cell.modelData.future
                    onTapped: cell.open()
                }
                function open() {
                    if (modelData.future) return
                    const day = modelData.iso
                    const path = card.home.library.existingDaily(day)
                    if (path) card.home.library.openNote(path)
                    else {
                        edits.rows = card.home.worker.edits(day)
                        const pos = mapToItem(card, 0, height)
                        edits.x = Math.max(0, Math.min(pos.x, card.width - edits.width))
                        edits.y = pos.y
                        edits.open()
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
