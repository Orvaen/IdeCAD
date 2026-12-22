#pragma once

#include <string>

#include "render/vector_drawing.h"

// Writes a recorded drawing as a PDF: one page of the file per page of the
// drawing, at the size of its paper. Everything stays lines and outlines, so
// the file is small and sharp at any zoom. Returns false when the file could
// not be written.
bool WriteVectorPdf(const VectorDocument& document, const std::wstring& file);
