import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One note in the right panel's LINKED FROM or UNLINKED MENTIONS (redesign
// spec §5.6): the note's title, its folder as a caption, and each match's
// line rendered as clean text (no **, no [[ ]], no list markers) with the
// match in the accent. A card is one Tab stop; Enter opens the note at the
// first match, Ctrl+Enter in a new tab. With `linkable`, each line gets a
// "Link" button that turns that mention into a [[link]].
FocusScope {
    id: card
    required property var ui
    // The note's absolute path, for the hover preview.
    property string path
    property string title
    property string folder
    property var matches: []
    property int matchCount: matches ? matches.length : 0
    property bool linkable: false
    // Lines shown per card; the rest are counted below them.
    property int maxLines: 3
    signal activated(int position, bool newTab)
    signal linkRequested(var match)

    readonly property var shownMatches: matches ? Array.prototype.slice.call(matches, 0, maxLines) : []
    readonly property int firstPosition: shownMatches.length > 0 ? shownMatches[0].position : 0

    implicitHeight: content.implicitHeight + ui.s(16)
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: title

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            card.activated(card.firstPosition, (event.modifiers & Qt.ControlModifier) !== 0);
            event.accepted = true;
        } else if (event.key === Qt.Key_L && card.linkable && card.shownMatches.length > 0) {
            card.linkRequested(card.shownMatches[0]);
            event.accepted = true;
        }
    }

    // Markdown → plain text, keeping which source characters each output
    // character came from, so `ranges` (relative to the raw context) still
    // mark the right words. Returns StyledText.
    function render(context, ranges, accent) {
        const out = [];   // {c, from, to}
        const s = context || "";
        let i = 0;
        function emit(text, from, to) {
            for (let k = 0; k < text.length; ++k)
                out.push({ c: text[k], from: from === undefined ? i + k : from, to: to === undefined ? i + k + 1 : to });
        }
        // Block markers only at a real line start (a cut line starts with …).
        if (!s.startsWith("…")) {
            const lead = s.match(/^\s*(?:>\s*)*(?:#{1,6}\s+|(?:[-*+]|\d+[.)])\s+(?:\[[ xX/-]\]\s+)?)?/);
            if (lead) i = lead[0].length;
        }
        const isWord = ch => ch !== undefined && /[\p{L}\p{N}]/u.test(ch);
        while (i < s.length) {
            const rest = s.slice(i);
            let m;
            if ((m = rest.match(/^!?\[\[([^\]]*)\]\]/))) {
                const inner = m[1];
                const bar = inner.indexOf("|");
                let shown;
                if (bar >= 0) shown = inner.slice(bar + 1);
                else {
                    const parts = inner.split("#").filter(p => p !== "");
                    shown = parts.map(p => p.replace(/^\^/, "")).join(" › ");
                }
                emit(shown, i, i + m[0].length);
                i += m[0].length;
            } else if ((m = rest.match(/^!?\[([^\]]*)\]\(([^)]*)\)/))) {
                emit(m[1], i, i + m[0].length);
                i += m[0].length;
            } else if ((m = rest.match(/^`([^`]+)`/))) {
                for (let k = 0; k < m[1].length; ++k)
                    out.push({ c: m[1][k], from: i + 1 + k, to: i + 2 + k });
                i += m[0].length;
            } else if (/^(\*\*|__|~~|==)/.test(rest)) {
                i += 2;
            } else if ((s[i] === "*" || s[i] === "_") && !(isWord(s[i - 1]) && isWord(s[i + 1]))
                       && !(s[i - 1] === " " && s[i + 1] === " ")) {
                i += 1;
            } else if ((m = rest.match(/^\s\^[\w-]+\s*$/))) {
                i += m[0].length;   // a trailing ^block-id
            } else {
                out.push({ c: s[i], from: i, to: i + 1 });
                i += 1;
            }
        }
        const hit = ch => {
            for (let r = 0; r < (ranges ? ranges.length : 0); ++r) {
                const a = ranges[r].start, b = ranges[r].start + ranges[r].length;
                if (ch.from < b && ch.to > a) return true;
            }
            return false;
        };
        const escape = t => t.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
        let html = "", run = "", runHit = false;
        const flush = () => {
            if (run === "") return;
            html += runHit ? "<font color=\"" + accent + "\">" + escape(run) + "</font>" : escape(run);
            run = "";
        };
        for (let k = 0; k < out.length; ++k) {
            const h = hit(out[k]);
            if (h !== runHit) { flush(); runHit = h; }
            run += out[k].c;
        }
        flush();
        return html.trim();
    }

    Rectangle {
        anchors.fill: parent
        radius: ui.radiusCard
        color: card.activeFocus ? ui.selection : cardHover.hovered ? ui.hover : "transparent"
        border.width: 1
        border.color: card.activeFocus ? ui.selectionOutline : ui.ink(0.08)
    }
    // After 400 ms over the card, the hover preview (W2-C) shows the note
    // at the first match.
    readonly property var pagePreview: Window.window && Window.window.pagePreview ? Window.window.pagePreview : null
    HoverHandler {
        id: cardHover
        cursorShape: Qt.PointingHandCursor
        onPointChanged: if (hovered && card.pagePreview && card.path !== "")
            card.pagePreview.track(card, point.position.x, point.position.y, card.path, card.firstPosition, point.modifiers, 400)
        onHoveredChanged: if (!hovered && card.pagePreview) card.pagePreview.leave(card)
    }
    TapHandler {
        onTapped: (point, button) => {
            card.forceActiveFocus();
            card.activated(card.firstPosition, (point.modifiers & Qt.ControlModifier) !== 0);
        }
    }

    ColumnLayout {
        id: content
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.margins: ui.s(8)
        anchors.leftMargin: ui.s(10); anchors.rightMargin: ui.s(10)
        spacing: ui.s(4)

        RowLayout {
            Layout.fillWidth: true
            spacing: ui.s(8)
            Label {
                objectName: "linkCardTitle"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                text: card.title
                color: ui.text
                font.family: ui.uiFont; font.pixelSize: ui.body; font.weight: Font.Medium
                elide: Text.ElideRight; textFormat: Text.PlainText
            }
            Label {
                visible: card.folder !== ""
                Layout.maximumWidth: card.width * 0.4
                text: card.folder
                color: ui.muted
                font.family: ui.uiFont; font.pixelSize: ui.caption
                elide: Text.ElideMiddle; textFormat: Text.PlainText
            }
        }

        Repeater {
            model: card.shownMatches
            delegate: RowLayout {
                id: line
                required property var modelData
                Layout.fillWidth: true
                spacing: ui.s(6)
                Label {
                    objectName: "linkCardContext"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignLeft
                    text: card.render(line.modelData.context, line.modelData.ranges, ui.accent)
                    textFormat: Text.StyledText
                    color: ui.muted
                    font.family: ui.uiFont; font.pixelSize: ui.small
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    TapHandler {
                        onTapped: (point, button) => {
                            card.forceActiveFocus();
                            card.activated(line.modelData.position, (point.modifiers & Qt.ControlModifier) !== 0);
                        }
                    }
                }
                Button {
                    id: linkButton
                    objectName: "linkMentionButton"
                    visible: card.linkable
                    Layout.alignment: Qt.AlignTop
                    implicitHeight: ui.s(24)
                    leftPadding: ui.s(8); rightPadding: ui.s(8); topPadding: 0; bottomPadding: 0
                    topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                    focusPolicy: Qt.TabFocus
                    text: qsTr("Link")
                    ToolTip.visible: hovered
                    ToolTip.delay: 450
                    ToolTip.text: qsTr("Turn this mention into a link")
                    contentItem: Label {
                        text: linkButton.text
                        color: ui.text
                        font.family: ui.uiFont; font.pixelSize: ui.small; font.weight: Font.Medium
                        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: ui.radiusSmall
                        color: linkButton.down ? ui.pressed : linkButton.hovered ? ui.hoverStrong : ui.rest
                        border.width: linkButton.activeFocus ? 1 : 0
                        border.color: ui.selectionOutline
                    }
                    onClicked: card.linkRequested(line.modelData)
                }
            }
        }
        Label {
            visible: card.matchCount > card.shownMatches.length
            text: qsTr("%Ln more", "", card.matchCount - card.shownMatches.length)
            color: ui.faint
            font.family: ui.uiFont; font.pixelSize: ui.caption
        }
    }
}
