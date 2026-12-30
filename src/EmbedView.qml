import QtQuick
import QtQuick.Window
import Corvus.Editor 1.0

// Both editors keep a single selectable document. The reader reserves named
// paragraphs and the live editor reserves space in the original text layout.
Item {
    id: embeds
    required property var pane
    required property var editor
    property bool reading: false
    property string rendered: ""
    property string source: pane.viewMode === "live" ? editor.text : ""
    readonly property var ui: pane.ui
    readonly property var host: pane.hostWindow
    readonly property var found: engine.scan(source, reading)
    readonly property string masked: found.source
    property var heights: []
    property int revision: 0
    property real padding: 0
    x: editor.x
    y: editor.y
    z: 1
    width: editor.width
    height: editor.implicitHeight

    EmbedLayout { id: engine; onReflow: if (cards.count) Qt.callLater(embeds.arrange) }
    LinkPreview { id: previews; property int revision: 0; onUpdated: revision++ }
    MarkdownRenderer { id: renderer }
    Connections {
        target: embeds.pane.library
        function onIndexChanged() { embeds.revision++ }
    }
    Connections {
        target: embeds.editor
        function onContentSizeChanged() { if (cards.count) Qt.callLater(embeds.arrange) }
        function onTextChanged() { if (cards.count) Qt.callLater(embeds.arrange) }
        function onCursorPositionChanged() { if (!embeds.reading && cards.count) Qt.callLater(embeds.arrange) }
    }
    // Cards are rebuilt only when what they show changes. Typing moves the
    // lines they sit on, which only updates their spans; rebuilding them on
    // every key made pictures and embedded notes flicker.
    property var cardList: []
    property var spans: []
    property string cardKeys: "-"
    onFoundChanged: {
        const keys = found.cards.map(c => [c.target, c.anchor, c.picture || "", c.video || "", c.size || 0,
                                           c.alt || "", c.board, c.base, c.definition || ""].join("\u0001")).join("\u0002")
        if (keys !== cardKeys) {
            cardKeys = keys
            spans = found.cards
            cardList = found.cards
        } else {
            spans = found.cards
        }
        Qt.callLater(arrange)
    }
    Component.onCompleted: foundChanged()
    function decorate(html) {
        for (let i = 0; i < found.cards.length; ++i) {
            const box = '<p style="margin:0;font-size:1px;line-height:' + (heights[i] || ui.s(80))
                + 'px"><a name="embed-' + i + '">&#8203;</a></p>'
            html = html.replace(found.cards[i].marker, '</p>' + box + '<p>')
        }
        return html
    }
    function arrange() {
        let sizes = [], spaces = []
        for (let i = 0; i < cards.count; ++i) {
            const item = cards.itemAt(i)
            if (!item) continue
            const height = Math.ceil(item.height + ui.gap12)
            sizes.push(height)
            if (!reading && item.visible) spaces.push({
                start: item.span.start, end: item.span.end, base: item.base, height: height
            })
        }
        if (reading) {
            if (sizes.join() !== heights.join()) heights = sizes
        } else {
            // TextEdit caches its implicit height after layout-only format changes.
            // Invalidate that cache without touching the text or the undo stack.
            if (engine.space(editor.textDocument, spaces)) padding = padding ? 0 : 0.01
        }
        for (let j = 0; j < cards.count; ++j) {
            const card = cards.itemAt(j)
            if (!card) continue
            const pos = reading ? renderer.anchorPosition(editor.textDocument, "embed-" + j) : card.span.start
            card.y = engine.top(editor.textDocument, pos)
            card.folded = !reading && engine.hidden(editor.textDocument, pos)
        }
    }
    Repeater {
        id: cards
        model: embeds.cardList
        delegate: Rectangle {
            id: card
            objectName: embeds.reading ? "readEmbed" : "liveEmbed"
            required property var modelData
            required property int index
            // Where the card's line is now; typing above moves it without
            // rebuilding the card (and reloading its picture).
            readonly property var span: embeds.spans[index] || modelData
            // Under a folded heading, the picture folds away with its line.
            property bool folded: false
            readonly property bool base: modelData.base === true
            readonly property bool board: modelData.board === true
            readonly property string video: modelData.video || ""
            readonly property string picture: modelData.picture || ""
            // Only note embeds need an excerpt from the index.
            readonly property bool special: base || board || video !== "" || picture !== ""
            readonly property var note: {
                if (special) return {}
                embeds.revision
                const origin = embeds.pane.backend.fileUrl
                const indexed = engine.content(embeds.pane.library, origin, modelData.target, modelData.anchor, null)
                const live = indexed.url && embeds.host.bufferFor ? embeds.host.bufferFor(indexed.url) : null
                return live === null ? indexed : engine.content(embeds.pane.library, origin,
                    modelData.target, modelData.anchor, live)
            }
            readonly property bool clipped: content.implicitHeight > embeds.ui.s(196)
            property bool expanded: false
            readonly property bool collapsed: clipped && !expanded
            readonly property int pad: embeds.ui.gap16
            readonly property var page: special ? { html: "", actions: {} } : renderer.render(embeds.pane.library, note.url || embeds.pane.backend.fileUrl,
                note.text || "", { size: embeds.pane.editorFontPixelSize, width: Math.max(1, width - 2 * pad),
                    palette: embeds.ui.colors, foreground: embeds.ui.text, background: color, light: embeds.ui.light,
                    accent: embeds.ui.accent, attachments: embeds.host.attachmentsFolder || "attachments" })
            visible: embeds.reading ? embeds.rendered.includes(span.marker)
                : !folded && !embeds.pane.searchOpen && (embeds.editor.selectionEnd < span.start
                  || embeds.editor.selectionStart > span.end)
            width: embeds.width
            height: base ? database.height : board ? drawing.height : video !== "" ? player.height
                : picture !== "" ? photo.height : windowed.y + windowed.height + pad + (clipped ? embeds.ui.pillHeight : 0)
            color: picture !== "" ? "transparent" : Qt.tint(embeds.ui.islandFill, embeds.ui.fill(.045))
            radius: embeds.ui.islandRadius
            border.color: picture !== "" ? "transparent" : embeds.ui.islandBorder
            onHeightChanged: Qt.callLater(embeds.arrange)
            onVisibleChanged: Qt.callLater(embeds.arrange)

            // The hidden link under a live card would show through its border.
            Rectangle {
                z: -1
                visible: !embeds.reading
                anchors.fill: parent
                anchors.margins: -1
                color: embeds.ui.page
            }
            Loader {
                id: database
                active: card.base
                width: parent.width
                sourceComponent: BaseEmbed {
                    pane: embeds.pane
                    descriptor: card.modelData
                    reading: embeds.reading
                    path: {
                        if (!card.modelData.target) return ""
                        embeds.revision
                        return engine.basePath(embeds.pane.library, embeds.pane.backend.fileUrl, card.modelData.target)
                    }
                    onEditSource: embeds.pane.jumpTo(card.span.start + 1)
                }
            }
            // YouTube: the thumbnail, title and channel, played on YouTube.
            Loader {
                id: player
                active: card.video !== ""
                width: parent.width
                height: active && item ? item.implicitHeight : 0
                sourceComponent: Item {
                    implicitHeight: thumb.height + caption.height + embeds.ui.gap16
                    readonly property var info: {
                        previews.revision
                        return previews.lookup(card.modelData.target)
                    }
                    Item {
                        id: thumb
                        x: 1; y: 1
                        width: parent.width - 2
                        height: Math.round(width * 9 / 16)
                        clip: true
                        Rectangle { anchors.fill: parent; color: "#000000"; radius: embeds.ui.islandRadius }
                        Image {
                            id: still
                            objectName: "videoThumbnail"
                            anchors.fill: parent
                            source: "https://img.youtube.com/vi/" + card.video + "/hqdefault.jpg"
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            layer.enabled: true
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: embeds.ui.s(68); height: embeds.ui.s(48); radius: embeds.ui.s(14)
                            color: watch.containsMouse ? "#ff0033" : Qt.rgba(0.1, 0.1, 0.1, 0.8)
                            Behavior on color { ColorAnimation { duration: 120 } }
                            Canvas {
                                anchors.centerIn: parent
                                width: embeds.ui.s(18); height: embeds.ui.s(20)
                                onPaint: {
                                    const ctx = getContext("2d")
                                    ctx.reset()
                                    ctx.fillStyle = "#ffffff"
                                    ctx.beginPath(); ctx.moveTo(2, 0); ctx.lineTo(width, height / 2); ctx.lineTo(2, height); ctx.closePath(); ctx.fill()
                                }
                            }
                        }
                        Text {
                            anchors.centerIn: parent
                            anchors.verticalCenterOffset: embeds.ui.s(44)
                            visible: still.status === Image.Error
                            text: qsTr("Video preview unavailable offline")
                            color: "#cccccc"
                            font.family: embeds.ui.uiFont
                            font.pixelSize: embeds.ui.small
                        }
                        MouseArea {
                            id: watch
                            objectName: "playVideo"
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Play on YouTube")
                            onClicked: Qt.openUrlExternally(card.modelData.target)
                        }
                    }
                    Column {
                        id: caption
                        x: card.pad
                        y: thumb.y + thumb.height + embeds.ui.gap8
                        width: parent.width - 2 * card.pad
                        spacing: embeds.ui.gap2
                        Text {
                            width: parent.width
                            text: parent.parent.info.title || qsTr("YouTube video")
                            color: embeds.ui.text
                            font.family: embeds.ui.uiFont
                            font.pixelSize: embeds.ui.body
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                        }
                        Text {
                            width: parent.width
                            text: "YouTube · " + card.modelData.target.replace(/^https?:\/\/(www\.)?/, "")
                            color: embeds.ui.muted
                            font.family: embeds.ui.uiFont
                            font.pixelSize: embeds.ui.caption
                            elide: Text.ElideMiddle
                            textFormat: Text.PlainText
                            MouseArea {
                                anchors.fill: parent
                                enabled: !embeds.reading
                                cursorShape: Qt.IBeamCursor
                                onClicked: embeds.pane.jumpTo(card.span.start + 1)
                            }
                        }
                    }
                }
            }
            // A picture: as wide as it is (or as asked, ![[x.png|300]]), never
            // wider than the column. Click to see it beside the note.
            Loader {
                id: photo
                objectName: "livePictureLoader"
                active: card.picture !== ""
                width: parent.width
                height: active && item ? item.implicitHeight : 0
                sourceComponent: Item {
                    id: frame
                    readonly property var file: {
                        embeds.revision
                        return renderer.resolveFile(embeds.pane.library, embeds.pane.backend.fileUrl, card.picture,
                                                    embeds.pane.attachmentsFolder)
                    }
                    readonly property bool found: !!file.url && (file.picture || file.remote)
                    readonly property real natural: file.width > 0 ? file.width : (shown.implicitWidth || width)
                    readonly property real wide: Math.min(width, card.modelData.size > 0 ? card.modelData.size : natural)
                    readonly property real tall: shown.implicitWidth > 0
                        ? Math.min(embeds.ui.s(560), wide * shown.implicitHeight / shown.implicitWidth)
                        : file.width > 0 ? Math.min(embeds.ui.s(560), wide * file.height / file.width) : embeds.ui.s(120)
                    implicitHeight: found ? tall + (alt.visible ? alt.height + embeds.ui.gap6 : 0) : missing.height
                    Image {
                        id: shown
                        objectName: "livePicture"
                        visible: frame.found
                        width: Math.round(frame.wide)
                        height: Math.round(frame.tall)
                        source: frame.found ? frame.file.url : ""
                        sourceSize.width: Math.round(Math.min(frame.natural, embeds.width) * Screen.devicePixelRatio)
                        fillMode: Image.PreserveAspectFit
                        horizontalAlignment: Image.AlignLeft
                        asynchronous: true
                        smooth: true
                        mipmap: true
                    }
                    Text {
                        id: alt
                        y: shown.height + embeds.ui.gap6
                        visible: frame.found && (card.modelData.alt || "") !== ""
                        width: parent.width
                        text: card.modelData.alt || ""
                        color: embeds.ui.muted
                        font.family: embeds.ui.uiFont
                        font.pixelSize: embeds.ui.small
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                    Rectangle {
                        id: missing
                        objectName: "missingPicture"
                        visible: !frame.found
                        width: Math.min(parent.width, missingText.implicitWidth + embeds.ui.gap16 * 2 + embeds.ui.s(22))
                        height: embeds.ui.s(40)
                        radius: embeds.ui.islandRadius
                        color: Qt.tint(embeds.ui.islandFill, embeds.ui.fill(.045))
                        border.color: embeds.ui.islandBorder
                        Image {
                            x: embeds.ui.gap12
                            anchors.verticalCenter: parent.verticalCenter
                            width: embeds.ui.s(16); height: width
                            source: "qrc:/icons/image.svg"
                            sourceSize: Qt.size(32, 32)
                            opacity: .6
                        }
                        Text {
                            id: missingText
                            x: embeds.ui.gap12 + embeds.ui.s(22)
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Picture not found: %1").arg(card.picture)
                            color: embeds.ui.muted
                            font.family: embeds.ui.uiFont
                            font.pixelSize: embeds.ui.small
                            textFormat: Text.PlainText
                        }
                    }
                    MouseArea {
                        id: look
                        objectName: "openPicture"
                        width: frame.found ? shown.width : missing.width
                        height: frame.found ? shown.height : missing.height
                        hoverEnabled: true
                        cursorShape: frame.found && !frame.file.remote ? Qt.PointingHandCursor : Qt.IBeamCursor
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Picture %1").arg(card.picture)
                        onClicked: {
                            if (frame.found && !frame.file.remote) embeds.host.workspace.openReference(frame.file.url)
                            else if (frame.found) Qt.openUrlExternally(frame.file.url)
                            else if (!embeds.reading) embeds.pane.jumpTo(card.span.start + 1)
                        }
                    }
                    // Hovering offers the Markdown, to resize or change it.
                    Rectangle {
                        objectName: "editPicture"
                        visible: frame.found && !embeds.reading && (look.containsMouse || editArea.containsMouse)
                        anchors.top: shown.top
                        anchors.right: shown.right
                        anchors.margins: embeds.ui.gap8
                        width: editText.implicitWidth + embeds.ui.gap16
                        height: embeds.ui.pillHeight
                        radius: height / 2
                        color: embeds.ui.floating
                        border.color: embeds.ui.outline
                        Text {
                            id: editText
                            anchors.centerIn: parent
                            text: qsTr("Edit")
                            color: embeds.ui.text
                            font.family: embeds.ui.uiFont
                            font.pixelSize: embeds.ui.small
                        }
                        MouseArea {
                            id: editArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: embeds.pane.jumpTo(card.span.end)
                        }
                    }
                }
            }
            Loader {
                id: drawing
                active: card.board
                width: parent.width
                sourceComponent: Item {
                    id: frame
                    readonly property real scaling: Math.min(1, width / Math.max(1, picture.contentSize.width))
                    implicitHeight: picture.status !== "" ? embeds.ui.s(140)
                        : Math.min(embeds.ui.s(440), Math.max(embeds.ui.s(100), picture.contentSize.height * scaling))
                    BoardItem {
                        id: picture
                        objectName: "boardPicture"
                        anchors.fill: parent
                        path: {
                            embeds.revision
                            return locate(card.modelData.target, embeds.pane.backend.fileUrl, embeds.pane.attachmentsRoot,
                                          embeds.pane.attachmentsFolder)
                        }
                        fontFamily: embeds.ui.uiFont
                        inks: embeds.ui.boardInks
                        paper: card.color
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: picture.status !== ""
                        text: picture.status === "empty" ? qsTr("Empty board. Click to draw.")
                            : picture.status === "missing" ? qsTr("Board not found") : qsTr("This board can't be read, so it is left as it is.")
                        color: embeds.ui.muted
                        font.family: embeds.ui.uiFont
                        font.pixelSize: embeds.ui.body
                    }
                    MouseArea {
                        id: draw
                        objectName: "openBoard"
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Drawing board")
                        Accessible.description: picture.summary()
                        Accessible.onPressAction: clicked(null)
                        onClicked: {
                            if (picture.status === "" || picture.status === "empty") embeds.pane.openBoard(picture.path)
                            else if (!embeds.reading) embeds.pane.jumpTo(card.span.start + 1)
                        }
                    }
                    Rectangle {
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: embeds.ui.gap8
                        visible: draw.containsMouse && picture.status === ""
                        width: hint.implicitWidth + embeds.ui.gap16
                        height: embeds.ui.pillHeight
                        radius: height / 2
                        color: embeds.ui.floating
                        border.color: embeds.ui.outline
                        Text {
                            id: hint
                            anchors.centerIn: parent
                            text: qsTr("Click to edit")
                            color: embeds.ui.text
                            font.family: embeds.ui.uiFont
                            font.pixelSize: embeds.ui.small
                        }
                    }
                }
            }
            MouseArea {
                anchors.fill: parent
                visible: !card.special
                enabled: !embeds.reading
                cursorShape: Qt.IBeamCursor
                onClicked: embeds.pane.jumpTo(card.span.start + 1)
            }
            Rectangle {
                id: badge
                visible: !card.special
                x: card.pad
                anchors.verticalCenter: title.verticalCenter
                width: embeds.ui.pillHeight
                height: width
                radius: width / 2
                color: embeds.ui.withAlpha(embeds.ui.accent, .18)
                Image {
                    id: swatch
                    anchors.fill: parent
                    sourceSize: Qt.size(64, 64)
                    source: card.note.path ? Covers.swatch(embeds.pane.library, card.note.path,
                        embeds.ui.accent, embeds.ui.appearance ? embeds.ui.appearance.hue : 210) : ""
                }
                Text {
                    anchors.centerIn: parent
                    visible: swatch.status !== Image.Ready
                    text: title.text.slice(0, 1).toUpperCase()
                    color: embeds.ui.text
                    font.family: embeds.ui.uiFont
                    font.pixelSize: embeds.ui.small
                }
            }
            Text {
                id: title
                visible: !card.special
                x: badge.x + badge.width + embeds.ui.gap8
                y: embeds.ui.gap12
                width: parent.width - x - card.pad - link.width - embeds.ui.gap8
                text: card.note.title || card.modelData.target
                font.family: embeds.ui.uiFont
                font.pixelSize: embeds.ui.title
                font.weight: Font.DemiBold
                color: embeds.ui.text
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            Text {
                id: link
                visible: !card.special
                anchors.verticalCenter: title.verticalCenter
                anchors.right: parent.right
                anchors.rightMargin: card.pad
                color: card.note.missing || open.containsMouse ? embeds.ui.accent : embeds.ui.muted
                font.family: embeds.ui.uiFont
                font.pixelSize: card.note.missing ? embeds.ui.body : embeds.ui.s(17)
                text: card.note.missing ? qsTr("Create") : "↗"
            }
            MouseArea {
                id: open
                visible: !card.special
                objectName: "openEmbed"
                activeFocusOnTab: embeds.reading || activeFocus
                Accessible.role: Accessible.Button
                Accessible.name: card.note.missing ? qsTr("Create %1").arg(title.text) : qsTr("Open %1").arg(title.text)
                Accessible.onPressAction: clicked(null)
                Keys.onReturnPressed: clicked(null)
                Keys.onEnterPressed: clicked(null)
                Rectangle {
                    anchors.fill: parent
                    visible: parent.activeFocus
                    color: "transparent"
                    radius: card.radius
                    border.width: 2
                    border.color: embeds.ui.accent
                }
                width: parent.width
                height: title.y + title.height + embeds.ui.gap6
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (card.note.missing) embeds.pane.openWikiLink(card.modelData.target)
                    else if (card.note.url) embeds.host.openAt(card.note.url, card.note.position)
                }
            }
            Item {
                id: windowed
                visible: !card.special
                x: card.pad
                y: title.y + title.height + embeds.ui.gap8
                width: Math.max(1, card.width - 2 * card.pad)
                height: card.collapsed ? embeds.ui.s(196) : content.implicitHeight
                clip: true
                Text {
                    id: content
                    width: parent.width
                    text: card.note.missing ? qsTr("Note not found") : card.note.missingAnchor ? qsTr("Section not found")
                        : card.note.cycle ? qsTr("Circular embed") : card.page.html
                    textFormat: Text.RichText
                    wrapMode: Text.Wrap
                    font.family: embeds.pane.backend.editorFont
                    font.pixelSize: embeds.pane.editorFontPixelSize
                    color: card.note.text ? embeds.ui.text : embeds.ui.muted
                    onLinkActivated: href => {
                        const action = card.page.actions[href]
                        if (action && action.url) embeds.host.openAt(action.url, action.position)
                        else if (action && action.missing) embeds.pane.openWikiLink(action.missing)
                    }
                }
                Rectangle {
                    visible: card.collapsed
                    width: parent.width
                    height: embeds.ui.s(54)
                    anchors.bottom: parent.bottom
                    gradient: Gradient {
                        GradientStop { position: 0; color: embeds.ui.withAlpha(card.color, 0) }
                        GradientStop { position: 1; color: card.color }
                    }
                }
            }
            Text {
                objectName: "expandEmbed"
                activeFocusOnTab: embeds.reading || activeFocus
                font.underline: activeFocus
                Accessible.role: Accessible.Button
                Accessible.name: text
                Accessible.expandable: true
                Accessible.expanded: card.expanded
                Accessible.onPressAction: card.expanded = !card.expanded
                Keys.onReturnPressed: card.expanded = !card.expanded
                Keys.onEnterPressed: card.expanded = !card.expanded
                anchors.horizontalCenter: parent.horizontalCenter
                y: windowed.y + windowed.height + embeds.ui.gap4
                visible: card.clipped
                text: card.expanded ? qsTr("Show less") : qsTr("Show all")
                color: embeds.ui.accent
                font.family: embeds.ui.uiFont
                font.pixelSize: embeds.ui.body
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -embeds.ui.gap6
                    cursorShape: Qt.PointingHandCursor
                    onClicked: card.expanded = !card.expanded
                }
            }
        }
    }
}
