pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Corvus.Editor 1.0

FocusScope {
    id: pageRoot
    objectName: "homePane"
    required property var document
    required property int index
    required property string referenceKind
    required property var ui
    required property var host
    readonly property var backend: document
    readonly property var textEdit: null
    readonly property bool pdf: false
    readonly property bool ready: false
    readonly property var library: host.library
    readonly property var worker: library ? library.homeStats() : null
    readonly property var stats: worker ? worker.summary : ({})
    readonly property bool loading: !!library && (stats.notes === undefined || (!stats.notes && (library.indexing || library.noteCount > 0)))
    readonly property bool welcome: !loading && !stats.notes
    readonly property bool wide: board.width >= ui.s(904)
    readonly property int columns: wide ? 3 : board.width >= ui.s(540) ? 2 : 1
    property date now: new Date()
    property var hiddenCards: document.uiState("home/hidden", "").split(",")
    readonly property var names: [qsTr("Overview"), qsTr("Writing activity"), qsTr("Today"),
        qsTr("Continue where you left off"), qsTr("Open tasks"), qsTr("Reading"),
        qsTr("Vault at a glance"), qsTr("Tags"), qsTr("On this day"), qsTr("Bookmarks")]
    function shown(i) { return !hiddenCards.includes(String(i)) }
    function toggle(i) {
        hiddenCards = shown(i) ? hiddenCards.concat([String(i)]) : hiddenCards.filter(x => x !== String(i))
        document.setUiState("home/hidden", hiddenCards.join(","))
    }
    function number(n) { return (n || 0).toLocaleString(Qt.locale(), 'f', 0) }
    function relative(date) {
        const mins = Math.floor((now - date)/60000)
        if (mins < 1) return qsTr("Just now")
        if (mins < 60) return qsTr("%n min ago", "", mins)
        if (mins < 1440) return qsTr("%n h ago", "", Math.floor(mins/60))
        return qsTr("%n d ago", "", Math.floor(mins/1440))
    }
    function requestClose() { host.finishTabClose(index) }
    function focusEditor() { forceActiveFocus() }
    function savePosition() {}
    function zoom(id) {
        if (id === "bigger") document.increaseTextSize()
        else if (id === "smaller") document.decreaseTextSize()
        else document.resetTextSize()
    }
    function update() {
        if (!visible || !worker) return
        now = new Date()
        worker.refresh()
    }
    Connections {
        target: pageRoot.visible ? pageRoot.library : null
        function onIndexChanged() { pageRoot.worker.refresh() }
    }
    Component.onCompleted: update()
    onVisibleChanged: update()
    Timer {
        interval: 60000; repeat: true; running: pageRoot.visible
        onTriggered: {
            const next = new Date()
            if (next.getDate() !== pageRoot.now.getDate()) pageRoot.worker?.refresh()
            pageRoot.now = next
        }
    }
    component LabelText: Text {
        color: pageRoot.ui.text; font.family: pageRoot.ui.uiFont; font.pixelSize: pageRoot.ui.body
        textFormat: Text.PlainText; elide: Text.ElideRight
    }
    component Detail: LabelText { color: pageRoot.ui.muted; font.pixelSize: pageRoot.ui.small }
    component Pill: HomePill { ui: pageRoot.ui }
    component Card: HomeCard {
        required property int slotId
        ui: pageRoot.ui
        heading: pageRoot.names[slotId]
        visible: pageRoot.shown(slotId)
    }
    // Only instantiate visible entries in potentially long reading and anniversary lists.
    component Entries: ListView {
        required property int rowSize
        width: parent.width
        height: Math.min(4, count) * rowSize
        interactive: count > 4
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
    }
    component Line: AbstractButton {
        width: parent.width
        hoverEnabled: true
        background: Rectangle { radius: pageRoot.ui.gap8; color: parent.hovered ? pageRoot.ui.hover : pageRoot.ui.fill(0) }
    }
    Flickable {
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: board.height + pageRoot.ui.gap24
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        Column {
            id: board
            width: Math.min(parent.width, pageRoot.ui.s(1100))
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: pageRoot.ui.gap12
            Repeater {
                model: pageRoot.loading ? 3 : 0
                Island {
                    required property int index
                    ui: pageRoot.ui; width: board.width; height: ui.s(190)
                    Column {
                        x: pageRoot.ui.gap24; y: x; spacing: pageRoot.ui.gap16
                        Repeater {
                            model: [.3,.68,.51]
                            Rectangle {
                                required property real modelData
                                width: board.width*modelData; height: pageRoot.ui.gap16
                                color: pageRoot.ui.chip; radius: height/2
                            }
                        }
                    }
                }
            }
            Island {
                id: hero
                objectName: "homeHero"
                readonly property bool bloom: ui.bloom
                readonly property bool stacked: bloom && width < ui.s(660)
                readonly property real stackedHeight: Math.min(width * .78, ui.s(240))
                ui: pageRoot.ui
                width: board.width
                visible: !pageRoot.loading && (pageRoot.welcome || pageRoot.shown(0))
                height: Math.max(intro.implicitHeight + 2*intro.y + (stacked ? stackedHeight : 0),
                                 bloom ? ui.s(pageRoot.welcome ? 342 : 270) : 0)
                Image {
                    id: flower
                    objectName: "bloomFlower"
                    visible: hero.bloom
                    source: visible ? "qrc:/themes/bloom.png" : ""
                    asynchronous: true
                    mipmap: true
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    width: hero.stacked ? parent.width : parent.width * .48
                    height: hero.stacked ? hero.stackedHeight : parent.height - hero.ui.gap8
                    fillMode: Image.PreserveAspectFit
                    verticalAlignment: Image.AlignBottom
                }
                Image {
                    anchors.fill: parent
                    anchors.margins: 1
                    asynchronous: true
                    sourceSize: Qt.size(width, height)
                    visible: !hero.bloom
                    source: hero.bloom ? "" : Covers.source({"cover":"preset:corvus","cover-grain":.16,"roundBottom":true}, "", pageRoot.ui.accent, 0, pageRoot.ui.islandRadius)
                    opacity: .72
                }
                Rectangle {
                    anchors.fill: parent
                    visible: !hero.bloom
                    radius: pageRoot.ui.islandRadius
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: pageRoot.ui.islandFill }
                        GradientStop { position: .45; color: pageRoot.ui.withAlpha(pageRoot.ui.islandFill, .85) }
                        GradientStop { position: 1; color: pageRoot.ui.withAlpha(pageRoot.ui.islandFill, .06) }
                    }
                }
                Column {
                    id: intro
                    x: hero.bloom && !hero.stacked ? pageRoot.ui.s(36) : pageRoot.ui.gap24
                    y: x
                    width: hero.bloom && !hero.stacked ? parent.width - flower.width - x : parent.width - 2*x
                    spacing: pageRoot.ui.gap6
                    Detail {
                        text: Qt.formatDate(pageRoot.now, "dddd, d MMMM yyyy")
                        font.weight: Font.Medium
                    }
                    LabelText {
                        objectName: "homeGreeting"
                        width: parent.width
                        text: pageRoot.welcome ? qsTr("Welcome to Corvus") : pageRoot.now.getHours() < 12 ? qsTr("Good morning")
                            : pageRoot.now.getHours() < 18 ? qsTr("Good afternoon") : qsTr("Good evening")
                        font.family: pageRoot.ui.headingFont
                        font.pixelSize: pageRoot.ui.s(hero.bloom ? 42 : 30)
                        font.letterSpacing: hero.bloom ? -1 : 0
                        font.weight: Font.DemiBold
                        wrapMode: hero.bloom ? Text.WordWrap : Text.NoWrap
                    }
                    LabelText {
                        width: parent.width
                        color: hero.bloom ? pageRoot.ui.muted : pageRoot.ui.ink(.8)
                        wrapMode: hero.bloom ? Text.WordWrap : Text.NoWrap
                        text: pageRoot.welcome ? qsTr("Choose a folder or start your first note.")
                            : qsTr("%n words today", "", pageRoot.stats.today || 0) + "  ·  " + qsTr("%n-day streak", "", pageRoot.stats.streak || 0)
                    }
                    Item { width: 1; height: hero.bloom ? pageRoot.ui.gap12 : pageRoot.ui.gap4 }
                    Flow {
                        width: parent.width; spacing: pageRoot.ui.gap8
                        Pill {
                            objectName: "homeChooseFolder"
                            visible: pageRoot.welcome; primary: true; symbol: "folder"
                            text: qsTr("Choose a notes folder"); onClicked: pageRoot.host.runCommand("choose-folder")
                        }
                        Pill {
                            text: qsTr("New note"); symbol: "plus"; primary: !pageRoot.welcome
                            onClicked: pageRoot.host.runCommand(pageRoot.library?.rootPath ? "new-note" : "new-tab")
                        }
                        Pill { visible: !pageRoot.welcome; text: qsTr("Today's note"); symbol: "calendar"; onClicked: pageRoot.host.runCommand("daily") }
                        Pill { visible: !pageRoot.welcome; text: qsTr("Open reference…"); symbol: "pdf"; onClicked: pageRoot.host.runCommand("reference") }
                        Pill { visible: !pageRoot.welcome; text: qsTr("Search"); symbol: "search"; onClicked: pageRoot.host.runCommand("search-notes") }
                    }
                }
            }
            GridLayout {
                width: board.width
                visible: !pageRoot.welcome && !pageRoot.loading
                columns: pageRoot.columns
                uniformCellWidths: true
                rowSpacing: pageRoot.ui.gap12; columnSpacing: pageRoot.ui.gap12
                HomeActivity {
                    ui: pageRoot.ui; home: pageRoot
                    visible: pageRoot.shown(1)
                    Layout.columnSpan: pageRoot.wide && pageRoot.shown(2) ? 2 : pageRoot.columns
                    Layout.preferredWidth: Layout.columnSpan
                }
                HomeToday { ui: pageRoot.ui; home: pageRoot; visible: pageRoot.shown(2) }
                Card {
                    slotId: 3; icon: "clock"
                    Column {
                        width: parent.width; spacing: pageRoot.ui.gap6
                        Repeater {
                            model: pageRoot.stats.recent || []
                            Line {
                                id: recent
                                required property var modelData
                                onClicked: pageRoot.host.workspace.openFile(modelData.url)
                                contentItem: RowLayout {
                                    spacing: pageRoot.ui.gap8
                                    Item {
                                        implicitWidth: pageRoot.ui.s(34); implicitHeight: implicitWidth
                                        Image {
                                            id: thumb
                                            anchors.fill: parent; asynchronous: true
                                            sourceSize: Qt.size(width,height)
                                            source: Covers.swatch(pageRoot.library, recent.modelData.path, pageRoot.ui.accent, pageRoot.ui.appearance?.hue || 210)
                                        }
                                        OutlineIcon { visible: !thumb.source.toString(); anchors.centerIn: parent; name: "file"; color: pageRoot.ui.muted }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: pageRoot.ui.gap2
                                        RowLayout {
                                            Layout.fillWidth: true
                                            LabelText { Layout.fillWidth: true; text: recent.modelData.title; font.weight: Font.Medium }
                                            Detail { text: pageRoot.relative(recent.modelData.modified); font.pixelSize: pageRoot.ui.caption }
                                        }
                                        Detail { Layout.fillWidth: true; text: recent.modelData.excerpt || recent.modelData.path.split("/").pop() }
                                    }
                                }
                            }
                        }
                    }
                }
                Card {
                    slotId: 4; icon: "task"
                    Detail { visible: !pageRoot.stats.taskCount; text: qsTr("All caught up") }
                    Column {
                        width: parent.width; spacing: pageRoot.ui.gap6
                        Repeater {
                            model: pageRoot.stats.tasks || []
                            RowLayout {
                                id: task
                                required property var modelData
                                width: parent.width
                                spacing: pageRoot.ui.gap8
                                AbstractButton {
                                    id: check
                                    objectName: "homeTaskCheck"
                                    enabled: !checked
                                    Accessible.name: task.modelData.task
                                    implicitWidth: pageRoot.ui.s(22); implicitHeight: implicitWidth
                                    hoverEnabled: true
                                    background: Rectangle {
                                        anchors.centerIn: parent
                                        width: pageRoot.ui.s(16); height: width; radius: pageRoot.ui.gap4
                                        color: check.checked ? pageRoot.ui.accent : pageRoot.ui.chip
                                        border.color: check.hovered ? pageRoot.ui.accent : pageRoot.ui.faint
                                    }
                                    onClicked: {
                                        const row = task.modelData
                                        if (pageRoot.library.completeTask(row.path, row.position, row.line)) checked = true
                                        else {
                                            pageRoot.host.showToast(qsTr("Task changed. Refreshing notes…"))
                                            pageRoot.library.refresh()
                                        }
                                    }
                                }
                                Line {
                                    Layout.fillWidth: true
                                    onClicked: pageRoot.host.openAt(task.modelData.url, task.modelData.position)
                                    contentItem: ColumnLayout {
                                        spacing: pageRoot.ui.gap2
                                        LabelText { Layout.fillWidth: true; text: task.modelData.task; font.strikeout: check.checked }
                                        Detail { Layout.fillWidth: true; text: task.modelData.title }
                                    }
                                }
                            }
                        }
                    }
                    Detail { visible: pageRoot.stats.taskCount > 8; text: qsTr("%n more", "", Math.max(0,(pageRoot.stats.taskCount || 0)-8)) }
                }
                Card {
                    slotId: 5; icon: "pdf"
                    Detail { visible: !pageRoot.stats.reading?.length; text: qsTr("Add a PDF source to a note to track it here."); wrapMode: Text.Wrap; width: parent.width }
                    Entries {
                        rowSize: pageRoot.ui.s(65)
                        model: pageRoot.stats.reading || []
                        delegate: Line {
                            id: paper
                            height: ListView.view.rowSize
                            objectName: "homePaper"
                            required property var modelData
                            onClicked: {
                                pageRoot.host.workspace.openFile(modelData.url)
                                pageRoot.host.workspace.openReference(modelData.source, false)
                            }
                            contentItem: ColumnLayout {
                                spacing: pageRoot.ui.gap6
                                RowLayout {
                                    Layout.fillWidth: true
                                    LabelText { Layout.fillWidth: true; text: paper.modelData.paper; font.weight: Font.Medium }
                                    Detail { text: qsTr("p. %1 / %2").arg(paper.modelData.page).arg(paper.modelData.pages || "—") }
                                }
                                // The note the paper belongs to, under its name and above its bar,
                                // so each paper reads as one group.
                                Detail {
                                    Layout.fillWidth: true; Layout.topMargin: -pageRoot.ui.gap4
                                    text: qsTr("in %1").arg(paper.modelData.title); elide: Text.ElideRight
                                }
                                Rectangle {
                                    Layout.fillWidth: true; implicitHeight: pageRoot.ui.gap4
                                    radius: height/2; color: pageRoot.ui.chip
                                    Rectangle {
                                        width: parent.width * Math.min(1, paper.modelData.page / (paper.modelData.pages || Infinity))
                                        height: parent.height; radius: height/2; color: pageRoot.ui.accent
                                    }
                                }
                            }
                        }
                    }
                }
                Card {
                    slotId: 6; icon: "folder"
                    Column {
                        width: parent.width; spacing: pageRoot.ui.gap6
                        Repeater {
                            model: [[qsTr("Notes"),"notes"],[qsTr("Words"),"words"],[qsTr("Links"),"links"],
                                    [qsTr("Tags"),"tagCount"],[qsTr("Attachments"),"attachments"]]
                            RowLayout {
                                required property var modelData
                                width: parent.width
                                Detail { Layout.fillWidth: true; text: parent.modelData[0] }
                                LabelText { text: pageRoot.number(pageRoot.stats[parent.modelData[1]]) }
                            }
                        }
                    }
                    // Each count opens the notes behind it in the search view.
                    Flow {
                        width: parent.width; spacing: pageRoot.ui.gap6
                        Repeater {
                            model: [[qsTr("%n orphan notes", "", pageRoot.stats.orphans || 0), "is:orphan", "homeOrphans"],
                                    [qsTr("%n unresolved links", "", pageRoot.stats.unresolved || 0), "is:unresolved", "homeUnresolved"]]
                            Pill {
                                required property var modelData
                                objectName: modelData[2]
                                text: modelData[0]
                                onClicked: pageRoot.host.searchVault(modelData[1])
                            }
                        }
                    }
                }
                Card {
                    slotId: 7; icon: "tag"
                    Detail { visible: !pageRoot.stats.tagCount; text: qsTr("No tags yet") }
                    Flow {
                        width: parent.width; spacing: pageRoot.ui.gap6
                        Repeater {
                            model: pageRoot.stats.tags || []
                            Pill {
                                required property var modelData
                                width: Math.min(implicitWidth, parent.width)
                                text: "#" + modelData.tag + "  " + modelData.count
                                size: pageRoot.ui.caption + Math.round(pageRoot.ui.gap4 * modelData.count / pageRoot.stats.tags[0].count)
                                onClicked: pageRoot.host.homeTag(modelData.tag)
                            }
                        }
                    }
                }
                Card {
                    slotId: 8; icon: "calendar"
                    visible: pageRoot.shown(8) && !!pageRoot.stats.memories?.length
                    Entries {
                        rowSize: pageRoot.ui.rowHeight
                        model: pageRoot.stats.memories || []
                        delegate: Line {
                            height: ListView.view.rowSize
                            required property var modelData
                            contentItem: LabelText { text: parent.modelData.title + "  ·  " + Qt.formatDate(parent.modelData.date, "d MMM yyyy") }
                            onClicked: pageRoot.host.workspace.openFile(modelData.url)
                        }
                    }
                }
                Card {
                    slotId: 9; icon: "star"
                    Detail { visible: !pageRoot.library?.pinned.count; text: qsTr("Pin a note to keep it here.") }
                    Flow {
                        width: parent.width; spacing: pageRoot.ui.gap6
                        Repeater {
                            model: pageRoot.library?.pinned || null
                            Pill {
                                required property string title
                                required property url url
                                width: Math.min(implicitWidth, parent.width)
                                text: title; symbol: "pin"
                                onClicked: pageRoot.host.workspace.openFile(url)
                            }
                        }
                    }
                }
            }
            Pill {
                visible: !pageRoot.loading && !pageRoot.welcome
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Customize"); symbol: "settings"
                onClicked: customize.open()
                Popup {
                    id: customize
                    x: (parent.width-width)/2; y: -height-pageRoot.ui.gap6
                    padding: pageRoot.ui.gap16
                    background: Island { ui: pageRoot.ui; color: ui.floating }
                    contentItem: ColumnLayout {
                        spacing: pageRoot.ui.gap8
                        Repeater {
                            model: pageRoot.names
                            RowLayout {
                                required property string modelData
                                required property int index
                                LabelText { Layout.fillWidth: true; text: parent.modelData }
                                SettingsSwitch {
                                    ui: pageRoot.ui; checked: pageRoot.shown(parent.index)
                                    onToggled: pageRoot.toggle(parent.index)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
