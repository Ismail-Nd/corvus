import QtQuick
import QtQuick.Controls

MenuSeparator {
    id: sep
    required property var ui
    topPadding: ui.gap4
    bottomPadding: ui.gap4
    leftPadding: ui.gap8
    rightPadding: ui.gap8
    contentItem: Rectangle { implicitHeight: 1; color: sep.ui.hairline }
}
