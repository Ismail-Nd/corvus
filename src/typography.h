#pragma once

#include <QtGlobal>

// The editor's line spacing, as a percent of the font's line height
// (Settings › Editor › Line spacing). Backend applies it to every block;
// the overlays that size themselves in lines read it from here.
namespace Typography {
qreal lineHeightPercent();
void setLineHeightPercent(qreal percent);
inline qreal lineRatio() { return lineHeightPercent() / 100.0; }
}
