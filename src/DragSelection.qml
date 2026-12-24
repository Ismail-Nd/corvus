import QtQuick

// Store document objects or full file paths so sorting and closing a tab
// cannot silently retarget a selection to a different note.
QtObject {
    property var items: []
    function toggle(value) {
        items = items.includes(value) ? items.filter(v => v !== value) : items.concat([value]);
    }
    function forDrag(value) {
        if (!items.includes(value)) clear();
        return items.length ? items.slice() : [value];
    }
    function clear() { items = []; }
}
