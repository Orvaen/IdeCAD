#include "geometry/feature_edges.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace {

// Corners closer than this are the same point of the solid (model units).
const double kWeld = 0.01;
// Faces that turn by less than this from one to the next are one smooth
// surface: cosine of 30 degrees.
const float kSmoothCosine = 0.866f;

struct PointKey {
    std::int64_t x, y, z;
    bool operator==(const PointKey& other) const {
        return x == other.x && y == other.y && z == other.z;
    }
};

struct PointHash {
    std::size_t operator()(const PointKey& key) const {
        std::uint64_t h = static_cast<std::uint64_t>(key.x) * 0x9E3779B97F4A7C15ull;
        h ^= static_cast<std::uint64_t>(key.y) * 0xC2B2AE3D27D4EB4Full + (h << 6) + (h >> 2);
        h ^= static_cast<std::uint64_t>(key.z) * 0x165667B19E3779F9ull + (h << 6) + (h >> 2);
        return static_cast<std::size_t>(h);
    }
};

// What is known of an edge while the triangles are gone through.
struct Edge {
    std::uint32_t from = 0, to = 0;  // corners of the mesh, to draw it
    float nx = 0, ny = 0, nz = 0;    // the face seen first on it
    int faces = 0;
    bool sharp = false;
};

}  // namespace

void AppendFeatureEdges(const Mesh& mesh, std::vector<float>& lines) {
    // The same point is stored once per face that uses it: found again here.
    std::unordered_map<PointKey, std::uint32_t, PointHash> points;
    std::vector<std::uint32_t> pointOf(mesh.vertices.size());
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const MeshVertex& v = mesh.vertices[i];
        const PointKey key = {std::llround(v.x / kWeld), std::llround(v.y / kWeld),
                              std::llround(v.z / kWeld)};
        pointOf[i] = points.try_emplace(key, static_cast<std::uint32_t>(points.size()))
                         .first->second;
    }

    std::unordered_map<std::uint64_t, Edge> edges;
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const std::uint32_t corner[3] = {mesh.indices[t], mesh.indices[t + 1],
                                         mesh.indices[t + 2]};
        const MeshVertex& a = mesh.vertices[corner[0]];
        const MeshVertex& b = mesh.vertices[corner[1]];
        const MeshVertex& c = mesh.vertices[corner[2]];
        const float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z;
        const float vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (length < 1e-12f) {
            continue;  // a triangle without area has no face
        }
        nx /= length;
        ny /= length;
        nz /= length;
        for (int side = 0; side < 3; ++side) {
            const std::uint32_t from = corner[side], to = corner[(side + 1) % 3];
            const std::uint32_t p = pointOf[from], q = pointOf[to];
            if (p == q) {
                continue;
            }
            const std::uint64_t key = (static_cast<std::uint64_t>(std::min(p, q)) << 32) |
                                      std::max(p, q);
            Edge& edge = edges[key];
            if (edge.faces == 0) {
                edge.from = from;
                edge.to = to;
                edge.nx = nx;
                edge.ny = ny;
                edge.nz = nz;
            } else if (std::fabs(edge.nx * nx + edge.ny * ny + edge.nz * nz) < kSmoothCosine) {
                // Faces drawn from both sides may be wound either way: the
                // angle counts, not which side each faces.
                edge.sharp = true;
            }
            ++edge.faces;
        }
    }

    for (const auto& [key, edge] : edges) {
        if (edge.faces == 1 || edge.sharp) {
            const MeshVertex& a = mesh.vertices[edge.from];
            const MeshVertex& b = mesh.vertices[edge.to];
            lines.insert(lines.end(), {a.x, a.y, a.z, b.x, b.y, b.z});
        }
    }
}
