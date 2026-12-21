#include "render/flat_pipeline.h"

#include <cstring>

#include "render/shader_compiler.h"

namespace {

// Compiled at startup by the Direct3D compiler that ships with Windows.
const char kShaderSource[] = R"(
cbuffer Frame : register(b0) {
    row_major float4x4 viewProjection;
    float2 fadeCenter;
    float fadeStart;
    float fadeEnd;
    float3 background;
    float padding;
};

struct VertexInput {
    float3 position : POSITION;
    float3 color : COLOR;
};

struct VertexOutput {
    float4 position : SV_Position;
    float3 color : COLOR;
    float2 ground : TEXCOORD0;
};

VertexOutput VertexMain(VertexInput input) {
    VertexOutput output;
    output.position = mul(float4(input.position, 1.0), viewProjection);
    output.color = input.color;
    output.ground = input.position.xy;
    return output;
}

float4 PixelMain(VertexOutput input) : SV_Target {
    float fade = saturate((distance(input.ground, fadeCenter) - fadeStart) /
                          max(fadeEnd - fadeStart, 1e-6));
    return float4(lerp(input.color, background, fade), 1.0);
}
)";

}  // namespace

bool FlatPipeline::Initialize(ID3D11Device* device) {
    Release();

    ComPtr<ID3DBlob> vertexCode;
    ComPtr<ID3DBlob> pixelCode;
    if (!CompileShader(kShaderSource, "VertexMain", "vs_4_0", vertexCode) ||
        !CompileShader(kShaderSource, "PixelMain", "ps_4_0", pixelCode)) {
        return false;
    }

    const D3D11_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };

    D3D11_BUFFER_DESC constants = {};
    constants.ByteWidth = sizeof(FlatFrameConstants);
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
        SUCCEEDED(device->CreateInputLayout(layout, 2, vertexCode->GetBufferPointer(),
                                            vertexCode->GetBufferSize(), inputLayout_.Put())) &&
        SUCCEEDED(device->CreateBuffer(&constants, nullptr, constantBuffer_.Put()));
    if (!created) {
        Release();
    }
    return created;
}

void FlatPipeline::Release() {
    vertexBuffer_.Reset();
    vertexCapacity_ = 0;
    constantBuffer_.Reset();
    inputLayout_.Reset();
    pixelShader_.Reset();
    vertexShader_.Reset();
}

// The vertex buffer grows when needed and is reused from frame to frame.
bool FlatPipeline::EnsureVertexCapacity(ID3D11Device* device, size_t vertexCount) {
    if (vertexBuffer_ && vertexCapacity_ >= vertexCount) {
        return true;
    }
    D3D11_BUFFER_DESC description = {};
    description.ByteWidth = static_cast<UINT>(vertexCount * sizeof(FlatVertex));
    description.Usage = D3D11_USAGE_DYNAMIC;
    description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&description, nullptr, vertexBuffer_.Put()))) {
        vertexCapacity_ = 0;
        return false;
    }
    vertexCapacity_ = vertexCount;
    return true;
}

void FlatPipeline::Draw(ID3D11Device* device, ID3D11DeviceContext* context,
                        const std::vector<FlatVertex>& vertices,
                        const FlatFrameConstants& constants,
                        D3D11_PRIMITIVE_TOPOLOGY topology) {
    if (vertices.empty() || !EnsureVertexCapacity(device, vertices.size())) {
        return;
    }

    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(context->Map(vertexBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return;
    }
    std::memcpy(mapped.pData, vertices.data(), vertices.size() * sizeof(FlatVertex));
    context->Unmap(vertexBuffer_.Get(), 0);

    if (FAILED(context->Map(constantBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return;
    }
    std::memcpy(mapped.pData, &constants, sizeof(constants));
    context->Unmap(constantBuffer_.Get(), 0);

    ID3D11Buffer* vertexBuffer = vertexBuffer_.Get();
    ID3D11Buffer* constantBuffer = constantBuffer_.Get();
    const UINT stride = sizeof(FlatVertex);
    const UINT offset = 0;
    context->IASetInputLayout(inputLayout_.Get());
    context->IASetPrimitiveTopology(topology);
    context->IASetVertexBuffers(0, 1, &vertexBuffer, &stride, &offset);
    context->VSSetShader(vertexShader_.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, &constantBuffer);
    context->PSSetShader(pixelShader_.Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 1, &constantBuffer);
    context->Draw(static_cast<UINT>(vertices.size()), 0);
}
