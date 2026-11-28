#include "win_paint.h"

#include <algorithm>

namespace app {
namespace {

// A real brush rather than the stock DC_BRUSH: printer and PDF drivers ignore
// DC_BRUSH and draw nothing.
void fill(HDC dc, const RECT& rect, COLORREF color) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

// A rectangle outline `thickness` device units wide, drawn inside the rectangle.
// FrameRect is always one unit wide, which vanishes at printer resolutions.
void frame(HDC dc, const RECT& r, COLORREF color, int thickness) {
    int t = std::max(1, thickness);
    fill(dc, {r.left, r.top, r.right, std::min(r.bottom, r.top + t)}, color);
    fill(dc, {r.left, std::max(r.top, r.bottom - t), r.right, r.bottom}, color);
    fill(dc, {r.left, r.top, std::min(r.right, r.left + t), r.bottom}, color);
    fill(dc, {std::max(r.left, r.right - t), r.top, r.right, r.bottom}, color);
}

int hairline(int dpi) { return std::max(1, MulDiv(1, dpi, 96)); }

} // namespace

void paintLayoutBackground(const LayoutPaint& p) {
    const view::Layout& layout = *p.layout;
    const Theme& theme = *p.theme;
    HDC dc = p.dc;

    for (const view::Decoration& d : layout.decorations) {
        if (d.y + d.height < p.top || d.y > p.bottom) continue;
        RECT r = {d.x + p.originX, d.y + p.originY, d.x + d.width + p.originX,
                  d.y + d.height + p.originY};
        switch (d.type) {
            case view::DecorationType::Rule:
            case view::DecorationType::QuoteBar:
            case view::DecorationType::CodeBlockBg:
            case view::DecorationType::TableHeaderBg:
                fill(dc, r, theme.role(d.color));
                break;
            case view::DecorationType::TableBorder:
                frame(dc, r, theme.role(d.color), p.borderWidth);
                break;
            case view::DecorationType::Checkbox:
            case view::DecorationType::CheckboxChecked: {
                frame(dc, r, theme.role(view::ColorRole::Checkbox), p.borderWidth);
                if (d.type == view::DecorationType::CheckboxChecked) {
                    RECT inner = r;
                    InflateRect(&inner, -std::max(2, d.width / 4), -std::max(2, d.height / 4));
                    fill(dc, inner, theme.role(view::ColorRole::Link));
                }
                break;
            }
            case view::DecorationType::Image:
                if (p.images && d.imageIndex >= 0 &&
                    d.imageIndex < static_cast<int>(layout.images.size())) {
                    const std::wstring& source = layout.images[d.imageIndex].source;
                    if (p.flattenImages) {
                        p.images->drawFlattened(dc, source, r.left, r.top, d.width, d.height,
                                                theme.background);
                    } else {
                        p.images->draw(dc, source, r.left, r.top, d.width, d.height);
                    }
                }
                break;
        }
    }

    for (const view::Run& run : layout.runs) {
        if (run.style.background == view::ColorRole::None) continue;
        if (run.y + run.height < p.top || run.y > p.bottom) continue;
        RECT r = {run.x + p.originX, run.y + p.originY, run.x + run.width + p.originX,
                  run.y + run.height + p.originY};
        fill(dc, r, theme.role(run.style.background));
    }
}

void paintLayoutText(const LayoutPaint& p) {
    const view::Layout& layout = *p.layout;
    HDC dc = p.dc;

    SetBkMode(dc, TRANSPARENT);
    SetTextAlign(dc, TA_LEFT | TA_BASELINE);
    HGDIOBJ previousFont = nullptr;
    view::FontId currentFont = view::FontId::Count;
    const int thickness = hairline(p.dpi);

    for (const view::Run& run : layout.runs) {
        if (run.y + run.height < p.top || run.y > p.bottom) continue;
        if (run.text.empty()) continue;

        if (currentFont != run.style.font) {
            HGDIOBJ previous = SelectObject(dc, p.fonts->handle(run.style.font));
            if (!previousFont) previousFont = previous;
            currentFont = run.style.font;
        }
        COLORREF color = p.theme->role(run.style.color);
        SetTextColor(dc, color);
        int x = run.x + p.originX;
        int baseline = run.y + run.baseline + p.originY;
        TextOutW(dc, x, baseline, run.text.c_str(), static_cast<int>(run.text.size()));

        if (run.style.underline) {
            int y = baseline + std::max(1, MulDiv(2, p.dpi, 96));
            fill(dc, {x, y, x + run.width, y + thickness}, color);
        }
        if (run.style.strike) {
            int y = baseline - p.fonts->ascent(run.style.font) / 3;
            fill(dc, {x, y, x + run.width, y + thickness}, color);
        }
    }
    if (previousFont) SelectObject(dc, previousFont);
}

} // namespace app
