#include "geometry/tessellator.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {

const double kTwoPi = 6.283185307179586;
// Number of flat faces used to approximate a full circle.
const int kCircleSegments = 48;
// Same, for the cross-section of a torus tube.
const int kTubeSegments = 24;

// Adds triangles of one solid to a mesh, all in the same color.
class Builder {
public:
    Builder(Mesh& mesh, const Frame& frame, COLORREF color)
        : mesh_(mesh),
          frame_(frame),
          r_(GetRValue(color) / 255.0f),
          g_(GetGValue(color) / 255.0f),
          b_(GetBValue(color) / 255.0f) {}

    const Frame& frame() const { return frame_; }

    // A four-sided face given by its corners in order around it, each with
    // its own normal (identical normals give a flat face, different ones a
    // surface that looks curved).
    void Quad(const Vec3 corners[4], const Vec3 normals[4]) {
        const std::uint32_t first = static_cast<std::uint32_t>(mesh_.vertices.size());
        for (int i = 0; i < 4; ++i) {
            Vertex(corners[i], normals[i]);
        }
        for (const std::uint32_t offset : {0u, 1u, 2u, 0u, 2u, 3u}) {
            mesh_.indices.push_back(first + offset);
        }
    }

    void FlatQuad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 normal) {
        const Vec3 corners[4] = {a, b, c, d};
        const Vec3 normals[4] = {normal, normal, normal, normal};
        Quad(corners, normals);
    }

    void Triangle(Vec3 a, Vec3 b, Vec3 c, Vec3 normal) {
        const std::uint32_t first = static_cast<std::uint32_t>(mesh_.vertices.size());
        Vertex(a, normal);
        Vertex(b, normal);
        Vertex(c, normal);
        for (const std::uint32_t offset : {0u, 1u, 2u}) {
            mesh_.indices.push_back(first + offset);
        }
    }

private:
    void Vertex(Vec3 position, Vec3 normal) {
        mesh_.vertices.push_back({static_cast<float>(position.x), static_cast<float>(position.y),
                                  static_cast<float>(position.z), static_cast<float>(normal.x),
                                  static_cast<float>(normal.y), static_cast<float>(normal.z),
                                  r_, g_, b_});
    }

    Mesh& mesh_;
    const Frame& frame_;
    float r_, g_, b_;
};

void Append(Builder& builder, const Box& box) {
    const Frame& f = builder.frame();
    const double x = box.sizeX / 2.0;
    const double y = box.sizeY / 2.0;
    const double z = box.sizeZ / 2.0;

    builder.FlatQuad(f.Point(x, -y, -z), f.Point(x, y, -z), f.Point(x, y, z), f.Point(x, -y, z),
                     f.xAxis);
    builder.FlatQuad(f.Point(-x, y, -z), f.Point(-x, -y, -z), f.Point(-x, -y, z), f.Point(-x, y, z),
                     f.xAxis * -1.0);
    builder.FlatQuad(f.Point(x, y, -z), f.Point(-x, y, -z), f.Point(-x, y, z), f.Point(x, y, z),
                     f.yAxis);
    builder.FlatQuad(f.Point(-x, -y, -z), f.Point(x, -y, -z), f.Point(x, -y, z), f.Point(-x, -y, z),
                     f.yAxis * -1.0);
    builder.FlatQuad(f.Point(-x, -y, z), f.Point(x, -y, z), f.Point(x, y, z), f.Point(-x, y, z),
                     f.zAxis);
    builder.FlatQuad(f.Point(-x, y, -z), f.Point(x, y, -z), f.Point(x, -y, -z), f.Point(-x, -y, -z),
                     f.zAxis * -1.0);
}

// Cylinders are cones whose two radii are equal.
void Append(Builder& builder, const Cone& cone) {
    const Frame& f = builder.frame();
    const double bottom = cone.bottomRadius;
    const double top = cone.topRadius;
    const double height = cone.height;

    for (int i = 0; i < kCircleSegments; ++i) {
        const double angles[2] = {kTwoPi * i / kCircleSegments, kTwoPi * (i + 1) / kCircleSegments};
        Vec3 bottomRing[2], topRing[2], normal[2];
        for (int k = 0; k < 2; ++k) {
            const double c = std::cos(angles[k]);
            const double s = std::sin(angles[k]);
            bottomRing[k] = f.Point(bottom * c, bottom * s, 0.0);
            topRing[k] = f.Point(top * c, top * s, height);
            // Perpendicular to the slanted side: outwards, tilted by the slope.
            normal[k] = Normalize(f.Direction(c * height, s * height, bottom - top));
        }

        const Vec3 corners[4] = {bottomRing[0], bottomRing[1], topRing[1], topRing[0]};
        const Vec3 normals[4] = {normal[0], normal[1], normal[1], normal[0]};
        builder.Quad(corners, normals);

        // The two flat ends, as slices around their center.
        if (bottom > 0.0) {
            builder.Triangle(f.origin, bottomRing[1], bottomRing[0], f.zAxis * -1.0);
        }
        if (top > 0.0) {
            builder.Triangle(f.Point(0.0, 0.0, height), topRing[0], topRing[1], f.zAxis);
        }
    }
}

void Append(Builder& builder, const Cylinder& cylinder) {
    Append(builder, Cone{cylinder.radius, cylinder.radius, cylinder.height});
}

