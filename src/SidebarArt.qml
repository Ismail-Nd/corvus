import QtQuick

// Both the thumbnails and the full sidebar use the same normalized drawing.
// Only the artwork is translucent. Search, vault name and icons stay crisp.
Canvas {
    id: art
    property var ui: null
    property string style: ui ? ui.sidebarStyle : "classic"
    property bool preview: false
    property real corner: preview ? 7 : (ui ? ui.islandRadius : 0)
    readonly property bool dark: ui ? ui.dark : true
    visible: style !== "classic"
    opacity: (preview ? 1 : 0.60) * (dark ? 1 : 0.72)
    onStyleChanged: requestPaint()
    onCornerChanged: requestPaint()
    onVisibleChanged: if (visible) requestPaint()
    onPaint: {
        const ctx = getContext("2d");
        ctx.reset();
        if (!visible || !width || !height) return;
        ctx.save();
        ctx.beginPath();
        ctx.roundedRect(0, 0, width, height, corner, corner);
        ctx.clip();
        const w = width, h = height;
        // A rotated, elliptical falloff, with a bright core and long soft edges.
        function glow(x, y, rx, ry, angle, core, mid) {
            ctx.save();
            ctx.translate(w * x, h * y);
            ctx.rotate(angle);
            ctx.scale(w * rx, h * ry);
            const g = ctx.createRadialGradient(0, 0, 0, 0, 0, 1);
            g.addColorStop(0, core);
            g.addColorStop(0.44, mid);
            g.addColorStop(1, "rgba(0,0,0,0)");
            ctx.fillStyle = g;
            ctx.fillRect(-1, -1, 2, 2);
            ctx.restore();
        }

        if (style === "nightly") {
            glow(.36, .02, .92, .83, 0, "#534ac6", "rgba(62,50,171,.67)");
            glow(.65, -.1, .54, .52, 0, "#89b8ff", "rgba(54,111,236,.4)");
            for (let i = 1; i <= 38; ++i) {
                const x = ((i * 227) % 101) / 101;
                const y = ((i * 71) % 89) / 183;
                const r = (i % 5 === 0 ? .85 : .46) * Math.max(1, h / 86);
                ctx.fillStyle = Qt.rgba(.92, .97, 1, .96 - y * 1.7);
                ctx.beginPath();
                ctx.arc(w * x, h * y, r, 0, 2 * Math.PI);
                ctx.fill();
            }
        } else if (style === "daylight") {
            glow(.6, -.05, .96, .86, 0, "#ff9163", "rgba(216,96,99,.45)");
            glow(.76, -.02, .51, .59, 0, "#fff8c7", "rgba(255,178,74,.55)");
            glow(.78, .02, .15, .18, 0, "#fffce6", "rgba(255,235,149,.5)");
        } else if (style === "aurora") {
            const slope = Math.atan2(-.34 * h, w);
            glow(.4, .2, .88, .53, slope, "#304379", "rgba(52,48,169,.7)");
            glow(.46, .26, .73, .18, slope, "#847bff", "rgba(67,111,228,.62)");
            glow(.45, .14, .72, .15, slope, "#5ae5cd", "rgba(30,181,174,.7)");
            glow(.77, .06, .36, .11, -slope, "#87fae4", "rgba(88,215,186,.43)");
        } else if (style === "liftoff") {
            glow(.43, 0, 1, .73, 0, "#445d89", "rgba(66,78,116,.45)");
            glow(.65, .42, .37, .48, -.3, "#e18b5c", "rgba(163,83,57,.33)");
            glow(.68, .16, .095, .59, .12, "#ffe9ba", "rgba(250,170,99,.61)");
            const x = .69 * w;
            const streak = ctx.createLinearGradient(x, 0, x, .73 * h);
            streak.addColorStop(0, "white");
            streak.addColorStop(.25, "#ffedbc");
            streak.addColorStop(1, "rgba(255,124,55,0)");
            ctx.fillStyle = streak;
            ctx.beginPath();
            ctx.moveTo(x, 0);
            ctx.lineTo(x + .03 * w, .69 * h);
            ctx.lineTo(x - .075 * w, .69 * h);
            ctx.closePath();
            ctx.fill();
        }
        ctx.restore();
    }
}
