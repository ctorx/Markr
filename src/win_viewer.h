// The two windows that make up the viewer: the scrolling document view and the
// frame that hosts the menu, the search bar and the view.
#pragma once

#include "layout.h"
#include "md_export.h"
#include "md_types.h"
#include "search.h"
#include "win_chrome.h"
#include "win_editor.h"
#include "win_outline.h"
#include "win_print.h"
#include "win_settings.h"
#include "win_text.h"
#include "win_theme.h"
#include "win_update.h"

#include <functional>
#include <string>
#include <vector>
#include <windows.h>

namespace app {

// Reads a document as UTF-8, honouring the common byte order marks.
std::string readDocumentFile(const std::wstring& path, bool* ok);

class DocumentView {
public:
    static bool registerWindowClass(HINSTANCE instance);

    HWND create(HWND parent, HINSTANCE instance);
    HWND hwnd() const { return hwnd_; }

    bool loadFile(const std::wstring& path);
    void showWelcome();
    void reload();
    // Renders text that is not (yet) on disk — the editor's unsaved buffer.
    void showText(std::string utf8, const std::wstring& path);
    const std::wstring& filePath() const { return path_; }

    // The parsed document and its image loader, for printing.
    const md::Document& document() const { return document_; }
    ImageStore& imageStore() { return images_; }

    void selectAll();

    void setTheme(const Theme& theme);
    void setDpi(int dpi);

    // Document width mode and adjustable width, shared with the editor.
    void setPageLayout(const PageLayout& layout);
    // Fired while the user drags a page edge, with the new adjustable text
    // width in logical pixels at 100% zoom.
    void setOnPageWidthDragged(std::function<void(int)> callback) {
        onPageWidthDragged_ = std::move(callback);
    }

    // Reading zoom, as a percentage of the theme's base font sizes.
    int zoomPercent() const { return zoomPercent_; }
    void setZoomPercent(int percent);
    void adjustZoom(int delta);

    // History navigation for in-document anchors and links to other files.
    void goBack();
    void goForward();

    bool hasSelection() const { return selectionStart() != selectionEnd(); }
    void copySelection() const;
    // Right-click alternatives: the markdown behind the selection, or the
    // selection as rich text for editors that accept it.
    void copySelectionMarkdown() const;
    void copySelectionFormatted() const;

    // Document outline, for the navigation panel.
    const std::vector<view::OutlineEntry>& outline() const { return layout_.outline; }
    int activeOutlineIndex() const;
    void scrollToOutlineEntry(size_t index);

    // Notepad-style find: returns false when the term is not present.
    bool findText(const std::wstring& needle, bool forward);
    void clearSearch();

private:
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    void setDocument(std::string utf8, const std::wstring& path);
    void notifyParent(int command) const;
    void relayout();
    void relayoutKeepingPosition();

    void activateLink(const std::wstring& url);
    bool jumpToAnchor(const std::wstring& anchor, bool recordHistory);
    void navigateToFile(const std::wstring& path, const std::wstring& anchor);
    void recordHistory();
    void restoreHistory(const std::wstring& path, int scroll);
    void rememberFileStamp();
    bool fileChangedOnDisk() const;
    int contentDpi() const { return MulDiv(dpi_, zoomPercent_, 100); }
    void onPaint();
    void paintContent(HDC dc, const RECT& client);
    // The page in client coordinates: the text column plus its padding,
    // clipped to the client. Equal to the client when there is no canvas.
    RECT pageRect() const;
    // -1 or +1 when x is on the left or right page edge of an adjustable
    // page, 0 otherwise.
    int pageEdgeAt(int x) const;
    void updateScrollBar();
    void scrollBy(int delta);
    void scrollTo(int position);
    void ensureRangeVisible(size_t from, size_t to);
    size_t hitTest(int x, int y) const;
    void selectWordAt(size_t index);
    void showSelectionMenu(int screenX, int screenY);
    // Where a keyboard-invoked context menu should appear: the top-left of the
    // selection, in screen coordinates.
    POINT selectionMenuPoint() const;
    size_t selectionStart() const { return selectionAnchor_ < selectionFocus_ ? selectionAnchor_ : selectionFocus_; }
    size_t selectionEnd() const { return selectionAnchor_ < selectionFocus_ ? selectionFocus_ : selectionAnchor_; }
    int clientHeight() const;
    // Content scales with zoom; chrome does not.
    int scale(int value) const { return MulDiv(value, contentDpi(), 96); }

    struct HistoryEntry {
        std::wstring path;
        int scrollY = 0;
    };

    HWND hwnd_ = nullptr;
    md::Document document_;
    view::Layout layout_;
    FontCache fonts_;
    ImageStore images_;
    Theme theme_;
    std::wstring path_;

    int dpi_ = 96;
    int zoomPercent_ = 100;
    int scrollY_ = 0;