void Append(Builder& builder, const Torus& torus) {
    const Frame& f = builder.frame();
    const double sweep = std::clamp(torus.sweepAngle, 0.0, kTwoPi);
    const int ringSegments = std::max(4, static_cast<int>(std::ceil(kCircleSegments * sweep / kTwoPi)));

    // (u, v): u turns around the ring, v around the tube.
    const auto direction = [&](double u, double v) {
        return f.Direction(std::cos(v) * std::cos(u), std::cos(v) * std::sin(u), std::sin(v));
    };
    const auto point = [&](double u, double v) {
        return f.Point(torus.ringRadius * std::cos(u), torus.ringRadius * std::sin(u), 0.0) +
               direction(u, v) * torus.tubeRadius;
    };

    for (int i = 0; i < ringSegments; ++i) {
        const double u0 = sweep * i / ringSegments;
        const double u1 = sweep * (i + 1) / ringSegments;
        for (int j = 0; j < kTubeSegments; ++j) {
            const double v0 = kTwoPi * j / kTubeSegments;
            const double v1 = kTwoPi * (j + 1) / kTubeSegments;
            const Vec3 corners[4] = {point(u0, v0), point(u1, v0), point(u1, v1), point(u0, v1)};
            const Vec3 normals[4] = {direction(u0, v0), direction(u1, v0), direction(u1, v1),
                                     direction(u0, v1)};
            builder.Quad(corners, normals);
        }
    }
}

// True when "p" is inside the triangle (a, b, c), which turns counter-clockwise.
bool InTriangle(std::pair<double, double> p, std::pair<double, double> a,
                std::pair<double, double> b, std::pair<double, double> c) {
    const auto side = [&](std::pair<double, double> u, std::pair<double, double> v) {
        return (v.first - u.first) * (p.second - u.second) -
               (v.second - u.second) * (p.first - u.first);
    };
    return side(a, b) >= 0.0 && side(b, c) >= 0.0 && side(c, a) >= 0.0;
}

// Cuts an outline into triangles, by taking off one corner after the other
// ("ears": corners that stick out and hold no other point). Returns the
// positions in the outline of the corners of each triangle.
std::vector<int> Triangulate(const std::vector<std::pair<double, double>>& outline) {
    std::vector<int> triangles;
    std::vector<int> left(outline.size());
    for (std::size_t i = 0; i < outline.size(); ++i) {
        left[i] = static_cast<int>(i);
    }
    std::size_t guard = outline.size() * outline.size() + 8;  // a damaged outline ends too
    std::size_t at = 0;
    while (left.size() > 3 && guard-- > 0) {
        const std::size_t count = left.size();
        const int previous = left[(at + count - 1) % count];
        const int current = left[at % count];
        const int next = left[(at + 1) % count];
        const auto& a = outline[previous];
        const auto& b = outline[current];
        const auto& c = outline[next];
        const double turn = (b.first - a.first) * (c.second - b.second) -
                            (b.second - a.second) * (c.first - b.first);
        bool ear = turn > 1e-9;
        for (std::size_t k = 0; ear && k < count; ++k) {
            const int other = left[k];
            if (other != previous && other != current && other != next &&
                InTriangle(outline[other], a, b, c)) {
                ear = false;
            }
        }
        if (ear) {
            triangles.insert(triangles.end(), {previous, current, next});
            left.erase(left.begin() + static_cast<std::ptrdiff_t>(at % count));
            at = 0;
        } else {
            ++at;
        }
    }
    if (left.size() == 3) {
        triangles.insert(triangles.end(), {left[0], left[1], left[2]});
    }
    return triangles;
}

void Append(Builder& builder, const Prism& prism) {
    const Frame& f = builder.frame();
    const auto& outline = prism.outline;
    const std::size_t count = outline.size();
    if (count < 3) {
        return;
    }
    // The sides: one flat face per edge of the outline.
    for (std::size_t i = 0; i < count; ++i) {
        const auto& a = outline[i];
        const auto& b = outline[(i + 1) % count];
        const Vec3 normal =
            Normalize(f.Direction(b.second - a.second, -(b.first - a.first), 0.0));
        builder.FlatQuad(f.Point(a.first, a.second, 0.0), f.Point(b.first, b.second, 0.0),
                         f.Point(b.first, b.second, prism.height),
                         f.Point(a.first, a.second, prism.height), normal);
    }
    // The two ends.
    const std::vector<int> triangles = Triangulate(outline);
    for (std::size_t t = 0; t + 2 < triangles.size(); t += 3) {
        const auto& a = outline[triangles[t]];
        const auto& b = outline[triangles[t + 1]];
        const auto& c = outline[triangles[t + 2]];
        builder.Triangle(f.Point(a.first, a.second, prism.height),
                         f.Point(b.first, b.second, prism.height),
                         f.Point(c.first, c.second, prism.height), f.zAxis);
        builder.Triangle(f.Point(a.first, a.second, 0.0), f.Point(c.first, c.second, 0.0),
                         f.Point(b.first, b.second, 0.0), f.zAxis * -1.0);
    }
}

}  // namespace

void AppendObject(const SceneObject& object, Mesh& mesh) {
    for (const Solid& solid : object.solids) {
        Builder builder(mesh, solid.frame, object.color);
        std::visit([&](const auto& geometry) { Append(builder, geometry); }, solid.geometry);
    }
}
