#pragma once

#include <vector>

#include "model/pipe_route.h"

// One nominal pipe size of the catalogue. Dimensions in millimeters.
struct PipeSize {
    const wchar_t* name;     // as shown in the interface, e.g. "DN 100"
    double outsideDiameter;  // steel pipe, EN 10220 / ISO 4200
    double elbowRadius;      // long-radius 90 degree elbow (ASME B16.9), at the centerline
};

// The sizes a pipe line can be drawn in, smallest first.
const std::vector<PipeSize>& PipeSizes();

// Position in PipeSizes() of the size used until another one is chosen.
int DefaultPipeSize();

PipeSpec ToSpec(const PipeSize& size);
