#include "render/pdf_writer.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

// A number as a PDF reads it: a dot for the decimals, no useless zeros.
void Number(std::string& out, double value, int decimals = 2) {
    char text[40];
    int length = std::snprintf(text, sizeof(text), "%.*f", decimals, value);
    if (length <= 0) {
        out += "0 ";
        return;
    }
    while (length > 1 && text[length - 1] == '0') {
        --length;
    }
    if (text[length - 1] == '.' || text[length - 1] == ',') {
        --length;
    }
    for (int i = 0; i < length; ++i) {
        out += text[i] == ',' ? '.' : text[i];  // whatever the language of the system
    }
    if (length == 2 && text[0] == '-' && text[1] == '0') {
        out.erase(out.size() - 2, 1);  // "-0" is 0
    }
    out += ' ';
}

void Path(std::string& out, const VectorPath& path, int decimals = 2) {
    std::size_t at = 0;
    for (const char verb : path.verbs) {
        const int count = verb == 'C' ? 6 : (verb == 'Z' ? 0 : 2);
        if (at + count > path.points.size()) {
            break;
        }
        for (int i = 0; i < count; ++i) {
            Number(out, path.points[at + i], decimals);
        }
        at += count;
        switch (verb) {
            case 'M': out += "m\n"; break;
            case 'L': out += "l\n"; break;
            case 'C': out += "c\n"; break;
            default:  out += "h\n"; break;
        }
    }
}

void Color(std::string& out, COLORREF color, const char* op) {
    Number(out, GetRValue(color) / 255.0, 3);
    Number(out, GetGValue(color) / 255.0, 3);
    Number(out, GetBValue(color) / 255.0, 3);
    out += op;
    out += '\n';
}

// What draws a page, in the words of a PDF.
std::string Content(const VectorPage& page, double pageWidth, double pageHeight) {
    std::string out;
    // The units of the sheet, Y pointing down, on a page that counts in
    // points with Y pointing up.
    const double scale = pageWidth / page.width;
    Number(out, scale, 6);
    out += "0 0 ";
    Number(out, -scale, 6);
    out += "0 ";
    Number(out, pageHeight);
    out += "cm\n";

    // What the page is set to: only changes are written.
    bool fillKnown = false, strokeKnown = false, widthKnown = false;
    COLORREF fill = 0, stroke = 0;
    float width = 0.0f;
    int clips = 0;
    const auto setFill = [&](COLORREF color) {
        if (!fillKnown || fill != color) {
            Color(out, color, "rg");
            fill = color;
            fillKnown = true;
        }
    };
    for (const VectorOp& op : page.ops) {
        switch (op.kind) {
            case VectorOp::Kind::Fill:
                setFill(op.color);
                Path(out, op.path);
                out += op.path.evenOdd ? "f*\n" : "f\n";
                break;
            case VectorOp::Kind::Stroke:
                if (!strokeKnown || stroke != op.color) {
                    Color(out, op.color, "RG");
                    stroke = op.color;
                    strokeKnown = true;
                }
                if (!widthKnown || width != op.width) {
                    Number(out, op.width, 3);
                    out += "w\n";
                    width = op.width;
                    widthKnown = true;
                }
                Path(out, op.path);
                out += "S\n";
                break;
            case VectorOp::Kind::Glyph:
                setFill(op.color);
                out += "q ";
                for (int i = 0; i < 4; ++i) {
                    Number(out, op.matrix[i], 6);
                }
                Number(out, op.matrix[4]);
                Number(out, op.matrix[5]);
                out += "cm /G" + std::to_string(op.glyph) + " Do Q\n";
                break;
            case VectorOp::Kind::PushClip:
                out += "q\n";
                Path(out, op.path);
                out += "W n\n";
                ++clips;
                break;
            case VectorOp::Kind::PopClip:
                if (clips > 0) {
                    out += "Q\n";
                    --clips;
                    // Back to what was set before the clip: written again when needed.
                    fillKnown = strokeKnown = widthKnown = false;
                }
                break;
        }
    }
    for (; clips > 0; --clips) {
        out += "Q\n";
    }
    return out;
}

}  // namespace

