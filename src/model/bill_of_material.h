#pragma once

#include <string>
#include <vector>

#include "model/scene.h"

// One line of the list of what a pipe line is made of.
struct BomRow {
    std::wstring description;
    std::wstring size;
    std::wstring quantity;
};

// The material needed to fabricate a pipe line: pipe to cut, elbows, flanges.
std::vector<BomRow> BillOfMaterial(const PipeData& line);
