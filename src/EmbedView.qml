import QtQuick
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
    onFoundChanged: Qt.callLater(arrange)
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
            if (!reading && item.visible) spaces.push({start: item.modelData.start, height: height})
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
            const pos = reading ? renderer.anchorPosition(editor.textDocument, "embed-" + j) : card.modelData.start
            card.y = engine.top(editor.textDocument, pos)
        }
    }
    Repeater {
        id: cards
        model: embeds.found.cards
        delegate: Rectangle {
            id: card
            objectName: embeds.reading ? "readEmbed" : "liveEmbed"
            required property var modelData
            required property int index
            readonly property var note: {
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
            readonly property var page: renderer.render(embeds.pane.library, note.url || embeds.pane.backend.fileUrl,
                note.text || "", { size: embeds.pane.editorFontPixelSize, width: Math.max(1, width - 2 * pad),
                    palette: embeds.ui.colors, foreground: embeds.ui.text, background: color, light: embeds.ui.light,
                    accent: embeds.ui.accent, attachments: embeds.host.attachmentsFolder || "attachments" })
            visible: embeds.reading ? embeds.rendered.includes(modelData.marker)
                : !embeds.pane.searchOpen && (embeds.editor.selectionEnd < modelData.start
                  || embeds.editor.selectionStart > modelData.end)
            width: embeds.width
            height: windowed.y + windowed.height + pad + (clipped ? embeds.ui.pillHeight : 0)
            color: Qt.tint(embeds.ui.islandFill, embeds.ui.fill(.045))
            radius: embeds.ui.islandRadius
            border.color: embeds.ui.islandBorder
            onHeightChanged: Qt.callLater(embeds.arrange)
            onVisibleChanged: Qt.callLater(embeds.arrange)

            MouseArea {
                anchors.fill: parent
                enabled: !embeds.reading
                cursorShape: Qt.IBeamCursor
                onClicked: embeds.pane.jumpTo(card.modelData.start + 1)
            }
            Rectangle {
                id: badge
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
                objectName: "openEmbed"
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
