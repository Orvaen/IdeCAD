#pragma once

#include <d3d11.h>

#include <vector>

#include "core/com_ptr.h"

// One corner of a line or triangle drawn in a plain color, without lighting.
struct FlatVertex {
    float x, y, z;
    float r, g, b;
};

// Values shared by everything drawn in one call. The layout must match the "Frame"
// block of the shader in line_pipeline.cpp.
struct FlatFrameConstants {
    float viewProjection[16];  // vertex coordinates -> screen
    // Colors fade into the background between these two distances (measured
    // on the ground) from fadeCenter, so the grid has no hard edge.
    float fadeCenter[2];
    float fadeStart;
    float fadeEnd;
    float background[3];
    float padding;
};

// Draws unlit colored geometry (grid lines, interface overlay): shaders,
// vertex format and the GPU buffers they need.
class FlatPipeline {
public:
    bool Initialize(ID3D11Device* device);
    void Release();

    // topology says how vertices are grouped: by two (LINELIST) or by three
    // (TRIANGLELIST).
    void Draw(ID3D11Device* device, ID3D11DeviceContext* context,
              const std::vector<FlatVertex>& vertices, const FlatFrameConstants& constants,
              D3D11_PRIMITIVE_TOPOLOGY topology);

private:
    bool EnsureVertexCapacity(ID3D11Device* device, size_t vertexCount);

    ComPtr<ID3D11VertexShader> vertexShader_;
    ComPtr<ID3D11PixelShader> pixelShader_;
    ComPtr<ID3D11InputLayout> inputLayout_;
    ComPtr<ID3D11Buffer> constantBuffer_;
    ComPtr<ID3D11Buffer> vertexBuffer_;
    size_t vertexCapacity_ = 0;
};
