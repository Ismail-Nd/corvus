pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Effects
import Corvus.Editor 1.0

Popup {
    id: picker
    objectName: "coverPicker"
    required property var band
    readonly property var ui: band.ui
    readonly property var pane: band.pane
    property string original
    property string spec
    property real grain: 0
    property real blur: 0
    property real offset: .5
    property string mode: "preset"
    property string shape: "linear"
    property int angle: 135
    property var stops: []
    property int selectedStop: 0
    property string error
    readonly property var presets: [
        ["corvus", qsTr("Corvus")], ["aurora", qsTr("Aurora")], ["dusk", qsTr("Dusk")], ["paper", qsTr("Paper")], ["liftoff", qsTr("Liftoff")],
        ["nightly", qsTr("Nightly")], ["ember", qsTr("Ember")], ["glacier", qsTr("Glacier")], ["moss", qsTr("Moss")]
    ]
    readonly property string gradientSpec: "gradient(" + shape + ", " + angle + ", " + stops.join(", ") + ")"
    readonly property var draft: ({"cover": mode === "gradient" ? gradientSpec : spec,
                                   "cover-grain": grain, "cover-blur": blur, "cover-y": offset})
    parent: Overlay.overlay
    modal: true
    dim: false
    focus: true
    padding: ui.gap16
    width: Math.min(band.host.width - ui.gap24, ui.s(404))
    height: Math.min(band.host.height - ui.gap24, form.implicitHeight + 2 * padding)
    x: Math.max(ui.gap12, Math.min(band.host.width - width - ui.gap12,
                                  band.mapToItem(parent, band.width - width - ui.gap16, 0).x))
    y: Math.max(ui.gap12, Math.min(band.host.height - height - ui.gap12,
                                  band.mapToItem(parent, 0, band.height + ui.gap8).y))
    enter: Transition {}
    exit: Transition {}
    onClosed: if (pane.visible) pane.focusEditor()

    function begin() {
        original = pane.coverHeader
        const existing = band.cover
        spec = existing.cover || "preset:aurora"
        grain = existing["cover-grain"] ?? (existing.cover ? 0 : .18)
        blur = existing["cover-blur"] ?? 0
        offset = existing["cover-y"] ?? .5
        mode = spec.startsWith("preset:") ? "preset" : spec.startsWith("gradient(") ? "gradient" : "image"
        const parts = mode === "gradient" ? spec.slice(9, -1).split(",").map(s => s.trim()) : []
        shape = parts[0] || "linear"
        angle = parts[1] ? Number(parts[1]) : 135
        stops = parts.length >= 4 ? parts.slice(2, 6) : ["#1e2a4a", "accent"]
        selectedStop = 0
        error = ""
        open()
    }
    function commit() {
        if (original !== pane.coverHeader || pane.viewMode === "read") {
            error = qsTr("Properties changed. Reopen the editor.")
            return
        }
        if (band.save(draft)) close()
    }
    function setStop(index, color) {
        const next = stops.slice()
        next[index] = color
        stops = next
    }
    function importPhoto(url) {
        const path = Covers.importImage(band.root, band.host.settings.attachmentsFolder, url)
        if (!path) {
            error = qsTr("Choose an image in this vault or paste a copied image.")
            return
        }
        error = ""
        spec = path
        offset = .5
    }
    Dialogs.FileDialog {
        id: fileDialog
        title: qsTr("Choose cover image")
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.bmp *.avif)")]
        onAccepted: picker.importPhoto(selectedFile)
    }
    Shortcut {
        enabled: picker.visible && picker.mode === "image"
        sequences: [StandardKey.Paste]
        onActivated: picker.importPhoto("")
    }

    component Caption: Text {
        font.family: picker.ui.uiFont
        font.pixelSize: picker.ui.small
        color: picker.ui.text
        verticalAlignment: Text.AlignVCenter
        textFormat: Text.PlainText
    }
    component Action: AbstractButton {
        id: action
        property bool chosen: false
        property color swatch: "transparent"
        width: implicitContentWidth + picker.ui.gap16
        height: picker.ui.rowHeight
        Keys.onReturnPressed: click()
        background: Rectangle {
            color: action.chosen ? picker.ui.accent : action.hovered ? picker.ui.hoverStrong : picker.ui.rest
            radius: height/2
            border.color: action.visualFocus ? picker.ui.text : "transparent"
        }
        contentItem: Caption {
            leftPadding: action.swatch.a ? picker.ui.s(16) : 0
            Rectangle {
                visible: action.swatch.a > 0
                anchors.verticalCenter: parent.verticalCenter
                width: picker.ui.s(11)
                height: width
                radius: width / 2
                color: action.swatch
                border.color: picker.ui.outline
            }
            text: action.text
            color: action.chosen ? picker.ui.accentForeground : picker.ui.text
            horizontalAlignment: Text.AlignHCenter
        }
    }
    component Adjust: Row {
        id: setting
        required property string label
        required property int maximum
        required property real amount
        required property string suffix
        signal adjusted(real number)
        spacing: picker.ui.gap8
        width: form.width
        height: picker.ui.rowHeight
        Caption {
            width: picker.ui.s(62)
            height: parent.height
            text: setting.label
        }
        Slider {
            id: slider
            width: parent.width - picker.ui.s(112) - parent.spacing * 2
            height: parent.height
            to: setting.maximum
            value: setting.amount
            stepSize: 1
            Accessible.name: setting.label
            onMoved: setting.adjusted(Math.round(value))
            background: Rectangle {
                x: slider.leftPadding
                y: (slider.height - height)/2
                width: slider.availableWidth
                height: picker.ui.gap4
                radius: height/2
                color: picker.ui.outline
                Rectangle {
                    width: slider.visualPosition * parent.width
                    height: parent.height
                    radius: height/2
                    color: picker.ui.accent
                }
            }
            handle: Rectangle {
                width: picker.ui.s(14)
                height: width
                x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
                y: (slider.height - height)/2
                radius: width/2
                color: picker.ui.text
                border.color: slider.visualFocus ? picker.ui.accent : picker.ui.outline
            }
        }
        Caption {
            width: picker.ui.s(50)
            height: parent.height
            text: Math.round(setting.amount) + setting.suffix
            color: picker.ui.muted
            horizontalAlignment: Text.AlignRight
        }
    }
    background: Rectangle {
        color: picker.ui.floating
        border.color: picker.ui.outline
        radius: picker.ui.islandRadius
        RectangularShadow {
            anchors.fill: parent
            z: -1
            radius: parent.radius
            blur: picker.ui.shadowPopover.blur
            offset.y: picker.ui.shadowPopover.y
            spread: picker.ui.shadowPopover.spread
            color: Qt.rgba(0, 0, 0, picker.ui.shadowPopover.opacity)
        }
    }
    contentItem: Flickable {
        clip: true
        contentHeight: form.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: form
            width: picker.availableWidth
            spacing: picker.ui.gap12
            SettingsSegmented {
                ui: picker.ui
                anchors.horizontalCenter: parent.horizontalCenter
                value: picker.mode
                options: [{value: "preset", label: qsTr("Presets")}, {value: "gradient", label: qsTr("Gradient")},
                          {value: "image", label: qsTr("Image")}]
                onPicked: value => {
                    picker.error = ""
                    picker.mode = value
                    if (value === "preset" && !picker.spec.startsWith("preset:")) picker.spec = "preset:aurora"
                }
            }
            Image {
                width: parent.width
                height: picker.ui.s(64)
                sourceSize: Qt.size(width, height)
                retainWhileLoading: true
                source: picker.visible ? Covers.source(picker.draft, picker.band.root, picker.ui.accent, picker.band.hue) : ""
            }
            Grid {
                visible: picker.mode === "preset"
                columns: 4
                spacing: picker.ui.gap8
                Repeater {
                    model: picker.presets
                    delegate: AbstractButton {
                        id: preset
                        required property var modelData
                        objectName: "preset-" + modelData[0]
                        width: (form.width - 3 * picker.ui.gap8)/4
                        height: picker.ui.s(62)
                        text: modelData[1]
                        Keys.onReturnPressed: click()
                        onClicked: picker.spec = "preset:" + modelData[0]
                        contentItem: Column {
                            spacing: picker.ui.gap4
                            Image {
                                width: preset.width
                                height: picker.ui.s(38)
                                sourceSize: Qt.size(width, height)
                                source: Covers.source({"cover": "preset:" + preset.modelData[0]}, "", picker.ui.accent, picker.band.hue)
                                Rectangle {
                                    anchors.fill: parent
                                    color: "transparent"
                                    border.width: 2
                                    border.color: picker.spec === "preset:" + preset.modelData[0] ? picker.ui.accent
                                                : preset.hovered || preset.visualFocus ? picker.ui.text : "transparent"
                                }
                            }
                            Caption {
                                width: parent.width
                                text: preset.text
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }
                    }
                }
            }
            Column {
                visible: picker.mode === "gradient"
                width: form.width
                spacing: picker.ui.gap8
                SettingsSegmented {
                    ui: picker.ui
                    anchors.horizontalCenter: parent.horizontalCenter
                    value: picker.shape
                    options: [{value: "linear", label: qsTr("Linear")}, {value: "radial", label: qsTr("Radial")},
                              {value: "mesh", label: qsTr("Mesh")}]
                    onPicked: value => picker.shape = value
                }
                Adjust {
                    label: qsTr("Angle")
                    maximum: 360
                    amount: picker.angle
                    suffix: "°"
                    onAdjusted: number => picker.angle = number
                }
                Row {
                    spacing: picker.ui.gap6
                    Repeater {
                        model: picker.stops.length
                        delegate: TextField {
                            id: field
                            required property int index
                            width: (form.width - picker.ui.gap6 * 3) / 4
                            height: picker.ui.fieldHeight
                            padding: picker.ui.gap4
                            text: picker.stops[index] || ""
                            color: picker.ui.text
                            font.pixelSize: picker.ui.small
                            font.family: picker.ui.uiFont
                            selectByMouse: true
                            validator: RegularExpressionValidator { regularExpression: /#[0-9A-Fa-f]{6}|accent|hue/ }
                            onActiveFocusChanged: {
                                if (activeFocus) picker.selectedStop = index
                                else if (!acceptableInput) text = picker.stops[index]
                            }
                            onTextEdited: if (acceptableInput) picker.setStop(index, text)
                            background: Rectangle {
                                radius: picker.ui.gap6
                                color: picker.ui.rest
                                border.color: !field.acceptableInput ? picker.ui.danger : picker.selectedStop === field.index
                                              ? picker.ui.accent : picker.ui.outline
                            }
                        }
                    }
                }
                Flow {
                    width: parent.width
                    spacing: picker.ui.gap6
                    Action {
                        text: qsTr("Accent")
                        swatch: picker.ui.accent
                        onClicked: picker.setStop(picker.selectedStop, "accent")
                    }
                    Action {
                        text: qsTr("Hue")
                        swatch: Qt.hsla(((picker.band.hue % 360) + 360) % 360 / 360, 165/255, 147/255, 1)
                        onClicked: picker.setStop(picker.selectedStop, "hue")
                    }
                    Action {
                        enabled: picker.stops.length < 4
                        opacity: enabled ? 1 : .4
                        text: qsTr("+ Stop")
                        onClicked: {
                            picker.selectedStop = picker.stops.length
                            picker.stops = picker.stops.concat([picker.stops.length === 2 ? "hue" : "#ffcd96"])
                        }
                    }
                    Action {
                        enabled: picker.stops.length > 2
                        opacity: enabled ? 1 : .4
                        text: qsTr("− Stop")
                        onClicked: {
                            picker.stops = picker.stops.filter((s, i) => i !== picker.selectedStop)
                            picker.selectedStop = 0
                        }
                    }
                }
            }
            Flow {
                visible: picker.mode === "image"
                width: form.width
                spacing: picker.ui.gap8
                Action {
                    text: qsTr("Choose cover image")
                    enabled: !!picker.band.root
                    onClicked: {
                        fileDialog.currentFolder = Covers.folderUrl(picker.band.root)
                        fileDialog.open()
                    }
                }
                Action {
                    text: qsTr("Paste image")
                    enabled: !!picker.band.root
                    onClicked: picker.importPhoto("")
                }
            }
            Column {
                Adjust {
                    label: qsTr("Grain")
                    maximum: 100
                    amount: picker.grain * 100
                    suffix: "%"
                    onAdjusted: number => picker.grain = number / 100
                }
                Adjust {
                    label: qsTr("Blur")
                    maximum: 40
                    amount: picker.blur
                    suffix: " px"
                    onAdjusted: number => picker.blur = number
                }
            }
            Caption {
                width: form.width
                text: picker.error
                visible: !!text
                color: picker.ui.danger
                wrapMode: Text.Wrap
            }
            Row {
                anchors.right: parent.right
                spacing: picker.ui.gap8
                Action { text: qsTr("Cancel"); onClicked: picker.close() }
                Action { objectName: "applyCover"; text: qsTr("Apply"); chosen: true; onClicked: picker.commit() }
            }
        }
    }
}
