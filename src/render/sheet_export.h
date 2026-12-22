#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "render/ui_canvas.h"

// Writing sheets (an isometric drawing, the pages of an assembly drawing)
// out of the application: as a PDF, as a picture, or to the clipboard. A PDF
// holds the lines and the text themselves; a picture is drawn larger than on
// screen, so that it prints well.

enum class SheetFormat { Pdf, Png, Jpeg, Bmp, Tiff, Gif };

// The extension of the files of a format, without the dot: "pdf".
const wchar_t* SheetExtension(SheetFormat format);
// The format a file name asks for by its extension. False when it has none
// or one that is not written here.
bool SheetFormatOf(const std::wstring& file, SheetFormat& format);

// A sheet to write: its size in its own units, how it draws itself in a
// canvas (from 0,0 to its size), and how large it is on paper.
struct SheetPage {
    std::wstring name;  // what the page shows: "General arrangement"
    float width = 0.0f;
    float height = 0.0f;
    float paperWidthMm = 420.0f;  // A3 in landscape
    std::function<void(UiCanvas&)> draw;
};

// Something of a drawing its reader may want otherwise: the side an
// elevation is seen from...
struct SheetOption {
    std::wstring name;                  // "Elevation seen from"
    std::vector<std::wstring> choices;  // "Automatic", "Front"...
    int chosen = 0;
};

// Several sheets that go together: what a sheet window shows and saves.
struct SheetDocument {
    // What the viewer lets its reader change, and how the sheets are made
    // again with other choices (one number per option, in their order).
    // Sheets made again without a "rebuild" keep the one they came from.
    std::vector<SheetOption> options;
    std::function<SheetDocument(const std::vector<int>&)> rebuild;
    std::wstring title;     // "Isometric L-001"
    std::wstring details;   // a line under the title
    std::wstring fileName;  // proposed when saving, without extension
    // What is worth knowing about it, as (name, value) pairs: its project,
    // its weight... The viewer lists them beside the sheets.
    std::vector<std::pair<std::wstring, std::wstring>> properties;
    std::vector<SheetPage> pages;
};

// Writes all the sheets in one PDF, a page each, as lines and outlines.
// "progress", when given, is called along the work with how far it is (0 to 1).
bool ExportPdf(const std::vector<SheetPage>& pages, const std::wstring& file,
               const std::function<void(float)>& progress = {});

// Writes one sheet in "file". "scale" is the number of pixels per unit of
// the sheet, for a picture; a PDF is written as ExportPdf does. Returns
// false when the file could not be written.
bool ExportSheet(const SheetPage& page, const std::wstring& file, SheetFormat format,
                 float scale = 3.0f);

// Puts the picture of the sheet in the clipboard, to paste it elsewhere.
bool CopySheet(const SheetPage& page, HWND owner, float scale = 2.0f);
