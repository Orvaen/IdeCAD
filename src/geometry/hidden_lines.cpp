#include "geometry/hidden_lines.h"

#include "core/parallel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "geometry/mesh.h"
#include "geometry/tessellator.h"

namespace {

// Two faces that meet at more than this angle make an edge that is drawn;
// under it they are the facets of one round surface.
const double kSharpCosine = 0.866;  // 30 degrees
// The grid depths are compared on: cells along the longest side of the view.
const int kGridSize = 3200;
const float kNothing = -std::numeric_limits<float>::infinity();

// A point of the view: across, up, and how close to the eye.
struct ViewPoint {
    double x, y, depth;
};

struct Triangle {
    ViewPoint a, b, c;
};

struct Edge {
    ViewPoint a, b;
};

// Corners of the triangles at the same place are one corner: positions are
// compared to a hundredth of a millimeter.
struct Welder {
    std::map<std::tuple<long long, long long, long long>, int> known;
    std::vector<Vec3> points;

    int Add(Vec3 point) {
        const auto key = std::make_tuple(std::llround(point.x * 100.0), std::llround(point.y * 100.0),
                                         std::llround(point.z * 100.0));
        const auto found = known.find(key);
        if (found != known.end()) {
            return found->second;
        }
        const int index = static_cast<int>(points.size());
        points.push_back(point);
        known.emplace(key, index);
        return index;
    }
};

// The faces on both sides of an edge of a mesh.
struct EdgeFaces {
    int count = 0;
    Vec3 normal[2];
};

// The depth of what is closest to the eye, cell by cell.
class DepthGrid {
public:
    DepthGrid(double minX, double minY, double maxX, double maxY) : minX_(minX), minY_(minY) {
        const double extent = std::max({maxX - minX, maxY - minY, 1.0});
        cell_ = extent / kGridSize;
        width_ = std::max(1, static_cast<int>(std::ceil((maxX - minX) / cell_)) + 2);
        height_ = std::max(1, static_cast<int>(std::ceil((maxY - minY) / cell_)) + 2);
        depths_.assign(static_cast<std::size_t>(width_) * height_, kNothing);
    }

    double Cell() const { return cell_; }
    double Column(double x) const { return (x - minX_) / cell_ + 1.0; }
    double Row(double y) const { return (y - minY_) / cell_ + 1.0; }

    // All the triangles, the rows of the grid shared between the cores:
    // each core fills its own rows, with the part of each triangle on them.
    void FillAll(const std::vector<Triangle>& triangles) {
        int workers = 0;
        ParallelFor(static_cast<std::size_t>(height_), 96, workers,
                    [&](std::size_t first, std::size_t last, int) {
                        for (const Triangle& t : triangles) {
                            Fill(t, static_cast<int>(first), static_cast<int>(last) - 1);
                        }
                    });
    }

    void Fill(const Triangle& t, int firstRow, int lastRow) {
        const double ax = Column(t.a.x), ay = Row(t.a.y);
        const double bx = Column(t.b.x), by = Row(t.b.y);
        const double cx = Column(t.c.x), cy = Row(t.c.y);
        const double area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
        if (std::abs(area) < 1e-9) {
            return;  // seen on its edge: it covers nothing
        }
        const int left = std::max(0, static_cast<int>(std::floor(std::min({ax, bx, cx}))));
        const int right = std::min(width_ - 1, static_cast<int>(std::ceil(std::max({ax, bx, cx}))));
        const int bottom =
            std::max(firstRow, static_cast<int>(std::floor(std::min({ay, by, cy}))));
        const int top = std::min(lastRow, static_cast<int>(std::ceil(std::max({ay, by, cy}))));
        for (int row = bottom; row <= top; ++row) {
            const double py = row + 0.5;
            float* line = &depths_[static_cast<std::size_t>(row) * width_];
            for (int column = left; column <= right; ++column) {
                const double px = column + 0.5;
                // Shares of the three corners at the center of the cell.
                const double wa = ((bx - px) * (cy - py) - (by - py) * (cx - px)) / area;
                const double wb = ((cx - px) * (ay - py) - (cy - py) * (ax - px)) / area;
                const double wc = 1.0 - wa - wb;
                if (wa < 0.0 || wb < 0.0 || wc < 0.0) {
                    continue;
                }
                const float depth =
                    static_cast<float>(wa * t.a.depth + wb * t.b.depth + wc * t.c.depth);
                if (depth > line[column]) {
                    line[column] = depth;
                }
            }
        }
    }

