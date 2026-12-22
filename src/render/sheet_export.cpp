#include "render/sheet_export.h"

#include <objbase.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

#include "core/com_ptr.h"
#include "render/pdf_writer.h"

namespace {

// COM for the time of one export: the picture codecs of Windows need it.
struct ComSession {
    ComSession() : started(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {}
    ~ComSession() {
        if (started) {
            CoUninitialize();
        }
    }
    bool started;
};

struct FormatInfo {
    SheetFormat format;
    const wchar_t* extension;
    const wchar_t* otherExtension;  // or null
};
const FormatInfo kFormats[] = {
    {SheetFormat::Pdf, L"pdf", nullptr},   {SheetFormat::Png, L"png", nullptr},
    {SheetFormat::Jpeg, L"jpg", L"jpeg"},  {SheetFormat::Bmp, L"bmp", nullptr},
    {SheetFormat::Tiff, L"tif", L"tiff"},  {SheetFormat::Gif, L"gif", nullptr},
};

bool CreateFactory(ComPtr<IWICImagingFactory>& factory) {
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      __uuidof(IWICImagingFactory),
                                      reinterpret_cast<void**>(factory.Put())));
}

// Draws the sheet in a picture of "scale" pixels per unit.
bool Render(IWICImagingFactory* factory, const SheetPage& page, float scale,
            ComPtr<IWICBitmap>& bitmap) {
    const UINT width = static_cast<UINT>(std::lround(page.width * scale));
    const UINT height = static_cast<UINT>(std::lround(page.height * scale));
    if (width == 0 || height == 0 || !page.draw ||
        FAILED(factory->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapCacheOnLoad, bitmap.Put()))) {
        return false;
    }
    UiCanvas canvas;
    if (!canvas.Initialize() || !canvas.AttachToBitmap(bitmap.Get())) {
        return false;
    }
    canvas.Begin();
    // White under everything: what the sheet leaves bare is paper.
    canvas.FillRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
                    RGB(0xFF, 0xFF, 0xFF));
    canvas.SetView(scale, 0.0f, 0.0f);
    page.draw(canvas);
    const bool drawn = canvas.End();
    canvas.Release();
    return drawn;
}

// The same picture in another arrangement of its pixels.
bool Convert(IWICImagingFactory* factory, IWICBitmapSource* source, const GUID& pixelFormat,
             IWICPalette* palette, ComPtr<IWICFormatConverter>& converted) {
    return SUCCEEDED(factory->CreateFormatConverter(converted.Put())) &&
           SUCCEEDED(converted->Initialize(source, pixelFormat, WICBitmapDitherTypeNone, palette,
                                           0.0, palette ? WICBitmapPaletteTypeCustom
                                                        : WICBitmapPaletteTypeMedianCut));
}

// Writes the picture in a stream, in the format of a kind of file.
bool Encode(IWICImagingFactory* factory, IWICBitmap* bitmap, SheetFormat format, double dpi,
            IStream* stream) {
    GUID container = GUID_ContainerFormatPng;
    switch (format) {
        case SheetFormat::Jpeg: container = GUID_ContainerFormatJpeg; break;
        case SheetFormat::Bmp:  container = GUID_ContainerFormatBmp; break;
        case SheetFormat::Tiff: container = GUID_ContainerFormatTiff; break;
        case SheetFormat::Gif:  container = GUID_ContainerFormatGif; break;
        default: break;
    }
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> options;
    if (FAILED(factory->CreateEncoder(container, nullptr, encoder.Put())) ||
        FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(frame.Put(), options.Put()))) {
        return false;
    }
    if (format == SheetFormat::Jpeg && options) {
        // Thin lines and small text: a high quality keeps them clean.
        PROPBAG2 option = {};
        wchar_t name[] = L"ImageQuality";
        option.pstrName = name;
        VARIANT value = {};
        value.vt = VT_R4;
        value.fltVal = 0.95f;
        options->Write(1, &option, &value);
    }
    if (FAILED(frame->Initialize(options.Get()))) {
        return false;
    }

    // No transparency in a sheet: three colors per pixel, or 256 colors in
    // all for a GIF, which knows nothing else.
    ComPtr<IWICFormatConverter> pixels;
    ComPtr<IWICPalette> palette;
    GUID pixelFormat = GUID_WICPixelFormat24bppBGR;
    if (format == SheetFormat::Gif) {
        pixelFormat = GUID_WICPixelFormat8bppIndexed;
        if (FAILED(factory->CreatePalette(palette.Put())) ||
            FAILED(palette->InitializeFromBitmap(bitmap, 256, FALSE))) {
            return false;
        }
    }
    if (!Convert(factory, bitmap, pixelFormat, palette.Get(), pixels)) {
        return false;
    }
    UINT width = 0, height = 0;
    bitmap->GetSize(&width, &height);
    GUID accepted = pixelFormat;
    if (FAILED(frame->SetSize(width, height)) || FAILED(frame->SetPixelFormat(&accepted))) {
        return false;
    }
    frame->SetResolution(dpi, dpi);
    if (palette) {
        frame->SetPalette(palette.Get());
    }
    return SUCCEEDED(frame->WriteSource(pixels.Get(), nullptr)) && SUCCEEDED(frame->Commit()) &&
           SUCCEEDED(encoder->Commit());
}

}  // namespace

