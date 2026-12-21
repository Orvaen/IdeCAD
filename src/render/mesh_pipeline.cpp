#include "render/mesh_pipeline.h"

#include <cstring>

#include "render/shader_compiler.h"

namespace {

const char kShaderSource[] = R"(
cbuffer Frame : register(b0) {
    row_major float4x4 viewProjection;
    float3 towardsLight;
    float ambient;
    float3 eyePosition;
    float padding;
};

struct VertexInput {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float3 color : COLOR;
};

struct VertexOutput {
    float4 position : SV_Position;
    float3 world : POSITION1;
    float3 normal : NORMAL;
    float3 color : COLOR;
};

VertexOutput VertexMain(VertexInput input) {
    VertexOutput output;
    output.position = mul(float4(input.position, 1.0), viewProjection);
    output.world = input.position;
    output.normal = input.normal;
    output.color = input.color;
    return output;
}

// Painted metal under a soft sky.
float4 PixelMain(VertexOutput input) : SV_Target {
    float3 normal = normalize(input.normal);
    float3 towardsEye = normalize(eyePosition - input.world);
    // Faces are drawn from both sides: light the side that is looked at.
    if (dot(normal, towardsEye) < 0.0) {
        normal = -normal;
    }

    // Direct light: brightest on faces that look straight at the lamp.
    float facing = saturate(dot(normal, towardsLight));
    // Light from all around: more from the sky above than from the ground.
    float sky = lerp(0.7, 1.2, normal.z * 0.5 + 0.5);
    float3 color = input.color * (ambient * sky + (1.0 - ambient) * facing);

    // The shine of the lamp on smooth surfaces.
    float3 halfway = normalize(towardsLight + towardsEye);
    float shine = pow(saturate(dot(normal, halfway)), 40.0) * facing;
    color += shine * 0.30;

    // Surfaces seen edge-on get darker: gives round shapes their volume.
    float edge = pow(1.0 - saturate(dot(normal, towardsEye)), 3.0);
    color *= 1.0 - 0.40 * edge;

    return float4(saturate(color), 1.0);
}
)";

}  // namespace

bool MeshPipeline::Initialize(ID3D11Device* device) {
    Release();

    ComPtr<ID3DBlob> vertexCode;
    ComPtr<ID3DBlob> pixelCode;
    if (!CompileShader(kShaderSource, "VertexMain", "vs_4_0", vertexCode) ||
        !CompileShader(kShaderSource, "PixelMain", "ps_4_0", pixelCode)) {
        return false;
    }

    const D3D11_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };

    D3D11_BUFFER_DESC constants = {};
    constants.ByteWidth = sizeof(MeshFrameConstants);
    constants.Usage = D3D11_USAGE_DYNAMIC;
    constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    constants.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    const bool created =
        SUCCEEDED(device->CreateVertexShader(vertexCode->GetBufferPointer(),
                                             vertexCode->GetBufferSize(), nullptr,
                                             vertexShader_.Put())) &&
        SUCCEEDED(device->CreatePixelShader(pixelCode->GetBufferPointer(),
                                            pixelCode->GetBufferSize(), nullptr,
                                            pixelShader_.Put())) &&
        SUCCEEDED(device->CreateInputLayout(layout, 3, vertexCode->GetBufferPointer(),
                                            vertexCode->GetBufferSize(), inputLayout_.Put())) &&
        SUCCEEDED(device->CreateBuffer(&constants, nullptr, constantBuffer_.Put()));
    if (!created) {
        Release();
    }
    return created;
}

void MeshBuffer::Release() {
    indexBuffer_.Reset();
    vertexBuffer_.Reset();
    indexCount_ = 0;
}

void MeshPipeline::Release() {
    constantBuffer_.Reset();
    inputLayout_.Reset();
    pixelShader_.Reset();
    vertexShader_.Reset();
}

bool MeshBuffer::Upload(ID3D11Device* device, const Mesh& mesh) {
    Release();
    if (mesh.indices.empty()) {
        return true;  // an empty scene is valid: nothing to draw
    }

    D3D11_BUFFER_DESC vertices = {};
    vertices.ByteWidth = static_cast<UINT>(mesh.vertices.size() * sizeof(MeshVertex));
    vertices.Usage = D3D11_USAGE_IMMUTABLE;
    vertices.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vertexData = {};
    vertexData.pSysMem = mesh.vertices.data();

    D3D11_BUFFER_DESC indices = {};
    indices.ByteWidth = static_cast<UINT>(mesh.indices.size() * sizeof(std::uint32_t));
    indices.Usage = D3D11_USAGE_IMMUTABLE;
    indices.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA indexData = {};
    indexData.pSysMem = mesh.indices.data();

    if (FAILED(device->CreateBuffer(&vertices, &vertexData, vertexBuffer_.Put())) ||
        FAILED(device->CreateBuffer(&indices, &indexData, indexBuffer_.Put()))) {
        Release();
        return false;
    }
    indexCount_ = static_cast<UINT>(mesh.indices.size());
    return true;
}

void MeshPipeline::Begin(ID3D11DeviceContext* context, const MeshFrameConstants& constants) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(context->Map(constantBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &constants, sizeof(constants));
        context->Unmap(constantBuffer_.Get(), 0);
    }

    ID3D11Buffer* constantBuffer = constantBuffer_.Get();
    context->IASetInputLayout(inputLayout_.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertexShader_.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, &constantBuffer);
    context->PSSetShader(pixelShader_.Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 1, &constantBuffer);
}

void MeshPipeline::Draw(ID3D11DeviceContext* context, const MeshBuffer& mesh) {
    if (mesh.indexCount_ == 0) {
        return;
    }
    ID3D11Buffer* vertexBuffer = mesh.vertexBuffer_.Get();
    const UINT stride = sizeof(MeshVertex);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, &vertexBuffer, &stride, &offset);
    context->IASetIndexBuffer(mesh.indexBuffer_.Get(), DXGI_FORMAT_R32_UINT, 0);
    context->DrawIndexed(mesh.indexCount_, 0, 0);
}