    // The farthest of what covers the cell of a point and the cells around
    // it. An edge lies on faces that lean away from it: compared with its
    // own cell alone, it would be hidden by the very face it borders.
    float Around(double x, double y) const {
        const int column = static_cast<int>(std::floor(Column(x)));
        const int row = static_cast<int>(std::floor(Row(y)));
        float farthest = std::numeric_limits<float>::infinity();
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int c = column + dx, r = row + dy;
                if (c < 0 || r < 0 || c >= width_ || r >= height_) {
                    return kNothing;
                }
                farthest = std::min(farthest, depths_[static_cast<std::size_t>(r) * width_ + c]);
            }
        }
        return farthest;
    }

private:
    double minX_, minY_;
    double cell_ = 1.0;
    int width_ = 1, height_ = 1;
    std::vector<float> depths_;
};

}  // namespace

LineView DrawHiddenLines(const std::vector<const SceneObject*>& objects, Vec3 right, Vec3 up) {
    LineView view;
    view.right = right;
    view.up = up;
    const Vec3 eye = Cross(right, up);  // towards the eye
    const auto project = [&](Vec3 point) {
        return ViewPoint{Dot(point, right), Dot(point, up), Dot(point, eye)};
    };

    std::vector<Triangle> triangles;
    std::vector<Edge> edges;
    Mesh mesh;
    for (const SceneObject* object : objects) {
        // Solid by solid: where two solids touch, both outlines are drawn.
        for (const Solid& solid : object->solids) {
            SceneObject single;
            single.solids.push_back(solid);
            mesh.Clear();
            AppendObject(single, mesh);

            Welder welder;
            std::vector<int> corner(mesh.vertices.size());
            for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
                const MeshVertex& v = mesh.vertices[i];
                corner[i] = welder.Add({v.x, v.y, v.z});
            }
            std::map<std::pair<int, int>, EdgeFaces> faces;
            for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
                const int a = corner[mesh.indices[i]];
                const int b = corner[mesh.indices[i + 1]];
                const int c = corner[mesh.indices[i + 2]];
                if (a == b || b == c || a == c) {
                    continue;
                }
                const Vec3 pa = welder.points[a], pb = welder.points[b], pc = welder.points[c];
                const Vec3 cross = Cross(pb - pa, pc - pa);
                if (Length(cross) < 1e-9) {
                    continue;
                }
                const Vec3 normal = Normalize(cross);
                triangles.push_back({project(pa), project(pb), project(pc)});
                const int ends[3][2] = {{a, b}, {b, c}, {c, a}};
                for (const auto& end : ends) {
                    EdgeFaces& sides = faces[{std::min(end[0], end[1]), std::max(end[0], end[1])}];
                    if (sides.count < 2) {
                        sides.normal[sides.count] = normal;
                    }
                    ++sides.count;
                }
            }
            for (const auto& [ends, sides] : faces) {
                bool drawn = sides.count != 2;  // the rim of an open surface
                if (!drawn) {
                    if (Dot(sides.normal[0], sides.normal[1]) < kSharpCosine) {
                        drawn = true;  // a real edge
                    } else {
                        // On a round surface: where it turns away from the eye.
                        const bool first = Dot(sides.normal[0], eye) > 1e-6;
                        const bool second = Dot(sides.normal[1], eye) > 1e-6;
                        drawn = first != second;
                    }
                }
                if (drawn) {
                    edges.push_back({project(welder.points[ends.first]),
                                     project(welder.points[ends.second])});
                }
            }
        }
    }
    if (triangles.empty()) {
        return view;
    }

    double minX = std::numeric_limits<double>::infinity(), minY = minX;
    double maxX = -minX, maxY = -minX, minDepth = minX, maxDepth = -minX;
    for (const Triangle& t : triangles) {
        for (const ViewPoint* p : {&t.a, &t.b, &t.c}) {
            minX = std::min(minX, p->x);
            maxX = std::max(maxX, p->x);
            minY = std::min(minY, p->y);
            maxY = std::max(maxY, p->y);
            minDepth = std::min(minDepth, p->depth);
            maxDepth = std::max(maxDepth, p->depth);
        }
    }
    view.minX = minX;
    view.minY = minY;
    view.maxX = maxX;
    view.maxY = maxY;

    DepthGrid grid(minX, minY, maxX, maxY);
    grid.FillAll(triangles);
    // Faces that touch are at the same depth, give or take the rounding.
    const double slack = 0.3 + (maxDepth - minDepth) * 1e-5;

    // Each edge is looked at on its own, the grid is only read: shared
    // between the cores, each keeping its lines, put together in order after.
    std::vector<std::vector<ViewLine>> found(
        static_cast<std::size_t>(WorkersFor(edges.size(), 400)));
    int workers = 1;
    ParallelFor(edges.size(), 400, workers, [&](std::size_t first, std::size_t last, int worker) {
    std::vector<ViewLine>& lines = found[static_cast<std::size_t>(worker)];
    for (std::size_t index = first; index < last; ++index) {
        const Edge& edge = edges[index];
        const double dx = edge.b.x - edge.a.x, dy = edge.b.y - edge.a.y;
        const double length = std::sqrt(dx * dx + dy * dy);
        if (length < 1e-6) {
            continue;  // seen from its end
        }
        // One look per cell crossed; what is seen in a row makes one line.
        const int steps = std::max(1, static_cast<int>(std::ceil(length / grid.Cell())));
        int runStart = -1;
        const auto flush = [&](int end) {
            if (runStart < 0) {
                return;
            }
            const double from = static_cast<double>(runStart) / steps;
            const double to = static_cast<double>(end) / steps;
            lines.push_back({static_cast<float>(edge.a.x + dx * from),
                                  static_cast<float>(edge.a.y + dy * from),
                                  static_cast<float>(edge.a.x + dx * to),
                                  static_cast<float>(edge.a.y + dy * to)});
            runStart = -1;
        };
        for (int step = 0; step < steps; ++step) {
            const double t = (step + 0.5) / steps;
            const double depth = edge.a.depth + (edge.b.depth - edge.a.depth) * t;
            const bool seen = depth + slack >= grid.Around(edge.a.x + dx * t, edge.a.y + dy * t);
            if (seen && runStart < 0) {
                runStart = step;
            } else if (!seen) {
                flush(step);
            }
        }
        flush(steps);
    }
    });
    for (const std::vector<ViewLine>& lines : found) {
        view.lines.insert(view.lines.end(), lines.begin(), lines.end());
    }

    // Seen along an axis, the edges of the front and of the back of a part
    // fall on each other: one line is kept of those that are the same.
    const auto key = [](const ViewLine& line) {
        auto a = std::make_pair(std::lround(line.x1 * 10.0f), std::lround(line.y1 * 10.0f));
        auto b = std::make_pair(std::lround(line.x2 * 10.0f), std::lround(line.y2 * 10.0f));
        if (b < a) {
            std::swap(a, b);
        }
        return std::make_pair(a, b);
    };
    std::sort(view.lines.begin(), view.lines.end(),
              [&](const ViewLine& a, const ViewLine& b) { return key(a) < key(b); });
    view.lines.erase(std::unique(view.lines.begin(), view.lines.end(),
                                 [&](const ViewLine& a, const ViewLine& b) {
                                     return key(a) == key(b);
                                 }),
                     view.lines.end());
    return view;
}
