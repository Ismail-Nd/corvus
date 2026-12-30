import QtQuick
import Corvus.Editor 1.0

// All chrome dimensions use the interface scale. Document text and zoom
// use the backend's independent text scale.
QtObject {
    id: tokens

    objectName: "uiTokens"
    readonly property ThemeStore appearance: ThemeStore { source: typeof backend !== "undefined" ? backend : null }
    readonly property var colors: appearance.colors
    readonly property bool bloom: appearance.preset === "bloom"
    readonly property string headingFont: bloom ? "Liberation Serif" : uiFont
    readonly property real windowAlpha: 1 - appearance.transparency / 100
    readonly property bool grain: appearance.grain
    readonly property string sidebarStyle: appearance.sidebarStyle
    // A shaded desk separates the islands even on a completely opaque window.
    readonly property color deskColor: withAlpha(Qt.tint(background,
        Qt.rgba(0, 0, 0, dark ? 0.26 : 0.055)), windowAlpha)
    readonly property color islandFillTranslucent: withAlpha(islandFill, 0.68 + windowAlpha * 0.32)
    readonly property color sidebarFill: islandFillTranslucent

    property color background: colors.background || "#101010"
    property color foreground: colors.foreground || "#eeeeee"
    property color accent: colors.accent || "#5584aa"
    // Omarchy's selection_background; the keys-here selection fill. Falls
    // back to a strong ink fill when the theme has none.
    property color selectionColor: colors.selection || Qt.tint(background, Qt.rgba(foreground.r, foreground.g, foreground.b, 0.2))
    // The theme's blue (color4), for uppercase section labels.
    property color blue: colors.color4 || colors.blue || accent
    // The six inks of a drawing board, in the order its file numbers them.
    readonly property var boardInks: [foreground, danger, colors.color3 || "#d9a441", colors.color2 || "#6fae78", blue, colors.color5 || "#b18cf2"]
    // The colours a group of tabs can wear, by the number it is saved under.
    readonly property var groupColors: [blue, colors.color2 || "#6fae78", colors.color3 || "#d9a441", danger, colors.color5 || "#b18cf2", colors.color6 || "#5bb5b0"]
    readonly property var groupColorNames: [qsTr("Blue"), qsTr("Green"), qsTr("Yellow"), qsTr("Red"), qsTr("Purple"), qsTr("Teal")]
    function inkOn(c) { return 0.299 * c.r + 0.587 * c.g + 0.114 * c.b > 0.55 ? "#111111" : "#ffffff"; }
    // Ink on the accent: dark on a light accent, white on a dark one, since
    // a fixed white label is unreadable on a light accent.
    readonly property color accentForeground: (0.299 * accent.r + 0.587 * accent.g + 0.114 * accent.b) > 0.6 ? "#111111" : "#ffffff"
    property color danger: colors.red || colors.color1 || "#e06c75"
    property bool dark: appearance.dark
    readonly property bool light: !dark
    property real textScale: 1
    // Hyprland's window rounding; 0 on Omarchy's default, so corners stay
    // square unless the desktop rounds its windows.
    property int windowRadius: 0
    // The desktop's monospace font as fontconfig resolves it (Omarchy sets
    // it with `omarchy font`); set from main.cpp, empty in tests.
    property string systemFont: ""

    function ink(alpha) {
        return Qt.rgba(foreground.r, foreground.g, foreground.b, alpha);
    }
    // Fills (not text) are gentler on light backgrounds: the Monocode rule.
    function fill(alpha) {
        return ink(dark ? alpha : alpha * 0.7);
    }
    function s(pixels) {
        return Math.max(1, Math.round(pixels * textScale));
    }
    // Icons and the buttons that hold them, which Settings can enlarge alone.
    function ic(pixels) {
        return s(pixels * appearance.iconSize / 100);
    }
    // Text and lines stand out more when Settings asks for it.
    readonly property bool strong: appearance.contrast
    function withAlpha(c, alpha) {
        return Qt.rgba(c.r, c.g, c.b, alpha);
    }

    // Ink alphas from the design language: text.
    readonly property color text: foreground
    readonly property color muted: ink(strong ? 0.85 : 0.72)
    readonly property color icon: ink(strong ? 1 : 0.75)
    readonly property color disabled: ink(strong ? 0.5 : 0.35)
    readonly property color faint: ink(strong ? 0.8 : 0.7)

    // Fills.
    readonly property color pressed: fill(0.20)
    readonly property color hoverStrong: fill(0.14)   // hovered button, active tab, current row
    readonly property color selected: fill(0.14)      // the one "here" row, the active tab
    readonly property color rest: fill(0.08)          // button at rest, key cap
    readonly property color hover: fill(0.08)
    readonly property color chip: fill(0.06)
    readonly property color stripe: fill(0.03)
    readonly property color raised: dark ? ink(0.20) : "#ffffff"   // selected segment

    // Lines: always 1 px.
    readonly property color outline: ink(strong ? 0.5 : 0.12)                    // fields, floating surfaces
    readonly property color hairline: ink(strong ? 0.35 : dark ? 0.06 : 0.08)     // between regions

    // The Omarchy selection rule for rows chosen with keys: the theme's
    // selection fill, a 1 px foreground outline, and foreground text.
    readonly property color selection: selectionColor
    readonly property color selectionOutline: foreground
    readonly property color selectionText: foreground
    readonly property color sectionLabel: strong ? foreground : blue

    // Popovers and dialogs stay opaque, including over a glass sidebar.
    readonly property color page: background
    readonly property color panel: background
    readonly property color floating: Qt.tint(background, Qt.rgba(foreground.r, foreground.g, foreground.b, dark ? 0.06 : 0.0))
    readonly property color scrim: Qt.rgba(0, 0, 0, dark ? 0.5 : 0.15)

    // The two elevations, for MultiEffect or a drawn shadow.
    readonly property var shadowPopover: ({ y: 8, blur: 24, spread: -4, opacity: dark ? 0.25 : 0.12 })
    readonly property var shadowSheet: ({ y: 16, blur: 40, spread: -8, opacity: dark ? 0.30 : 0.18 })

    // Corners follow the windows: rows and buttons never round past 4 px.
    readonly property int radiusSmall: Math.min(4, windowRadius)
    readonly property int radiusCard: Math.min(4, windowRadius)
    readonly property int radiusThumb: Math.min(2, windowRadius)

    // Type, at 11 / 12 / 13 / 14 like Monodrive's caption, small, body, title,
    // in the desktop's font.
    readonly property string uiFont: typeof sansFamily === "string" ? sansFamily : "sans-serif"
    readonly property int caption: s(11)
    readonly property int small: s(12)
    readonly property int body: s(13)
    readonly property int title: s(14)
    // Counts line up: font.features: theme.tabularNumbers.
    readonly property var tabularNumbers: ({ "tnum": 1 })

    // Spacing: only 2, 4, 6, 8, 12, 16, 24.
    readonly property int gap2: s(2)
    readonly property int gap4: s(4)
    readonly property int gap6: s(6)
    readonly property int gap8: s(8)
    readonly property int gap12: s(12)
    readonly property int gap16: s(16)
    readonly property int gap24: s(24)

    // Islands sit on the desk. The document uses an opaque fill even on glass.
    readonly property int islandRadius: s(12)
    readonly property int islandGap: s(8)
    readonly property color islandFill: background
    readonly property color islandBorder: ink(strong ? 0.45 : 0.08)
    readonly property int pillHeight: Math.max(s(26), ic(26))
    readonly property int dockHeight: dockButton + s(10)
    readonly property int documentHeaderHeight: iconButton + s(6)
    readonly property var shadowIsland: ({ y: s(2), blur: s(6), opacity: dark ? 0.22 : 0.09 })
    readonly property var shadowDock: ({ y: s(4), blur: s(16), opacity: dark ? 0.40 : 0.16 })

    // Sizes.
    readonly property int rowHeight: Math.max(s(30), iconSize + s(10))
    readonly property int tallRowHeight: s(40)
    readonly property int barHeight: Math.max(s(40), iconButton + s(10))          // top bar, vault header, panel tabs
    readonly property int statusHeight: Math.max(s(30), iconButton + s(2))       // status bar, sidebar foot
    readonly property int viewTabsHeight: Math.max(s(34), iconButton + s(6))
    readonly property int toastHeight: s(36)
    readonly property int iconButton: ic(28)
    readonly property int iconSize: ic(18)
    readonly property int smallIconSize: ic(15)
    readonly property int smallButton: ic(24)
    readonly property int dockIcon: ic(20)
    readonly property int dockButton: ic(36)
    readonly property int fieldHeight: Math.max(s(28), iconSize + s(10))
    readonly property int tabHeight: ic(28)
    readonly property int sidebarWidth: s(248)
    readonly property int inspectorWidth: s(280)
    readonly property int rightPanelWidth: s(280)
    readonly property int inset: s(12)

    // Motion: only sheets, toasts and the side panels move.
    // The desktop scales touchpad scrolling down (Omarchy sets 0.4), which
    // made pages crawl under the fingers; scrolling views undo it.
    readonly property real touchpadScale: 2.5
    readonly property bool still: appearance.reduceMotion
    function ms(duration) { return still ? 0 : duration; }
    readonly property int enterDuration: ms(200)
    readonly property int exitDuration: ms(150)
}
