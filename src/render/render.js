"use strict";
let result;
async function draw({ kind, source, ink, accent, paper }) {
    result = null;
    const box = document.getElementById("content");
    box.replaceChildren();
    box.style.color = ink;
    try {
        if (kind === "mermaid") {
            mermaid.initialize({
                startOnLoad: false, securityLevel: "strict", suppressErrorRendering: true,
                theme: "base", fontFamily: "sans-serif", htmlLabels: false,
                themeVariables: {
                    background: paper, primaryColor: paper, primaryTextColor: ink,
                    primaryBorderColor: accent, textColor: ink, lineColor: accent,
                    edgeLabelBackground: paper, actorBkg: paper, actorTextColor: ink,
                    actorBorder: accent, actorLineColor: accent, signalColor: accent,
                    signalTextColor: ink, labelTextColor: ink, labelBoxBkgColor: paper
                }
            });
            const diagram = await mermaid.render("diagram", source);
            box.innerHTML = diagram.svg;
            const svg = box.querySelector("svg");
            svg.style.maxWidth = "none";
            svg.setAttribute("width", svg.viewBox.baseVal.width);
            svg.setAttribute("height", svg.viewBox.baseVal.height);
        } else {
            katex.render(source, box, {
                output: "html", displayMode: kind === "display",
                throwOnError: true, trust: false, maxSize: 100
            });
        }
        box.getBoundingClientRect();
        await document.fonts.ready;
        result = { width: box.offsetWidth + 2, height: box.offsetHeight + 2 };
    } catch (e) {
        result = { error: String(e.message || e).slice(0, 180) };
    }
}
