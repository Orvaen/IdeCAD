#include "geometry/scene_meshes.h"

#include <cstdint>
#include <unordered_set>

#include "geometry/feature_edges.h"
#include "geometry/tessellator.h"

const Mesh& SceneMeshes::Of(const Scene& scene, std::size_t index) {
    if (prunedRevision_ != scene.Revision()) {
        Prune(scene);
        prunedRevision_ = scene.Revision();
    }
    const auto [entry, isNew] = meshes_.try_emplace(scene.Id(index));
    if (isNew) {
        AppendObject(scene.Objects()[index], entry->second);
    }
    return entry->second;
}

const std::vector<float>& SceneMeshes::EdgesOf(const Scene& scene, std::size_t index) {
    const Mesh& mesh = Of(scene, index);  // prunes first
    const auto [entry, isNew] = edges_.try_emplace(scene.Id(index));
    if (isNew) {
        AppendFeatureEdges(mesh, entry->second);
    }
    return entry->second;
}

void SceneMeshes::Prune(const Scene& scene) {
    std::unordered_set<unsigned long long> present;
    for (std::size_t index = 0; index < scene.Objects().size(); ++index) {
        present.insert(scene.Id(index));
    }
    for (auto entry = meshes_.begin(); entry != meshes_.end();) {
        entry = present.count(entry->first) ? std::next(entry) : meshes_.erase(entry);
    }
    for (auto entry = edges_.begin(); entry != edges_.end();) {
        entry = present.count(entry->first) ? std::next(entry) : edges_.erase(entry);
    }
}

void AppendMesh(const Mesh& source, Mesh& mesh) {
    const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), source.vertices.begin(), source.vertices.end());
    mesh.indices.reserve(mesh.indices.size() + source.indices.size());
    for (const std::uint32_t index : source.indices) {
        mesh.indices.push_back(base + index);
    }
}
