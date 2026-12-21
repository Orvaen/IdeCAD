#pragma once

#include <cstdint>
#include <vector>

// One corner of a lit triangle: where it is, which way its surface faces
// (for the lighting) and its color.
struct MeshVertex {
    float x, y, z;
    float normalX, normalY, normalZ;
    float r, g, b;
};

// Triangles ready for the graphics card. Every three indices form one.
struct Mesh {
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;

    void Clear() {
        vertices.clear();
        indices.clear();
    }
};
