pragma ComponentBehavior: Bound
import QtQuick

// Keep the seed on the host so reactivating a tab restores the same pattern.
// Only visible Bloom accents allocate a raster surface.
Loader {
    id: dots
    required property var ui
    property bool show: true
    property string kind: "edge"
    readonly property real seed: Math.floor(Math.random() * 2147483646) + 1
    readonly property int strength: ui.appearance.texture
    readonly property color copper: ui.accent
    readonly property color ivory: ui.text
    readonly property int pitch: ui.s(kind === "wave" ? 5 : 4)
    visible: ui.bloom && show
    active: visible && width > 0 && height > 0
    opacity: ui.strong ? .45 : 1
    Accessible.ignored: true
    onStrengthChanged: item?.requestPaint()
    onCopperChanged: item?.requestPaint()
    onIvoryChanged: item?.requestPaint()
    onPitchChanged: item?.requestPaint()
    sourceComponent: Canvas {
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            let state = dots.seed
            function random() {
                state = state * 16807 % 2147483647
                return state / 2147483647
            }
            const phase = random() * 6.28
            const slope = .16 + random() * .15
            const step = dots.pitch
            const gain = [.52, 1, 1.55][dots.strength]
            for (let x = 0; x < width; x += step) {
                const u = x / width
                const crest = .5 + slope * Math.sin(7*u + phase) + .09 * Math.cos(18*u + phase)
                for (let y = 0; y < height; y += step) {
                    const v = (y + step/2) / height
                    const d = Math.abs(v - crest)
                    let density
                    if (dots.kind === "wave")
                        density = Math.min(1, u*1.6, v*6, (1-v)*6) * (.08 + Math.exp(-15*d*d) + .5*Math.exp(-190*(d-.28)**2))
                    else if (dots.kind === "rule")
                        density = (.25 + .75*(1-u)) * Math.exp(-18*(v-.5)**2)
                    else
                        density = u * (.22 + .8*Math.exp(-10*d*d))
                    const value = density * (.16 + random()*1.18) * gain
                    if (value < .09) continue
                    const size = Math.min(step-1, Math.round(value*3)+1)
                    ctx.fillStyle = random() < .45 ? dots.ivory : dots.copper
                    ctx.globalAlpha = Math.min(1, value)
                    ctx.fillRect(x, y, size, size)
                    if (size >= 3 && random() < .48)
                        ctx.clearRect(x+1, y+1, size-2, size-2)
                }
            }
        }
    }
}