bool WriteVectorPdf(const VectorDocument& document, const std::wstring& file) {
    if (document.pages.empty()) {
        return false;
    }
    for (const VectorPage& page : document.pages) {
        if (page.width <= 0.0f || page.height <= 0.0f) {
            return false;
        }
    }
    FILE* out = _wfopen(file.c_str(), L"wb");
    if (!out) {
        return false;
    }
    // Objects: 1 the catalog, 2 the list of pages, 3 the glyphs by name,
    // then one per glyph, then two per page (the page and what draws it).
    const int glyphCount = static_cast<int>(document.glyphs.size());
    const int pageCount = static_cast<int>(document.pages.size());
    const int firstGlyph = 4;
    const int firstPage = firstGlyph + glyphCount;
    const int objectCount = firstPage + 2 * pageCount;
    std::vector<long> offsets(static_cast<std::size_t>(objectCount), 0);

    std::fputs("%PDF-1.4\n%\xE2\xE3\xCF\xD3\n", out);
    offsets[1] = std::ftell(out);
    std::fputs("1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n", out);

    offsets[2] = std::ftell(out);
    std::fputs("2 0 obj\n<< /Type /Pages /Kids [", out);
    for (int page = 0; page < pageCount; ++page) {
        std::fprintf(out, "%d 0 R ", firstPage + 2 * page);
    }
    std::fprintf(out, "] /Count %d >>\nendobj\n", pageCount);

    offsets[3] = std::ftell(out);
    std::fputs("3 0 obj\n<< /XObject <<", out);
    for (int glyph = 0; glyph < glyphCount; ++glyph) {
        std::fprintf(out, " /G%d %d 0 R", glyph, firstGlyph + glyph);
    }
    std::fputs(" >> >>\nendobj\n", out);

    for (int glyph = 0; glyph < glyphCount; ++glyph) {
        const VectorPath& path = document.glyphs[static_cast<std::size_t>(glyph)];
        std::string shape;
        Path(shape, path, 1);
        shape += path.evenOdd ? "f*" : "f";
        // The box holds any glyph drawn 1000 units tall, accents and tails included.
        offsets[static_cast<std::size_t>(firstGlyph + glyph)] = std::ftell(out);
        std::fprintf(out,
                     "%d 0 obj\n<< /Type /XObject /Subtype /Form /BBox [-3000 -3000 6000 3000] "
                     "/Length %u >>\nstream\n",
                     firstGlyph + glyph, static_cast<unsigned>(shape.size()));
        std::fwrite(shape.data(), 1, shape.size(), out);
        std::fputs("\nendstream\nendobj\n", out);
    }

    for (int index = 0; index < pageCount; ++index) {
        const VectorPage& page = document.pages[static_cast<std::size_t>(index)];
        // A PDF counts in points: 72 to the inch, 25.4 mm to the inch.
        const double pageWidth = page.paperWidthMm / 25.4 * 72.0;
        const double pageHeight = pageWidth * page.height / page.width;
        const int object = firstPage + 2 * index;
        offsets[static_cast<std::size_t>(object)] = std::ftell(out);
        std::fprintf(out,
                     "%d 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f %.2f] "
                     "/Resources 3 0 R /Contents %d 0 R >>\nendobj\n",
                     object, pageWidth, pageHeight, object + 1);
        const std::string content = Content(page, pageWidth, pageHeight);
        offsets[static_cast<std::size_t>(object + 1)] = std::ftell(out);
        std::fprintf(out, "%d 0 obj\n<< /Length %u >>\nstream\n", object + 1,
                     static_cast<unsigned>(content.size()));
        std::fwrite(content.data(), 1, content.size(), out);
        std::fputs("\nendstream\nendobj\n", out);
    }

    const long table = std::ftell(out);
    std::fprintf(out, "xref\n0 %d\n0000000000 65535 f \n", objectCount);
    for (int object = 1; object < objectCount; ++object) {
        std::fprintf(out, "%010ld 00000 n \n", offsets[static_cast<std::size_t>(object)]);
    }
    std::fprintf(out, "trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%ld\n%%%%EOF\n", objectCount,
                 table);
    const bool written = std::ferror(out) == 0;
    const bool closed = std::fclose(out) == 0;
    if (!written || !closed) {
        DeleteFileW(file.c_str());  // not half a document
        return false;
    }
    return true;
}
