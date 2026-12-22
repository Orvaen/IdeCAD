#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "render/sheet_export.h"
#include "render/ui_canvas.h"

// The viewer of a drawing (the isometric of a pipe line, the assembly sheets
// of the steel): a window of its own, beside the model, that can go on
// another screen. The sheet shown stands in the middle, zoomed and moved
// with the mouse; the thumbnails of all the sheets are on the left, what the
// document is and the ways to send it out (PDF, picture, clipboard, another
// application) on the right. Both sides can be folded away.
class SheetWindow {
public:
    SheetWindow() = default;
    ~SheetWindow();
    SheetWindow(const SheetWindow&) = delete;
    SheetWindow& operator=(const SheetWindow&) = delete;

    // Shows these sheets, in the window already open if there is one.
    // "beside" is the window it first appears over; "folder" is where
    // "Save as" starts (the folder of the project).
    bool Show(HWND beside, SheetDocument document, const std::wstring& folder);
    void Close();
    bool IsOpen() const { return hwnd_ != nullptr; }

private:
    enum class Action {
        None,
        TogglePages, ToggleInfo, Save,              // the bar
        PreviousPage, NextPage, ZoomOut, ZoomIn, Fit,  // the floating strip
        Thumbnail,                                  // "index" is the sheet
        ExportPdf, ExportPng, ExportJpeg, Copy, OpenPdf, OpenPng,  // the right side
        Option,  // "index" is the option: its next choice
    };
    struct Target {
        Action action = Action::None;
        int index = 0;
        bool operator==(const Target& other) const {
            return action == other.action && index == other.index;
        }
    };
    struct Rect {
        float left = 0, top = 0, right = 0, bottom = 0;
        bool Contains(int x, int y) const {
            return x >= left && x < right && y >= top && y < bottom;
        }
        float Width() const { return right - left; }
        float Height() const { return bottom - top; }
    };
    // Something that can be clicked, where it is at the moment.
    struct Hot {
        Rect box;
        Target target;
    };

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    // --- Where things are ---
    float LeftWidth() const;
    float RightWidth() const;
    Rect CanvasRect() const;  // the room of the sheet, between the two sides
    Rect StripRect() const;
    Rect ThumbnailRect(int page) const;
    float ThumbnailsHeight() const;  // of all of them, to scroll through
    float OptionsTop() const;
    float ExportTop() const;
    std::vector<Hot> Hots() const;
    Target HitTest(int x, int y) const;

    bool ManyPages() const { return document_.pages.size() > 1; }
    const SheetPage& Page() const { return document_.pages[static_cast<std::size_t>(page_)]; }
    void GoToPage(int page);
    void ScrollThumbnails(float by);

    // --- Drawing ---
    void Paint();
    void MakeThumbnails();
    void PaintSheet();
    void PaintPages();
    void PaintInfo();
    void PaintBar();
    void PaintStrip();
    void PaintToast();
    void PaintBusy();
    void Progress(float done);
    bool Lit(Target target) const { return hovered_ == target || pressed_ == target; }
    void Redraw() { InvalidateRect(hwnd_, nullptr, FALSE); }

    // The whole sheet in its room, centered.
    void Fit();
    // Zooms by a factor around a point of the window, which stays in place.
    void ZoomAt(float x, float y, float factor);

    // --- What the buttons do ---
    void Press(Target target);
    // "kind" is the place of a format in the list of the dialog, from 1.
    void SaveAs(int kind = 1);
    void OpenWith(SheetFormat format);
    void CopyPicture();
    // Makes the sheets again with the next choice of an option.
    void NextChoice(int option);
    // Writes the sheets in a file: all of them in a PDF, the one shown in a picture.
    bool Write(const std::wstring& path, SheetFormat format) const;
    std::wstring FileName() const;  // the name of the drawing, fit for a file name
    void Tell(const std::wstring& message, bool error = false);

    HWND hwnd_ = nullptr;
    UiCanvas canvas_;
    bool canvasReady_ = false;
    SheetDocument document_;
    int page_ = 0;  // the sheet shown
    std::wstring folder_;

    int width_ = 0;   // of the inside of the window
    int height_ = 0;
    bool pagesOpen_ = true;  // the thumbnails, on the left
    bool infoOpen_ = true;   // the properties, on the right
    float zoom_ = 1.0f;  // pixels per unit of the sheet
    float panX_ = 0.0f;  // where the top-left corner of the sheet is
    float panY_ = 0.0f;
    bool fitted_ = true;  // the sheet follows the size of the window
    bool panning_ = false;
    POINT panFrom_ = {};
    float thumbnailScroll_ = 0.0f;
    // The thumbnails as the canvas keeps them, one per sheet, and the
    // generation of pictures they were made in.
    std::vector<int> thumbnails_;
    unsigned thumbnailGeneration_ = 0;
    bool trackingLeave_ = false;
    Target hovered_;
    Target pressed_;
    std::wstring toast_;  // what just happened, shown for a few seconds
    bool busy_ = false;        // a file is being written: a progress bar is shown
    float busyDone_ = 0.0f;    // 0 to 1
    std::wstring busyText_;
    bool toastIsError_ = false;
};
