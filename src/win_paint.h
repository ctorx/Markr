// Draws a laid-out document onto a device context. The on-screen view and the
// printer share it, so a printed page shows what the reading view shows.
#pragma once

#include "layout.h"
#include "win_text.h"
#include "win_theme.h"

#include <windows.h>

namespace app {

struct LayoutPaint {
    HDC dc = nullptr;
    const view::Layout* layout = nullptr;
    const FontCache* fonts = nullptr;
    const Theme* theme = nullptr;
    ImageStore* images = nullptr;
    // The DPI the layout was built for. Underlines and strikethroughs scale with it.
    int dpi = 96;
    // Width of table borders and checkbox outlines in device units. The screen
    // keeps them one pixel wide; a printer needs them thicker to show at all.
    int borderWidth = 1;
    // Where layout point (0, 0) lands on the device.
    int originX = 0;
    int originY = 0;
    // The band of layout coordinates worth drawing; anything outside is skipped.
    int top = 0;
    int bottom = 0;
    // Composites images over the page colour before drawing them, for devices
    // (printers) that cannot alpha-blend.
    bool flattenImages = false;
};

// Block decorations (rules, code and table backgrounds, borders, checkboxes,
// images) and inline backgrounds (code spans, highlights). The view draws its
// search and selection highlights between this and paintLayoutText.
void paintLayoutBackground(const LayoutPaint& paint);

// The text runs, with their underlines and strikethroughs.
void paintLayoutText(const LayoutPaint& paint);

} // namespace app
