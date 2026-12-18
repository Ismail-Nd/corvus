import QtQuick
import QtQuick.Pdf

PdfPageImage {
    id: image
    document: PdfDocument { source: image.parent?.pdf?.url || "" }
    currentFrame: Math.max(0, Math.min(document.pageCount, parent?.pdf?.page || 1) - 1)
    asynchronous: true
    fillMode: Image.PreserveAspectFit
    sourceSize.width: Math.max(1, Math.round(width))
}
