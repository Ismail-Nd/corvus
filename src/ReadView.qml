import QtQuick
import QtQuick.Controls
import Corvus.Editor 1.0

Flickable {
    id: reader
    objectName: compact ? "previewScroll" : "readView"
    required property var pane
    readonly property var ui: pane.ui
    readonly property var host: pane.hostWindow
    property var preview: null
    readonly property bool compact: preview !== null
    property var folds: []
    property int revision: 0
    readonly property int base: compact ? ui.small : pane.editorFontPixelSize
    readonly property int inset: compact ? ui.gap12 : pane.scaledSize(48)
    RenderService {
        id: formulae
        source: reader.compact ? reader.preview.text : reader.pane.textEdit.text
        readonly property var colors: [reader.ui.text, reader.ui.accent, reader.ui.page]
        onColorsChanged: theme(colors[0], colors[1], colors[2])
    }
    readonly property string formulaSource: formulae.masked
    readonly property var page: formulae.expand(renderPage, base, Math.max(1, body.width),
                                               Math.max(1, height * .7), formulae.revision)
    // Settings › Editor spacing, which the reading view follows too.
    readonly property var spacing: pane.hostWindow ? pane.hostWindow.settings : null
    readonly property real lineScale: spacing ? spacing.lineSpacing / 140 : 1
    readonly property var renderPage: {
        return renderer.render(pane.library, compact ? preview.url : pane.backend.fileUrl,
            compact ? formulaSource : embeds.masked, {
                revision: revision, size: base, width: Math.round(body.width), maxHeight: Math.round(height * .7),
                lineHeight: compact ? ui.s(20) : Math.round(base * (typeof serifFamily === "string"
                    && pane.backend.editorFont === serifFamily ? 1.6 : 1.7) * lineScale),
                paragraphGap: Math.round(base * (0.85 + (spacing && !compact ? spacing.paragraphSpacing / 100 : 0))),
                palette: ui.colors, foreground: ui.text, background: ui.page,
                light: ui.light, accent: ui.accent, attachments: host.attachmentsFolder || pane.backend.uiState("attachmentsFolder", "attachments"),
                folds: folds
            })
    }

    clip: true
    contentWidth: Math.max(width, body.x + body.contentWidth)
    contentHeight: Math.max(height, body.y + body.implicitHeight + inset
                            + (readConnections.active ? readConnections.height + ui.gap24 + ui.dockHeight : 0))
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
    ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
    MarkdownRenderer { id: renderer }
    Connections {
        target: reader.pane.library
        function onIndexChanged() { reader.revision++ }
    }

    function focusText() { body.forceActiveFocus() }
    // Scrolls itself, as the editor does: a touchpad follows the fingers
    // and glides after, a wheel eases to where it was sent. Qt's Flickable
    // moved a fraction of a swipe and stopped dead.
    property real wheelTarget: -1
    property real fingerVelocity: 0
    property real fingerTime: 0
    function scrollTo(y) {
        const clamped = Math.max(0, Math.min(Math.max(0, contentHeight - height), y));
        contentY = clamped;
        return clamped;
    }
    function stopScrolling() { wheelTarget = -1; fingerVelocity = 0; wheelEase.running = false; fingerGlide.running = false; }
    FrameAnimation {
        id: wheelEase
        onTriggered: {
            const gap = reader.wheelTarget - reader.contentY;
            if (reader.wheelTarget < 0 || Math.abs(gap) < 0.5) {
                if (reader.wheelTarget >= 0) reader.scrollTo(reader.wheelTarget);
                reader.wheelTarget = -1;
                running = false;
                return;
            }
            reader.scrollTo(reader.contentY + gap * (1 - Math.exp(-frameTime / 0.05)));
        }
    }
    FrameAnimation {
        id: fingerGlide
        objectName: "readGlide"
        onTriggered: {
            const before = reader.contentY;
            const after = reader.scrollTo(before + reader.fingerVelocity * Math.min(0.05, frameTime));
            reader.fingerVelocity *= Math.exp(-Math.min(0.05, frameTime) / 0.33);
            if (Math.abs(reader.fingerVelocity) < 12 || after === before) { reader.fingerVelocity = 0; running = false; }
        }
    }
    Timer { id: liftGuess; interval: 70; onTriggered: if (!reader.ui.still && Math.abs(reader.fingerVelocity) > 60) fingerGlide.running = true }
    WheelHandler {
        enabled: !reader.compact
        target: null
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: event => {
            if (event.modifiers & Qt.ControlModifier) { event.accepted = false; return; }
            event.accepted = true;
            if (event.phase === Qt.ScrollEnd) {
                liftGuess.stop();
                if (!reader.ui.still && Math.abs(reader.fingerVelocity) > 60) fingerGlide.running = true;
                return;
            }
            if (event.pixelDelta.y) {
                const delta = event.pixelDelta.y * reader.ui.touchpadScale;
                wheelEase.running = false; fingerGlide.running = false; reader.wheelTarget = -1;
                const now = Date.now(), dt = now - reader.fingerTime;
                reader.fingerTime = now;
                const v = Math.max(-9000, Math.min(9000, -delta / Math.max(4, dt) * 1000));
                reader.fingerVelocity = event.phase === Qt.ScrollBegin || dt > 120 ? v : reader.fingerVelocity * 0.6 + v * 0.4;
                reader.scrollTo(reader.contentY - delta);
                if (event.phase === Qt.NoScrollPhase) liftGuess.restart();
                return;
            }
            if (!event.angleDelta.y || event.phase === Qt.ScrollBegin) return;
            fingerGlide.running = false;
            reader.fingerVelocity = 0;
            const from = reader.wheelTarget >= 0 ? reader.wheelTarget : reader.contentY;
            reader.wheelTarget = Math.max(0, Math.min(Math.max(0, reader.contentHeight - reader.height),
                                                      from - event.angleDelta.y / 120 * reader.ui.s(110)));
            if (reader.ui.still) { reader.scrollTo(reader.wheelTarget); reader.wheelTarget = -1; }
            else wheelEase.running = true;
        }
    }
    TapHandler { onPressedChanged: if (pressed) reader.stopScrolling() }
    function jumpTo(position) {
        if (!position) contentY = 0
        else goTo("0-source-" + position)
    }
    function goTo(name) {
        const at = renderer.anchorPosition(body.textDocument, name)
        const y = body.y + body.positionToRectangle(at).y - ui.gap16
        contentY = Math.min(contentHeight - height, Math.max(0, y))
    }
    function activate(href) {
        const action = page.actions[href]
        if (!action || compact) return
        if (action.pdf) host.openPdf(action.pdf)
        else if (action.task !== undefined) pane.backend.toggleTask(action.task, false)
        else if (action.fold !== undefined) {
            const key = action.fold
            folds = folds.includes(key) ? folds.filter(x => x !== key) : folds.concat([key])
        } else if (action.image !== undefined) lightbox.show(page.images, action.image)
        else if (action.anchor) goTo(action.anchor)
        else if (action.external) {
            // Web and mail links open as on a page; anything else asks first.
            if (/^(https?|mailto|ftp):/i.test(action.external)) Qt.openUrlExternally(action.external)
            else {
                external.message = action.external
                external.open()
            }
        } else if (action.missing) pane.openWikiLink(action.missing)
        else if (action.path) host.openAt(action.url, action.position)
    }

    NoteCover {
        id: readCover
        pane: reader.pane
        compact: reader.compact
        width: reader.width
        cover: compact ? Covers.indexed(reader.pane.library, reader.preview.url) : reader.pane.coverData
        title: !compact && reader.pane.bodyHasTitle ? ""
            : (compact ? decodeURIComponent(reader.preview.url.toString().split("/").pop())
                       : reader.pane.backend.fileName).replace(/\.md$/i, "")
    }
    Loader {
        id: properties
        x: body.x
        width: body.width
        y: readCover.height > 0 ? readCover.height + reader.ui.gap12 : reader.inset
        active: !reader.compact && reader.pane.propertyRows.length > 0
        sourceComponent: PropertyChips { ui: reader.ui; pane: reader.pane }
    }
    Repeater {
        id: underlays
        delegate: Rectangle {
            required property var modelData
            readonly property var look: reader.pane.calloutLook(modelData.type)
            x: body.x + modelData.bounds.x
            y: body.y + modelData.bounds.y
            width: modelData.bounds.width
            height: modelData.bounds.height
            color: modelData.color
            radius: reader.ui.radiusSmall
            Rectangle {
                visible: parent.modelData.type !== ""
                width: 2
                height: parent.height
                color: parent.look.color
            }
        }
    }
    EmbedView {
        id: embeds
        pane: reader.pane
        editor: body
        reading: true
        source: reader.compact ? "" : reader.formulaSource
        rendered: reader.page.html
    }
    TextEdit {
        id: body
        objectName: reader.compact ? "previewText" : "readText"
        width: Math.max(1, reader.compact ? reader.width - reader.inset * 2 - reader.ui.gap16
                                         : Math.min(reader.width, reader.pane.editorWidth))
        x: reader.compact ? reader.inset : Math.round((reader.width - width) / 2)
        y: properties.y + (properties.height > 0 ? properties.height + reader.ui.gap12 : 0)
        readOnly: true
        selectByMouse: !reader.compact
        activeFocusOnPress: !reader.compact
        cursorVisible: false
        cursorDelegate: Item {}
        textFormat: TextEdit.RichText
        wrapMode: TextEdit.Wrap
        font.family: reader.pane.backend.editorFont
        font.pixelSize: reader.base
        font.letterSpacing: reader.spacing && !reader.compact ? reader.base * reader.spacing.letterSpacing / 100 : 0
        font.wordSpacing: reader.spacing && !reader.compact ? reader.base * reader.spacing.wordSpacing / 100 : 0
        color: reader.ui.text
        selectionColor: reader.pane.selectionFill
        selectedTextColor: reader.pane.selectionTextColor
        text: embeds.decorate(reader.page.html)
        function measure() { underlays.model = renderer.decorations(textDocument) }
        onTextChanged: Qt.callLater(measure)
        onContentSizeChanged: Qt.callLater(measure)
        Repeater {
            model: underlays.model
            delegate: OutlineIcon {
                required property var modelData
                readonly property var look: reader.pane.calloutLook(modelData.type)
                readonly property rect start: body.positionToRectangle(modelData.position)
                visible: modelData.type !== ""
                name: visible ? look.icon : ""
                color: look.color
                x: start.x
                y: start.y + (start.height - height) / 2
                width: reader.base
                height: width
            }
        }
        Keys.onPressed: event => {
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && event.modifiers === Qt.ControlModifier) {
                const rect = positionToRectangle(cursorPosition)
                const href = linkAt(rect.x + 1, rect.y + rect.height / 2)
                if (reader.page.actions[href]?.pdf) {
                    reader.activate(href)
                    event.accepted = true
                }
            }
        }
        onLinkActivated: href => reader.activate(href)
        MouseArea {
            anchors.fill: parent
            enabled: !reader.compact
            hoverEnabled: true
            acceptedButtons: Qt.NoButton
            cursorShape: body.hoveredLink ? Qt.PointingHandCursor : Qt.IBeamCursor
            onPositionChanged: mouse => {
                const action = reader.page.actions[body.linkAt(mouse.x, mouse.y)]
                const preview = reader.host.pagePreview
                if (action && action.pdf)
                    preview.track(body, mouse.x, mouse.y, action.pdf.path, action.pdf.page, mouse.modifiers, 600, action.pdf)
                else if (action && action.path)
                    preview.track(body, mouse.x, mouse.y, action.path, action.position, mouse.modifiers, 600)
                else preview.leave(body)
                const card = reader.host.webLinkCard
                if (card) {
                    if (action && action.external) card.track(body, mouse.x, mouse.y, action.external)
                    else card.leave(body)
                }
            }
            onExited: {
                reader.host.pagePreview.leave(body)
                if (reader.host.webLinkCard) reader.host.webLinkCard.leave(body)
            }
        }
    }

    Loader {
        id: readConnections
        active: !reader.compact
        x: body.x
        y: body.y + body.implicitHeight + reader.ui.gap24
        width: body.width
        sourceComponent: ConnectionsStrip { pane: reader.pane }
    }

    Lightbox { id: lightbox; ui: reader.ui; host: reader.host }
    ConfirmDialog {
        id: external
        objectName: "externalLinkConfirmation"
        ui: reader.ui
        parent: reader.host.contentItem
        containerWidth: reader.host.width
        containerHeight: reader.host.height
        title: qsTr("Open external link?")
        acceptText: qsTr("Open")
        onConfirmed: Qt.openUrlExternally(message)
    }
}
