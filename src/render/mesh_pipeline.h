#pragma once

#include <d3d11.h>

#include "core/com_ptr.h"
#include "geometry/mesh.h"

// Values shared by every solid of a frame. The layout must match the "Frame"
// block of the shader in mesh_pipeline.cpp.
struct MeshFrameConstants {
    float viewProjection[16];  // model -> screen
    float towardsLight[3];     // unit vector, in the model
    float ambient;             // light received by faces turned away, 0 to 1
    float eyePosition[3];      // where the camera is, in the model
    float padding;
};

// The copy of one mesh on the graphics card.
class MeshBuffer {
public:
    // Sends a new mesh to the graphics card, replacing the previous one.
    bool Upload(ID3D11Device* device, const Mesh& mesh);
    void Release();

private:
    friend class MeshPipeline;
    ComPtr<ID3D11Buffer> vertexBuffer_;
    ComPtr<ID3D11Buffer> indexBuffer_;
    UINT indexCount_ = 0;
};

// Draws lit solids: shaders and vertex format.
class MeshPipeline {
public:
    bool Initialize(ID3D11Device* device);
    void Release();

    // Call Begin once per frame, then Draw for each mesh.
    void Begin(ID3D11DeviceContext* context, const MeshFrameConstants& constants);
    void Draw(ID3D11DeviceContext* context, const MeshBuffer& mesh);

private:
    ComPtr<ID3D11VertexShader> vertexShader_;
    ComPtr<ID3D11PixelShader> pixelShader_;
    ComPtr<ID3D11InputLayout> inputLayout_;
    ComPtr<ID3D11Buffer> constantBuffer_;
};
