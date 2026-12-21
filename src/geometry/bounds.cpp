#include "geometry/bounds.h"

#include <algorithm>

bool SceneBounds(const Scene& scene, SceneMeshes& meshes, Vec3& center, double& radius) {
    bool any = false;
    Vec3 low, high;
    for (std::size_t index = 0; index < scene.Objects().size(); ++index) {
        for (const MeshVertex& vertex : meshes.Of(scene, index).vertices) {
            const Vec3 point = {vertex.x, vertex.y, vertex.z};
            if (!any) {
                low = high = point;
                any = true;
            }
            low = {std::min(low.x, point.x), std::min(low.y, point.y), std::min(low.z, point.z)};
            high = {std::max(high.x, point.x), std::max(high.y, point.y), std::max(high.z, point.z)};
        }
    }
    if (!any) {
        return false;
    }
    center = (low + high) * 0.5;
    radius = Length(high - low) / 2.0;
    return true;
}