const wchar_t* SheetExtension(SheetFormat format) {
    for (const FormatInfo& info : kFormats) {
        if (info.format == format) {
            return info.extension;
        }
    }
    return L"png";
}

bool SheetFormatOf(const std::wstring& file, SheetFormat& format) {
    const std::size_t dot = file.find_last_of(L".\\/");
    if (dot == std::wstring::npos || file[dot] != L'.') {
        return false;
    }
    const std::wstring extension = file.substr(dot + 1);
    for (const FormatInfo& info : kFormats) {
        if (_wcsicmp(extension.c_str(), info.extension) == 0 ||
            (info.otherExtension && _wcsicmp(extension.c_str(), info.otherExtension) == 0)) {
            format = info.format;
            return true;
        }
    }
    return false;
}

bool ExportPdf(const std::vector<SheetPage>& pages, const std::wstring& file,
               const std::function<void(float)>& progress) {
    UiCanvas canvas;
    if (pages.empty() || !canvas.Initialize()) {
        return false;
    }
    canvas.StartRecording();
    for (const SheetPage& page : pages) {
        if (!page.draw) {
            return false;
        }
        canvas.NewRecordedPage(page.width, page.height, page.paperWidthMm);
        page.draw(canvas);
        if (progress) {
            // Drawing the pages is most of the work: up to 0.8.
            progress(0.8f * static_cast<float>(&page - pages.data() + 1) /
                     static_cast<float>(pages.size()));
        }
    }
    const VectorDocument document = canvas.FinishRecording();
    canvas.Release();
    const bool written = WriteVectorPdf(document, file);
    if (progress) {
        progress(1.0f);
    }
    return written;
}

bool ExportSheet(const SheetPage& page, const std::wstring& file, SheetFormat format,
                 float scale) {
    if (format == SheetFormat::Pdf) {
        return ExportPdf({page}, file);
    }
    const ComSession com;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmap> bitmap;
    if (!CreateFactory(factory) || !Render(factory.Get(), page, scale, bitmap)) {
        return false;
    }
    ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(stream.Put())) ||
        FAILED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE))) {
        return false;
    }
    // So that the picture prints at the size of the paper.
    const double dpi = page.width * scale / (page.paperWidthMm / 25.4);
    if (!Encode(factory.Get(), bitmap.Get(), format, dpi, stream.Get())) {
        stream.Reset();
        DeleteFileW(file.c_str());  // not half a picture
        return false;
    }
    return true;
}

bool CopySheet(const SheetPage& page, HWND owner, float scale) {
    const ComSession com;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICFormatConverter> pixels;
    if (!CreateFactory(factory) || !Render(factory.Get(), page, scale, bitmap) ||
        !Convert(factory.Get(), bitmap.Get(), GUID_WICPixelFormat24bppBGR, nullptr, pixels)) {
        return false;
    }
    UINT width = 0, height = 0;
    bitmap->GetSize(&width, &height);
    // The clipboard takes a picture as Windows bitmaps are: a header, then
    // the rows from the bottom one up, each a multiple of four bytes long.
    const UINT stride = (width * 3 + 3) & ~3u;
    const std::size_t bytes = static_cast<std::size_t>(stride) * height;
    std::vector<BYTE> top(bytes);
    if (FAILED(pixels->CopyPixels(nullptr, stride, static_cast<UINT>(bytes), top.data()))) {
        return false;
    }
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + bytes);
    if (!memory) {
        return false;
    }
    BYTE* target = static_cast<BYTE*>(GlobalLock(memory));
    BITMAPINFOHEADER header = {};
    header.biSize = sizeof(header);
    header.biWidth = static_cast<LONG>(width);
    header.biHeight = static_cast<LONG>(height);
    header.biPlanes = 1;
    header.biBitCount = 24;
    header.biCompression = BI_RGB;
    header.biSizeImage = static_cast<DWORD>(bytes);
    std::memcpy(target, &header, sizeof(header));
    for (UINT row = 0; row < height; ++row) {
        std::memcpy(target + sizeof(header) + static_cast<std::size_t>(row) * stride,
                    top.data() + static_cast<std::size_t>(height - 1 - row) * stride, stride);
    }
    GlobalUnlock(memory);
    if (!OpenClipboard(owner)) {
        GlobalFree(memory);
        return false;
    }
    EmptyClipboard();
    const bool placed = SetClipboardData(CF_DIB, memory) != nullptr;
    CloseClipboard();
    if (!placed) {
        GlobalFree(memory);
    }
    return placed;
}
