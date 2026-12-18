pragma ComponentBehavior: Bound
import QtQuick
import Corvus.Editor 1.0

Flow {
    id: strip
    objectName: "connectionsStrip"
    required property var pane
    readonly property var ui: pane.ui
    readonly property url noteUrl: pane.backend.fileUrl
    spacing: ui.gap6
    height: implicitHeight
    layoutDirection: Qt.application.layoutDirection

    // Hide inactive tabs from the index workload, and coalesce changes from
    // the watcher before asking for mentions in the new snapshot.
    function schedule() {
        if (visible && noteUrl.toString()) refresh.restart()
        else {
            refresh.stop()
            results.refresh(null, "")
        }
    }
    onNoteUrlChanged: schedule()
    onVisibleChanged: schedule()
    Component.onCompleted: schedule()
    Connections {
        target: strip.pane.library
        function onIndexChanged() { strip.schedule() }
    }
    Timer {
        id: refresh
        interval: 100
        onTriggered: results.refresh(strip.pane.library, strip.noteUrl)
    }
    NoteConnections { id: results }
    Repeater {
        model: results.rows
        delegate: PillCard {
            required property var modelData
            pane: strip.pane
            note: modelData
            maximumWidth: strip.width
        }
    }
}
