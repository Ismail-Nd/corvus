import QtQuick

// The settings the Settings sheet edits, in one object the window and its
// panes read (Main.qml exposes it as `window.settings`). Each value is kept
// in the app's settings through backend.uiState, so it survives a restart, and
// is a plain property, so whatever binds to it changes the moment the sheet
// does. The document font and text size stay where they always lived, on the
// backend (`editorFont`, the zoom), shared by every tab.
QtObject {
    id: store

    // The window: viewMode, library, workspace, current.
    property var host: null
    // The command registry, whose keyOverrides the hotkey editor writes.
    property var registry: null

    function read(key, fallback) {
        return typeof backend !== "undefined" && backend.uiState ? backend.uiState(key, fallback) : fallback;
    }
    // INI settings hand numbers back as text.
    function readNumber(key, fallback) {
        const n = Number(read(key, fallback));
        return isNaN(n) ? fallback : n;
    }
    function write(key, value) {
        if (typeof backend !== "undefined" && backend.setUiState) backend.setUiState(key, value);
    }

    // Editor. measure: characters per line, 0 for the window's full width.
    property int measure: readNumber("prefs/measure", 72)
    // "last" keeps the mode the window was left in; otherwise every window
    // opens in this one.
    property string defaultViewMode: read("prefs/defaultViewMode", "last")
    // What Tab types outside a list: "tab", "2" or "4" spaces.
    property string indent: read("prefs/indent", "tab")
    property bool openHome: read("prefs/openHome", true)
    property bool autoOpenSource: read("prefs/autoOpenSource", false)
    // Text spacing (Settings › Editor). Line spacing is a percent of the
    // font's line height and lives in the C++ editor, so it goes through
    // backend.setLineSpacing; the rest are percents of the text size.
    property int lineSpacing: readNumber("prefs/lineSpacing", 150)
    property int letterSpacing: readNumber("prefs/letterSpacing", 0)
    property int wordSpacing: readNumber("prefs/wordSpacing", 0)
    property int paragraphSpacing: readNumber("prefs/paragraphSpacing", 0)
    function setLineSpacing(percent) {
        lineSpacing = percent;
        if (typeof backend !== "undefined" && backend.setLineSpacing) backend.setLineSpacing(percent);
    }
    function resetSpacing() {
        setLineSpacing(150);
        set("letterSpacing", 0);
        set("wordSpacing", 0);
        set("paragraphSpacing", 0);
    }
    // The Created · Edited line under a note's title.
    property bool showMetaLine: read("prefs/showMetaLine", true)

    // Files & links. newNoteLocation: "root", "current" (the folder that
    // is open, Main.qml's openFolder) or "folder" (newNoteFolder, relative to the vault).
    property string newNoteLocation: read("prefs/newNoteLocation", "current")
    property string newNoteFolder: read("prefs/newNoteFolder", "")
    // Where pasted and dropped images go, relative to the vault (W2-C).
    property string attachmentsFolder: read("attachmentsFolder", "attachments")
    // How a [[ completion writes its target: the shortest unique name, the
    // path relative to the note, or the path from the vault's root.
    property string linkFormat: read("prefs/linkFormat", "shortest")
    // "wiki" writes [[Note]]; "markdown" writes [Note](Note.md).
    property string linkStyle: read("prefs/linkStyle", "wiki")
    property bool updateLinksOnRename: read("prefs/updateLinksOnRename", true)
    property bool confirmTrash: read("prefs/confirmTrash", true)

    readonly property var keys: ({
        openHome: "prefs/openHome", measure: "prefs/measure", defaultViewMode: "prefs/defaultViewMode", indent: "prefs/indent",
        autoOpenSource: "prefs/autoOpenSource",
        showMetaLine: "prefs/showMetaLine", newNoteLocation: "prefs/newNoteLocation",
        newNoteFolder: "prefs/newNoteFolder", attachmentsFolder: "attachmentsFolder",
        linkFormat: "prefs/linkFormat", linkStyle: "prefs/linkStyle",
        updateLinksOnRename: "prefs/updateLinksOnRename", confirmTrash: "prefs/confirmTrash",
        letterSpacing: "prefs/letterSpacing", wordSpacing: "prefs/wordSpacing",
        paragraphSpacing: "prefs/paragraphSpacing"
    })
    function set(name, value) {
        store[name] = value;
        write(keys[name], value);
    }

    // The document font presets (spec §6.2): Mono, Sans, Serif, or any
    // family the writer picks.
    // (sansFamily and serifFamily are the families main.cpp found.)
    readonly property string monoFont: "IBM Plex Mono"
    readonly property string sansFont: typeof sansFamily === "string" ? sansFamily : "sans-serif"
    readonly property string serifFont: typeof serifFamily === "string" ? serifFamily : "serif"
    readonly property string editorFont: typeof backend !== "undefined" ? backend.editorFont : monoFont
    // Bundled with Corvus (main.cpp), so they are always there.
    readonly property string interFont: "Inter"
    readonly property string poppinsFont: "Poppins"
    readonly property string fontPreset: editorFont === monoFont ? "mono"
                                       : editorFont === interFont ? "inter"
                                       : editorFont === poppinsFont ? "poppins"
                                       : editorFont === sansFont ? "sans"
                                       : editorFont === serifFont ? "serif" : "custom"
    function setFontPreset(preset) {
        const family = preset === "sans" ? sansFont : preset === "serif" ? serifFont
                     : preset === "inter" ? interFont : preset === "poppins" ? poppinsFont : monoFont;
        if (typeof backend !== "undefined") backend.editorFont = family;
    }

    // The text Tab inserts outside a list.
    readonly property string indentText: indent === "2" ? "  " : indent === "4" ? "    " : "\t"

    // The folder, relative to the vault, a new note made without one lands in.
    function newNoteFolderPath() {
        if (newNoteLocation === "folder") return newNoteFolder.replace(/^\/+|\/+$/g, "");
        return newNoteLocation === "current" && host && host.openFolder ? host.openFolder : "";
    }

    function stripExtension(path) { return path.replace(/\.(md|markdown)$/i, ""); }
    function vaultRelative(path) {
        const root = host && host.workspace ? host.workspace.folderPath : "";
        return root !== "" && path.startsWith(root + "/") ? path.slice(root.length + 1) : path;
    }
    // `path` relative to the folder of `fromPath`, both absolute.
    function relativeTo(path, fromPath) {
        const from = fromPath.split("/").slice(0, -1);
        const to = path.split("/");
        let common = 0;
        while (common < from.length && common < to.length - 1 && from[common] === to[common]) ++common;
        const up = from.length - common;
        return (up === 0 ? "" : "../".repeat(up)) + to.slice(common).join("/");
    }
    // A link target for the note at `path`, written from the note at
    // `fromPath`, in the chosen format, without the extension for wiki links.
    function linkTarget(path, fromPath, shortest) {
        if (linkFormat === "relative" && fromPath) return relativeTo(path, fromPath);
        if (linkFormat === "absolute") return vaultRelative(path);
        return shortest || stripExtension(vaultRelative(path)).split("/").pop() + ".md";
    }
    // The whole link the [[ completion writes for a chosen note (`path` empty
    // for a note that doesn't exist yet, named `name`).
    function formatLink(path, name, title, fromPath) {
        if (linkStyle !== "markdown")
            return "[[" + (path ? stripExtension(linkTarget(path, fromPath, name)) : name) + "]]";
        const target = path ? linkTarget(path, fromPath, "") : name + ".md";
        return "[" + (title || name) + "](" + encodeURI(target) + ")";
    }

    // Hotkeys: the keys a command has in place of its defaults, kept as JSON.
    function setKeys(id, sequences) {
        if (!registry) return;
        const overrides = Object.assign({}, registry.keyOverrides);
        const d = registry.definition(id);
        if (d && JSON.stringify(d.keys) === JSON.stringify(sequences)) delete overrides[id];
        else overrides[id] = sequences;
        registry.keyOverrides = overrides;
        write("keyOverrides", JSON.stringify(overrides));
    }
    function resetKeys(id) {
        if (!registry) return;
        const overrides = Object.assign({}, registry.keyOverrides);
        delete overrides[id];
        registry.keyOverrides = overrides;
        write("keyOverrides", JSON.stringify(overrides));
    }
    function resetAllKeys() {
        if (!registry) return;
        registry.keyOverrides = {};
        write("keyOverrides", "{}");
    }

    Component.onCompleted: {
        if (host && defaultViewMode !== "last" && ["live", "source", "read"].indexOf(defaultViewMode) >= 0)
            host.viewMode = defaultViewMode;
    }
}
