// Printing and PDF export. The rendered document prints as it reads in the
// view; the markdown source prints as plain monospace text. Both always use
// the light theme, on pages with fixed margins and a page number at the foot.
#pragma once

#include "md_types.h"
#include "win_text.h"

#include <string>
#include <windows.h>

namespace app {

// Remembers the printer and its settings between print jobs. Owns the global
// memory handles the print dialog hands back.
class PrinterChoice {
public:
    PrinterChoice() = default;
    ~PrinterChoice();
    PrinterChoice(const PrinterChoice&) = delete;
    PrinterChoice& operator=(const PrinterChoice&) = delete;

    // Shows the print dialog. Returns a printer DC for the chosen printer, or
    // nullptr when the user cancels. The caller deletes the DC.
    HDC choose(HWND owner);

private:
    HGLOBAL devMode_ = nullptr;
    HGLOBAL devNames_ = nullptr;
};

// A DC on the "Microsoft Print to PDF" printer, or nullptr when that printer
// is not installed. The caller deletes the DC.
HDC createPdfPrinterDc();

struct PrintJob {
    HDC dc = nullptr;
    // Shown in the print queue.
    std::wstring title;
    // Where the driver writes its output instead of printing: the PDF path
    // for an export. Empty for a real printer.
    std::wstring outputPath;
};

// Prints the rendered document. Images resolve through `images`, which must
// already point at the document's folder. False when the job fails to start
// or is aborted.
bool printMarkdown(const PrintJob& job, const md::Document& doc, ImageStore& images);

// Prints text as plain monospace lines, wrapping long lines at the margin.
bool printPlainText(const PrintJob& job, const std::wstring& text);

} // namespace app
