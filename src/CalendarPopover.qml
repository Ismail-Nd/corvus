import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: calendar
    objectName: "dailyCalendar"
    required property var ui
    required property var library
    required property var workspace
    signal settingsRequested()

    parent: Overlay.overlay
    focus: true
    padding: ui.gap12
    width: ui.s(32) * 7 + 2 * padding
    height: content.implicitHeight + 2 * padding
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    enter: Transition {}
    exit: Transition {}
    background: Rectangle {
        color: calendar.ui.floating
        radius: calendar.ui.radiusCard
        border.color: calendar.ui.outline
    }

    property date today: new Date()
    property date selected: today
    readonly property int year: selected.getFullYear()
    readonly property int month: selected.getMonth()
    readonly property var localeInfo: {
        const language = typeof translator !== "undefined" ? translator.language : "";
        return Qt.locale();
    }
    readonly property int first: localeInfo.firstDayOfWeek % 7
    readonly property int offset: (new Date(year, month, 1).getDay() - first + 7) % 7
    property var days: []
    function updateDays() {
        if (visible && library) days = library.dailyDays(year, month + 1);
    }
    onMonthChanged: updateDays()
    onYearChanged: updateDays()
    Connections {
        target: calendar.library
        function onIndexChanged() { calendar.updateDays(); }
    }
    Connections {
        target: calendar.workspace
        function onTemplateSettingsChanged() { calendar.updateDays(); }
    }
    function show(anchor) {
        today = new Date();
        selected = today;
        if (anchor && anchor.visible) {
            const rtl = Qt.application.layoutDirection === Qt.RightToLeft;
            const point = anchor.mapToItem(parent, rtl ? 0 : anchor.width, 0);
            x = Math.max(ui.gap8, Math.min(parent.width - width - ui.gap8, rtl ? point.x : point.x - width));
            y = Math.max(ui.gap8, point.y - height - ui.gap4);
        } else {
            x = Math.round((parent.width - width) / 2);
            y = Math.round((parent.height - height) / 2);
        }
        open();
    }
    onOpened: { updateDays(); content.forceActiveFocus(); }

    function shiftMonth(delta) {
        const last = new Date(year, month + delta + 1, 0).getDate();
        selected = new Date(year, month + delta, Math.min(last, selected.getDate()), 12);
    }
    function choose(day) {
        close();
        library.openDailyDate(day);
    }

    contentItem: Column {
        id: content
        spacing: calendar.ui.gap4
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        Keys.onPressed: function(event) {
            const rtl = Qt.application.layoutDirection === Qt.RightToLeft;
            let delta = 0;
            switch (event.key) {
            case Qt.Key_Left: delta = rtl ? 1 : -1; break;
            case Qt.Key_Right: delta = rtl ? -1 : 1; break;
            case Qt.Key_Up: delta = -7; break;
            case Qt.Key_Down: delta = 7; break;
            case Qt.Key_PageUp: calendar.shiftMonth(-1); break;
            case Qt.Key_PageDown: calendar.shiftMonth(1); break;
            case Qt.Key_Home: calendar.selected = calendar.today; break;
            case Qt.Key_Return: case Qt.Key_Enter: case Qt.Key_Space: calendar.choose(calendar.selected); break;
            default: return;
            }
            if (delta) calendar.selected = new Date(calendar.year, calendar.month, calendar.selected.getDate() + delta, 12);
            event.accepted = true;
        }
        RowLayout {
            width: parent.width
            height: calendar.ui.rowHeight
            spacing: calendar.ui.gap4
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: calendar.selected.toLocaleDateString(calendar.localeInfo, "MMMM yyyy")
                font.family: calendar.ui.uiFont
                font.pixelSize: calendar.ui.body
                font.weight: Font.DemiBold
                color: calendar.ui.text
            }
            Repeater {
                model: [-1, 1]
                delegate: OutlineIconButton {
                    required property int modelData
                    iconColor: calendar.ui.text
                    iconName: (modelData < 0) !== (Qt.application.layoutDirection === Qt.RightToLeft)
                              ? "chevron-left" : "chevron-right"
                    tooltip: modelData < 0 ? qsTr("Previous month") : qsTr("Next month")
                    iconSize: calendar.ui.smallIconSize
                    radius: calendar.ui.radiusSmall
                    onClicked: calendar.shiftMonth(modelData)
                }
            }
        }
        Grid {
            columns: 7
            Repeater {
                model: 7
                delegate: Label {
                    required property int index
                    width: calendar.ui.s(32)
                    height: calendar.ui.s(24)
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    color: calendar.ui.muted
                    font.family: calendar.ui.uiFont
                    font.pixelSize: calendar.ui.caption
                    text: calendar.localeInfo.dayName((calendar.first + index) % 7, Locale.ShortFormat)
                    elide: Text.ElideRight
                }
            }
            Repeater {
                model: 42
                delegate: Rectangle {
                    id: cell
                    required property int index
                    readonly property date day: new Date(calendar.year, calendar.month, index + 1 - calendar.offset, 12)
                    readonly property bool inMonth: day.getMonth() === calendar.month
                    readonly property bool chosen: inMonth && day.getDate() === calendar.selected.getDate()
                    readonly property bool isToday: day.toDateString() === calendar.today.toDateString()
                    readonly property bool written: inMonth && calendar.days.includes(day.getDate())
                    Accessible.role: Accessible.Button
                    Accessible.name: day.toLocaleDateString(calendar.localeInfo, Locale.LongFormat)
                    Accessible.description: written ? qsTr("Has a note") : ""
                    Accessible.selected: chosen
                    Accessible.onPressAction: calendar.choose(day)
                    onChosenChanged: if (chosen && calendar.opened)
                        Accessible.announce(Accessible.name + (written ? ". " + Accessible.description : ""))
                    objectName: "calendarDay:" + Qt.formatDate(day, "yyyy-MM-dd")
                    width: calendar.ui.s(32)
                    height: calendar.ui.rowHeight
                    radius: calendar.ui.radiusSmall
                    color: chosen ? calendar.ui.selection : hit.containsMouse ? calendar.ui.hover : "transparent"
                    border.width: chosen ? 1 : 0
                    border.color: calendar.ui.selectionOutline
                    Label {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -calendar.ui.s(1)
                        text: cell.day.getDate().toLocaleString(calendar.localeInfo, 'f', 0)
                        color: cell.isToday ? calendar.ui.accent : cell.inMonth ? calendar.ui.text : calendar.ui.muted
                        font.family: calendar.ui.uiFont
                        font.pixelSize: calendar.ui.small
                        font.weight: cell.isToday ? Font.Bold : Font.Normal
                        font.features: calendar.ui.tabularNumbers
                    }
                    Rectangle {
                        objectName: "dailyDot"
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: calendar.ui.gap2
                        width: calendar.ui.s(3); height: width; radius: width / 2
                        color: calendar.ui.accent
                        visible: cell.written
                    }
                    MouseArea {
                        id: hit
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: calendar.choose(cell.day)
                    }
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: calendar.ui.hairline }
        RowLayout {
            width: parent.width
            spacing: calendar.ui.gap4
            DialogButton {
                Layout.fillWidth: true
                ui: calendar.ui
                text: qsTr("Open today's note")
                onClicked: calendar.choose(calendar.today)
            }
            OutlineIconButton {
                objectName: "dailySettingsButton"
                iconName: "settings"
                iconSize: calendar.ui.iconSize
                implicitWidth: calendar.ui.iconButton; implicitHeight: calendar.ui.iconButton
                iconColor: calendar.ui.text
                radius: calendar.ui.radiusSmall
                tooltip: qsTr("Daily note settings")
                onClicked: { calendar.close(); calendar.settingsRequested(); }
            }
        }
    }
}