    std::vector<HistoryEntry> back_;
    std::vector<HistoryEntry> forward_;

    FILETIME lastWriteTime_ = {0, 0};
    unsigned long long lastFileSize_ = 0;

    size_t selectionAnchor_ = 0;
    size_t selectionFocus_ = 0;
    bool selecting_ = false;
    bool dragMoved_ = false;

    std::wstring searchTerm_;
    std::vector<view::Match> matches_;
    int currentMatch_ = -1;

    PageLayout pageLayout_;
    // A page-edge drag in progress: which edge, and where it started.
    int resizeSide_ = 0;
    int resizeStartX_ = 0;
    int resizeStartWidth_ = 0;
    std::function<void(int)> onPageWidthDragged_;
};

class AppWindow {
public:
    bool create(HINSTANCE instance, int showCommand, const std::wstring& initialFile);
    int runMessageLoop();

private:
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK searchEditProc(HWND hwnd, UINT message, WPARAM wParam,
                                           LPARAM lParam, UINT_PTR id, DWORD_PTR data);
    LRESULT handleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    void layoutChildren();
    void paintChrome(HDC dc);
    void applyTheme();
    void openFileDialog();
    void openPath(const std::wstring& path);
    void doSearch(bool forward);
    void updateTitle();
    void refreshOutline();
    void persistWindowState();
    // Pushes pageLayout_ to the view and the editor.
    void applyPageLayout();
    // About -> Check for Updates: asks GitHub on a background thread, then
    // offers to download, install and restart.
    void checkForUpdates();
    void onUpdateChecked(UpdateCheck* result);
    void onUpdateDownloaded(std::wstring* path, std::wstring* error);
    // File -> Print and File -> Export -> PDF. Both put out what the window
    // shows: the markdown source in edit mode, the rendered document otherwise.
    void printDocument();
    void exportPdf();
    // Sends the current document to `dc`, writing to outputPath when it is set.
    bool printTo(HDC dc, const std::wstring& outputPath);
    // The document's file name, or "Untitled".
    std::wstring documentName() const;
    void setEditMode(bool on);
    // Enables or disables the markdown-only features (outline, rendered view)
    // to match the type of the file the view holds.
    void applyFileKind(const std::wstring& path);
    // A fresh untitled in-memory document, opened in edit mode.
    void newDocument();
    void saveEditor();
    // Writes the buffer; asks for a path first when the document is untitled.
    // False when the user cancels the dialog or the write fails.
    bool saveEditorInternal();
    // False when the user cancels; saves or discards pending editor changes.
    bool confirmSaveDiscard();
    // The open file changed on disk: reload it silently when there are no
    // unsaved edits, otherwise ask (see promptForExternalChange).
    void onFileChangedOnDisk();
    // Asks whether to replace unsaved edits with the newer file on disk. Only
    // asks while the window is in the foreground; otherwise it waits for the
    // user to come back (WM_ACTIVATE).
    void promptForExternalChange();
    // Re-reads the open file into the view and, when it holds the same file,
    // the editor.
    void reloadFromDisk();
    // The search bar starts collapsed; the magnifier and Ctrl+F reveal it.
    void showSearch(bool show);
    int barHeight() const;
    int gutter() const { return scale(10); }
    int scale(int value) const { return MulDiv(value, dpi_, 96); }

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND searchField_ = nullptr;
    HWND searchButton_ = nullptr;
    HMENU fileMenu_ = nullptr;
    HMENU exportMenu_ = nullptr;
    HMENU editMenu_ = nullptr;
    HMENU viewMenu_ = nullptr;
    HMENU aboutMenu_ = nullptr;
    HACCEL accelerators_ = nullptr;
    HFONT uiFont_ = nullptr;
    HFONT menuFont_ = nullptr;
    HBRUSH fieldBrush_ = nullptr;

    DocumentView view_;
    EditorPane editor_;
    PrinterChoice printer_;
    OutlinePanel outline_;
    WindowChrome chrome_;
    Theme theme_;
    int dpi_ = 96;
    bool editMode_ = false;
    // False for non-markdown documents: the outline and the rendered view are
    // unavailable, and the window stays in edit mode.
    bool markdownFile_ = true;
    bool startExpanded_ = false;
    int startZoom_ = 100;
    int startEditorZoom_ = 100;
    bool startWordWrap_ = false;
    bool startLineNumbers_ = true;
    PageLayout pageLayout_;
    bool searchVisible_ = false;
    bool searchFailed_ = false;
    bool buttonHot_ = false;
    bool buttonPressed_ = false;
    // The file changed on disk while the editor had unsaved edits, and the
    // user has not been asked about it yet.
    bool externalChangePending_ = false;
    bool prompting_ = false;
    bool inMenuLoop_ = false;
    // An update check or download is running on a background thread.
    bool updateBusy_ = false;
};

} // namespace app
