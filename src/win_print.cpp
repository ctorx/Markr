#include "win_print.h"

#include "layout.h"
#include "win_paint.h"
#include "win_theme.h"

#include <algorithm>
// objbase.h must come first: commdlg.h declares PRINTDLGEX only when COM's
// interface macros are already defined.
#include <objbase.h>
#include <commdlg.h>
#include <vector>

namespace app {
namespace {

// Where things go on a page, in the logical units the job draws in. Those are
// square: `dpi` units per inch on both axes, whatever the device's own
// resolution (see applyMapping).
struct PageGeometry {
    int dpi = 96;
    int deviceDpiX = 96;
    int deviceDpiY = 96;
    // The text area, inside the margins.
    RECT body = {0, 0, 0, 0};
    // Baseline of the page number, inside the bottom margin.
    int footerBaseline = 0;

    int bodyWidth() const { return body.right - body.left; }
    int bodyHeight() const { return body.bottom - body.top; }
};

// Three-quarter-inch margins on every side, measured from the paper's edge.
constexpr int kMarginEighths = 6;

PageGeometry measurePage(HDC dc) {
    PageGeometry g;
    g.deviceDpiX = GetDeviceCaps(dc, LOGPIXELSX);
    g.deviceDpiY = GetDeviceCaps(dc, LOGPIXELSY);
    if (g.deviceDpiX <= 0) g.deviceDpiX = 96;
    if (g.deviceDpiY <= 0) g.deviceDpiY = 96;
    g.dpi = g.deviceDpiY;

    auto logicalX = [&](int deviceUnits) { return MulDiv(deviceUnits, g.dpi, g.deviceDpiX); };
    int printableWidth = logicalX(GetDeviceCaps(dc, HORZRES));
    int printableHeight = GetDeviceCaps(dc, VERTRES);
    int paperWidth = logicalX(GetDeviceCaps(dc, PHYSICALWIDTH));
    int paperHeight = GetDeviceCaps(dc, PHYSICALHEIGHT);
    int offsetX = logicalX(GetDeviceCaps(dc, PHYSICALOFFSETX));
    int offsetY = GetDeviceCaps(dc, PHYSICALOFFSETY);
    if (paperWidth <= 0 || paperHeight <= 0) {
        // Not a real printer: treat the whole surface as the paper.
        paperWidth = printableWidth;
        paperHeight = printableHeight;
        offsetX = offsetY = 0;
    }

    // DC coordinates start at the printable area's corner, not the paper's.
    int margin = g.dpi * kMarginEighths / 8;
    g.body.left = std::max(0, margin - offsetX);
    g.body.top = std::max(0, margin - offsetY);
    g.body.right = std::min(printableWidth, paperWidth - margin - offsetX);
    g.body.bottom = std::min(printableHeight, paperHeight - margin - offsetY);
    // A tiny or odd page still gets a usable text area.
    if (g.body.right - g.body.left < g.dpi) g.body.right = g.body.left + g.dpi;
    if (g.body.bottom - g.body.top < g.dpi) g.body.bottom = g.body.top + g.dpi;

    g.footerBaseline = std::min(paperHeight - offsetY - g.dpi * 2 / 5,
                                printableHeight - g.dpi / 20);
    return g;
}

// Makes logical units square when the device's resolution is not (600x1200
// printers exist), so fonts and layout keep their proportions. Printer DCs
// may reset attributes at each page, so this runs per page as well.
void applyMapping(HDC dc, const PageGeometry& g) {
    if (g.deviceDpiX == g.dpi) return;
    SetMapMode(dc, MM_ANISOTROPIC);
    SetWindowExtEx(dc, g.dpi, g.dpi, nullptr);
    SetViewportExtEx(dc, g.deviceDpiX, g.deviceDpiY, nullptr);
}

HFONT createFont(const wchar_t* family, int pointsTimesTen, int dpi) {
    LOGFONTW lf = {};
    lf.lfHeight = -MulDiv(pointsTimesTen, dpi, 720);
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = DEFAULT_QUALITY;
    wcsncpy_s(lf.lfFaceName, family, _TRUNCATE);
    return CreateFontIndirectW(&lf);
}

void drawPageNumber(HDC dc, const PageGeometry& g, HFONT font, int page, int count) {
    wchar_t label[64];
    swprintf_s(label, L"Page %d of %d", page, count);
    HGDIOBJ previous = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(110, 110, 110));
    SetTextAlign(dc, TA_CENTER | TA_BASELINE);
    TextOutW(dc, (g.body.left + g.body.right) / 2, g.footerBaseline, label,
             static_cast<int>(wcslen(label)));
    SelectObject(dc, previous);
}

// Runs a print job of `pageCount` pages. paintPage(index) draws one page's
// body, clipped to the text area; the page number is added after it.
template <typename PaintPage>
bool runJob(const PrintJob& job, const PageGeometry& g, int pageCount, PaintPage paintPage) {
    HDC dc = job.dc;
    DOCINFOW info = {};
    info.cbSize = sizeof(info);
    info.lpszDocName = job.title.c_str();
    info.lpszOutput = job.outputPath.empty() ? nullptr : job.outputPath.c_str();
    if (StartDocW(dc, &info) <= 0) return false;

    HFONT footerFont = createFont(L"Segoe UI", 80, g.dpi);
    bool ok = true;
    for (int i = 0; i < pageCount && ok; ++i) {
        if (StartPage(dc) <= 0) {
            ok = false;
            break;
        }
        applyMapping(dc, g);
        int saved = SaveDC(dc);
        IntersectClipRect(dc, g.body.left, g.body.top, g.body.right, g.body.bottom);
        paintPage(i);
        RestoreDC(dc, saved);
        drawPageNumber(dc, g, footerFont, i + 1, pageCount);
        if (EndPage(dc) <= 0) ok = false;
    }
    DeleteObject(footerFont);

    if (ok) ok = EndDoc(dc) > 0;
    else AbortDoc(dc);
    return ok;
}

// Image sizes in printer units. The view shows an image's pixels one to one at
// 96 DPI, so on paper a pixel is 1/96 inch.
struct PrintImageSource : view::IImageSource {
    PrintImageSource(ImageStore& store, int dpi) : store_(store), dpi_(dpi) {}

