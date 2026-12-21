#include "geometry/picking.h"

#include <cmath>

#include "geometry/mesh.h"

namespace {

Vec3 Position(const MeshVertex& vertex) {
    return {vertex.x, vertex.y, vertex.z};
}

// Distance along the ray to the triangle (a, b, c), in multiples of the ray's
// direction, or a negative value when the ray misses it.
// (Moller-Trumbore algorithm.)
double HitDistance(const Ray& ray, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 edge1 = b - a;
    const Vec3 edge2 = c - a;
    const Vec3 p = Cross(ray.direction, edge2);
    const double determinant = Dot(edge1, p);
    if (std::abs(determinant) < 1e-12) {
        return -1.0;  // the ray is parallel to the triangle
    }
    const Vec3 toOrigin = ray.origin - a;
    const double u = Dot(toOrigin, p) / determinant;
    if (u < 0.0 || u > 1.0) {
        return -1.0;
    }
    const Vec3 q = Cross(toOrigin, edge1);
    const double v = Dot(ray.direction, q) / determinant;
    if (v < 0.0 || u + v > 1.0) {
        return -1.0;
    }
    return Dot(edge2, q) / determinant;
}

}  // namespace

std::optional<PickHit> PickScene(const Scene& scene, SceneMeshes& meshes, const Ray& ray) {
    std::optional<PickHit> nearest;

    // Tested against the same triangles as the ones displayed, so the click
    // matches exactly what is seen.
    const auto& objects = scene.Objects();
    for (std::size_t index = 0; index < objects.size(); ++index) {
        const Mesh& mesh = meshes.Of(scene, index);
        for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            const double distance = HitDistance(ray, Position(mesh.vertices[mesh.indices[i]]),
                                                Position(mesh.vertices[mesh.indices[i + 1]]),
                                                Position(mesh.vertices[mesh.indices[i + 2]]));
            if (distance > 0.0 && (!nearest || distance < nearest->distance)) {
                nearest = PickHit{index, distance};
            }
        }
    }
    return nearest;
}

std::optional<std::size_t> PickObject(const Scene& scene, SceneMeshes& meshes, const Ray& ray) {
    if (const std::optional<PickHit> hit = PickScene(scene, meshes, ray)) {
        return hit->object;
    }
    return std::nullopt;
}
