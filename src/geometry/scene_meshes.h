#pragma once

#include <cstddef>
#include <unordered_map>
#include <vector>

#include "geometry/mesh.h"
#include "model/scene.h"

// A cache of the triangles of each object of a scene. Turning solids into
// triangles is costly, and the result is needed again and again (to draw, to
// find what is under the cursor, to frame the view): each object is
// converted once, then its triangles are kept until it leaves the scene.
// One cache serves one scene.
class SceneMeshes {
public:
    // The triangles of the object at "index" in scene.Objects().
    const Mesh& Of(const Scene& scene, std::size_t index);
    // The edges of the shape of that object (see feature_edges.h): six
    // numbers per edge.
    const std::vector<float>& EdgesOf(const Scene& scene, std::size_t index);

private:
    // Forgets the objects that are no longer in the scene.
    void Prune(const Scene& scene);

    std::unordered_map<unsigned long long, Mesh> meshes_;  // by Scene::Id
    std::unordered_map<unsigned long long, std::vector<float>> edges_;
    unsigned long long prunedRevision_ = 0;
};

// Adds the triangles of "source" to "mesh".
void AppendMesh(const Mesh& source, Mesh& mesh);
