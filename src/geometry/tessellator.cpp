#include "geometry/tessellator.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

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

}  // namespace

void AppendObject(const SceneObject& object, Mesh& mesh) {
    for (const Solid& solid : object.solids) {
        Builder builder(mesh, solid.frame, object.color);
        std::visit([&](const auto& geometry) { Append(builder, geometry); }, solid.geometry);
    }
}