    bool imageSize(const std::wstring& source, int* width, int* height) override {
        int w = 0, h = 0;
        if (!store_.imageSize(source, &w, &h)) return false;
        if (width) *width = MulDiv(w, dpi_, 96);
        if (height) *height = MulDiv(h, dpi_, 96);
        return true;
    }

private:
    ImageStore& store_;
    int dpi_;
};

// The reading view's spacing (DocumentView::relayout), at the printer's DPI
// and without padding: the page margins take its place.
view::Metrics printMetrics(int dpi) {
    auto scale = [dpi](int value) { return MulDiv(value, dpi, 96); };
    view::Metrics m;
    m.padding = 0;
    m.maxContentWidth = 0;
    m.blockSpacing = scale(12);
    m.headingRuleGap = scale(9);
    m.headingRuleSpacing = scale(16);
    m.sectionSpacing = scale(20);
    m.listIndent = scale(26);
    m.quoteIndent = scale(18);
    m.quoteBarWidth = std::max(2, scale(5));
    m.codePadding = scale(16);
    m.cellPadding = scale(8);
    m.ruleThickness = std::max(1, scale(1));
    m.checkboxSize = scale(13);
    return m;
}

// Expands tabs to 4-column stops, so source indentation survives on paper.
std::wstring expandTabs(const std::wstring& line) {
    std::wstring out;
    out.reserve(line.size());
    for (wchar_t c : line) {
        if (c == L'\t') {
            out.append(4 - out.size() % 4, L' ');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

// Splits text into printed lines no wider than `width`, preferring to break
// after a space. Long lines continue on the next printed line.
std::vector<std::wstring> wrapLines(HDC dc, const std::wstring& text, int width) {
    std::vector<std::wstring> out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        line = expandTabs(line);

        if (line.empty()) out.emplace_back();
        size_t pos = 0;
        while (pos < line.size()) {
            int remaining = static_cast<int>(line.size() - pos);
            int fit = 0;
            SIZE size = {};
            GetTextExtentExPointW(dc, line.c_str() + pos, remaining, width, &fit, nullptr, &size);
            size_t take;
            if (fit >= remaining) {
                take = static_cast<size_t>(remaining);
            } else {
                take = static_cast<size_t>(std::max(1, fit));
                size_t space = line.find_last_of(L' ', pos + take - 1);
                if (space != std::wstring::npos && space > pos) take = space + 1 - pos;
                // Never split a surrogate pair.
                if (take > 1 && IS_LOW_SURROGATE(line[pos + take])) --take;
            }
            out.push_back(line.substr(pos, take));
            pos += take;
        }

        if (end == text.size()) break;
        start = end + 1;
    }
    return out;
}

} // namespace

PrinterChoice::~PrinterChoice() {
    if (devMode_) GlobalFree(devMode_);
    if (devNames_) GlobalFree(devNames_);
}

HDC PrinterChoice::choose(HWND owner) {
    // The print dialog is a COM object and wants an apartment-threaded caller.
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    PRINTDLGEXW pd = {};
    pd.lStructSize = sizeof(pd);
    pd.hwndOwner = owner;
    pd.hDevMode = devMode_;
    pd.hDevNames = devNames_;
    pd.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION | PD_NOCURRENTPAGE |
               PD_USEDEVMODECOPIESANDCOLLATE;
    pd.nCopies = 1;
    pd.nStartPage = START_PAGE_GENERAL;
    HRESULT hr = PrintDlgExW(&pd);

    // The dialog may replace the handles; keep whatever it returns.
    devMode_ = pd.hDevMode;
    devNames_ = pd.hDevNames;
    if (SUCCEEDED(com)) CoUninitialize();

    if (FAILED(hr) || pd.dwResultAction != PD_RESULT_PRINT) {
        if (pd.hDC) DeleteDC(pd.hDC);
        return nullptr;
    }
    return pd.hDC;
}

HDC createPdfPrinterDc() {
    return CreateDCW(L"WINSPOOL", L"Microsoft Print to PDF", nullptr, nullptr);
}

bool printMarkdown(const PrintJob& job, const md::Document& doc, ImageStore& images) {
    PageGeometry g = measurePage(job.dc);

    FontCache fonts;
    fonts.rebuild(g.dpi);
    PrintImageSource scaledImages(images, g.dpi);
    view::Layout layout =
        view::buildLayout(doc, fonts, printMetrics(g.dpi), g.bodyWidth(), &scaledImages);
    std::vector<view::PageSlice> pages = view::paginate(layout, g.bodyHeight());

    // Paper is white: print with the light theme even when Windows is dark.
    Theme theme = makeTheme(false);

    return runJob(job, g, static_cast<int>(pages.size()), [&](int index) {
        const view::PageSlice& slice = pages[static_cast<size_t>(index)];
        // A page that ends early (to keep a line or heading whole) must not
        // show the start of the next page's content below its break.
        IntersectClipRect(job.dc, g.body.left, g.body.top, g.body.right,
                          g.body.top + (slice.bottom - slice.top));
        LayoutPaint paint;
        paint.dc = job.dc;
        paint.layout = &layout;
        paint.fonts = &fonts;
        paint.theme = &theme;
        paint.images = &images;
        paint.dpi = g.dpi;
        paint.borderWidth = std::max(1, MulDiv(1, g.dpi, 96));
        paint.originX = g.body.left;
        paint.originY = g.body.top - slice.top;
        paint.top = slice.top;
        paint.bottom = slice.bottom;
        paint.flattenImages = true;
        paintLayoutBackground(paint);
        paintLayoutText(paint);
    });
}

bool printPlainText(const PrintJob& job, const std::wstring& text) {
    PageGeometry g = measurePage(job.dc);
    HFONT font = createFont(monospaceFontFamily(), 100, g.dpi);

    // Measure in the DC itself, with the same mapping the pages will use.
    applyMapping(job.dc, g);
    HGDIOBJ previous = SelectObject(job.dc, font);
    TEXTMETRICW tm = {};
    GetTextMetricsW(job.dc, &tm);
    int lineHeight = std::max(1, static_cast<int>(tm.tmHeight + tm.tmExternalLeading));
    std::vector<std::wstring> lines = wrapLines(job.dc, text, g.bodyWidth());
    SelectObject(job.dc, previous);

    int perPage = std::max(1, g.bodyHeight() / lineHeight);
    int pageCount = std::max(1, static_cast<int>((lines.size() + perPage - 1) / perPage));

    bool ok = runJob(job, g, pageCount, [&](int index) {
        HGDIOBJ old = SelectObject(job.dc, font);
        SetBkMode(job.dc, TRANSPARENT);
        SetTextColor(job.dc, RGB(0, 0, 0));
        SetTextAlign(job.dc, TA_LEFT | TA_TOP);
        size_t first = static_cast<size_t>(index) * static_cast<size_t>(perPage);
        size_t last = std::min(lines.size(), first + static_cast<size_t>(perPage));
        for (size_t i = first; i < last; ++i) {
            if (lines[i].empty()) continue;
            int y = g.body.top + static_cast<int>(i - first) * lineHeight;
            TextOutW(job.dc, g.body.left, y, lines[i].c_str(), static_cast<int>(lines[i].size()));
        }
        SelectObject(job.dc, old);
    });
    DeleteObject(font);
    return ok;
}

} // namespace app
