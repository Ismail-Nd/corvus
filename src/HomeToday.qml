pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Shapes

HomeCard {
    id: card
    required property var home
    property int dailyGoal: Number(home.document.uiState("home/dailyGoal", 0))
    readonly property int goal: dailyGoal || home.host.goals.sessionGoal
    readonly property var week: home.stats.week || []
    readonly property int words: home.stats.today || 0
    heading: qsTr("Today")
    icon: "callout-zap"
    RowLayout {
        width: parent.width
        spacing: card.ui.gap12
        Item {
            implicitWidth: card.ui.s(62); implicitHeight: implicitWidth
            Shape {
                anchors.fill: parent
                ShapePath {
                    fillColor: card.ui.fill(0)
                    strokeWidth: card.ui.s(6)
                    strokeColor: card.ui.ink(.14)
                    PathAngleArc { centerX: card.ui.s(31); centerY: centerX; radiusX: centerX - card.ui.gap4; radiusY: radiusX; sweepAngle: 360 }
                }
                ShapePath {
                    fillColor: card.ui.fill(0)
                    strokeWidth: card.ui.s(6); capStyle: ShapePath.RoundCap
                    strokeColor: card.ui.accent
                    PathAngleArc {
                        centerX: card.ui.s(31); centerY: centerX; radiusX: centerX - card.ui.gap4; radiusY: radiusX
                        startAngle: -90
                        sweepAngle: card.goal ? Math.min(1, card.words/card.goal)*360 : 0
                    }
                }
            }
            OutlineIcon { anchors.centerIn: parent; name: "edit"; color: card.ui.accent }
            AbstractButton {
                anchors.fill: parent
                hoverEnabled: true
                Accessible.name: qsTr("Daily word goal")
                ToolTip.visible: hovered
                ToolTip.text: Accessible.name
                onClicked: {
                    target.text = card.dailyGoal ? String(card.dailyGoal) : ""
                    popup.open()
                    target.forceActiveFocus()
                }
                Popup {
                    id: popup
                    y: parent.height
                    padding: card.ui.gap12
                    background: Island { ui: card.ui; color: ui.floating }
                    contentItem: RowLayout {
                        TextField {
                            id: target
                            placeholderText: qsTr("Daily word goal")
                            validator: IntValidator { bottom: 0; top: 999999 }
                            onAccepted: apply.click()
                        }
                        HomePill {
                            id: apply
                            ui: card.ui
                            text: target.text ? qsTr("Set") : qsTr("Clear")
                            onClicked: {
                                card.dailyGoal = Number(target.text)
                                card.home.document.setUiState("home/dailyGoal", card.dailyGoal)
                                popup.close()
                            }
                        }
                    }
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: card.ui.gap2
            Text {
                Layout.fillWidth: true; elide: Text.ElideRight
                text: card.home.number(card.words)
                color: card.ui.text; font.family: card.ui.uiFont; font.pixelSize: card.ui.s(24); font.weight: Font.DemiBold
            }
            Text {
                Layout.fillWidth: true; elide: Text.ElideRight
                text: card.goal ? qsTr("of %1 words").arg(card.home.number(card.goal)) : qsTr("Words written")
                color: card.ui.muted; font.family: card.ui.uiFont; font.pixelSize: card.ui.small
            }
        }
    }
    Text {
        text: qsTr("%1 words this week").arg(card.home.number(card.week.reduce((a,b) => a+b, 0)))
        color: card.ui.muted; font.family: card.ui.uiFont; font.pixelSize: card.ui.small
    }
    Row {
        width: parent.width
        Repeater {
            model: card.week
            Item {
                required property int index
                required property int modelData
                width: parent.width/7; height: card.ui.s(56)
                Rectangle {
                    anchors.bottom: day.top; anchors.bottomMargin: card.ui.gap4
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width * .58; radius: card.ui.gap4
                    height: Math.max(card.ui.gap4, card.ui.s(36)*parent.modelData/Math.max(1,...card.week))
                    color: parent.modelData ? card.ui.withAlpha(card.ui.accent, .78) : card.ui.chip
                }
                Text {
                    id: day
                    anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                    text: Qt.locale().dayName((parent.index+1)%7, Locale.NarrowFormat)
                    color: card.ui.muted; font.family: card.ui.uiFont; font.pixelSize: card.ui.caption
                }
            }
        }
    }
}
