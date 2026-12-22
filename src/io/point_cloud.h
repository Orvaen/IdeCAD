#pragma once

#include <atomic>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "math/ray.h"
#include "math/vec3.h"

// A laser scan of an existing plant, shown behind the model to draw against
// it: millions of colored points, each where the scanner saw a surface.

// One point, in model units (mm), ready for the graphics card.
struct CloudPoint {
    float x, y, z;
    std::uint8_t r, g, b, a;
};

struct PointCloud {
    std::wstring file;               // where it was read from
    std::vector<CloudPoint> points;  // those kept, spread over the whole scan
    std::size_t pointsInFile = 0;
    Vec3 low, high;                  // the box around the points, as read
    // Where the scan was moved to: added to every point when it is shown
    // and looked for. The points themselves stay as they were read.
    Vec3 offset;

    bool Empty() const { return points.empty(); }

    // Sorts the points in a grid of cubes, so that the one under the cursor
    // is found without going through them all. To call once they are read.
    void BuildIndex();
    // The point of the scan a line of sight passes by: the nearest to the
    // viewer of those the line misses by no more than "tolerance" per unit
    // of distance (the size of a few pixels), and of these the one it
    // passes closest to.
    std::optional<Vec3> Pick(const Ray& ray, double tolerance) const;

    // The grid: its number of cells along each axis, and for each cell
    // where its points start in "points" (one more entry closes the last).
    int cells[3] = {0, 0, 0};
    std::vector<std::uint32_t> cellStart;
};

// Reads a scan written by Autodesk ReCap (.rcs, as attached in AutoCAD
// Plant 3D). No more than about "maxPoints" are kept, taken evenly through
// the file: a scan holds more points than a view can show. Returns false
// and says why in "error" when the file cannot be read.
// "percent", when given, follows the reading from 0 to 100, for a progress
// bar drawn by another thread.
bool ReadRcsFile(const std::wstring& path, std::size_t maxPoints, PointCloud& cloud,
                 std::wstring& error, std::atomic<int>* percent = nullptr);
