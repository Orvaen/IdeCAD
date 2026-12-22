#include "render/point_pipeline.h"

#include <cstring>

#include "core/parallel.h"
#include "render/shader_compiler.h"

namespace {

// Values of one frame. The layout must match the "Frame" block of the shader.
struct PointFrameConstants {
    float viewProjection[16];
    float halfSize[2];   // of a point at its smallest, as a share of the view
    float worldReach[2]; // half of its size in the model, through the projection
    float offset[3];     // added to every point
    float padding;
};

// The points are sent in this many rounds, each one point in so many taken
// through the whole scan: the first round alone is the scan, thinner.
const std::size_t kRounds = 8;

const char kShaderSource[] = R"(
cbuffer Frame : register(b0) {
    row_major float4x4 viewProjection;
    float2 halfSize;
    float2 worldReach;
    float3 offset;
    float padding;
};

struct VertexInput {
    float3 position : POSITION;
    float4 color : COLOR;
};

struct Corner {
    float4 position : SV_Position;
    float3 color : COLOR;
};

Corner VertexMain(VertexInput input) {
    Corner output;
    output.position = mul(float4(input.position + offset, 1.0), viewProjection);
    output.color = input.color.rgb;
    return output;
}

// Each point becomes a square that faces the screen.
[maxvertexcount(4)]
void GeometryMain(point Corner input[1], inout TriangleStream<Corner> stream) {
    float4 center = input[0].position;
    if (center.w <= 0.0) {
        return;  // behind the viewer
    }
    float2 reach = clamp(worldReach, halfSize * center.w, halfSize * center.w * 4.0);
    Corner corner;
    corner.color = input[0].color;
    corner.position = center + float4(-reach.x, -reach.y, 0.0, 0.0);
    stream.Append(corner);
    corner.position = center + float4(-reach.x, reach.y, 0.0, 0.0);
    stream.Append(corner);
    corner.position = center + float4(reach.x, -reach.y, 0.0, 0.0);
    stream.Append(corner);
    corner.position = center + float4(reach.x, reach.y, 0.0, 0.0);
    stream.Append(corner);
}

float4 PixelMain(Corner input) : SV_Target {
    return float4(input.color, 1.0);
}
)";

}  // namespace

bool PointPipeline::Initialize(ID3D11Device* device) {
    Release();

    ComPtr<ID3DBlob> vertexCode;
    ComPtr<ID3DBlob> geometryCode;
    ComPtr<ID3DBlob> pixelCode;
    if (!CompileShader(kShaderSource, "VertexMain", "vs_4_0", vertexCode) ||
        !CompileShader(kShaderSource, "GeometryMain", "gs_4_0", geometryCode) ||
        !CompileShader(kShaderSource, "PixelMain", "ps_4_0", pixelCode)) {
        return false;
    }

    const D3D11_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };

    D3D11_BUFFER_DESC constants = {};
    constants.ByteWidth = sizeof(PointFrameConstants);
    constants.Usage = D3D11_USAGE_DYNAMIC;
    constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    constants.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    const bool created =
        SUCCEEDED(device->CreateVertexShader(vertexCode->GetBufferPointer(),
                                             vertexCode->GetBufferSize(), nullptr,
                                             vertexShader_.Put())) &&
        SUCCEEDED(device->CreateGeometryShader(geometryCode->GetBufferPointer(),
                                               geometryCode->GetBufferSize(), nullptr,
                                               geometryShader_.Put())) &&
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

void PointPipeline::Release() {
    vertexBuffer_.Reset();
    count_ = 0;
    constantBuffer_.Reset();
    inputLayout_.Reset();
    pixelShader_.Reset();
    geometryShader_.Reset();
    vertexShader_.Reset();
}

bool PointPipeline::Upload(ID3D11Device* device, const std::vector<CloudPoint>& points) {
    vertexBuffer_.Reset();
    count_ = 0;
    if (points.empty()) {
        return true;
    }
    // Each round has its place in the result: the cores share the rounds.
    std::vector<CloudPoint> ordered(points.size());
    std::size_t roundAt[kRounds + 1] = {};
    for (std::size_t round = 0; round < kRounds; ++round) {
        const std::size_t inRound =
            points.size() > round ? (points.size() - round + kRounds - 1) / kRounds : 0;
        roundAt[round + 1] = roundAt[round] + inRound;
    }
    int workers = 0;
    ParallelFor(kRounds, 1, workers, [&](std::size_t first, std::size_t last, int) {
        for (std::size_t round = first; round < last; ++round) {
            CloudPoint* to = ordered.data() + roundAt[round];
            for (std::size_t i = round; i < points.size(); i += kRounds) {
                *to++ = points[i];
            }
        }
    });
    D3D11_BUFFER_DESC description = {};
    description.ByteWidth = static_cast<UINT>(points.size() * sizeof(CloudPoint));
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA data = {};
    data.pSysMem = ordered.data();
    if (FAILED(device->CreateBuffer(&description, &data, vertexBuffer_.Put()))) {
        return false;
    }
    count_ = static_cast<UINT>(points.size());
    return true;
}

void PointPipeline::Draw(ID3D11DeviceContext* context, const float viewProjection[16],
                         float pixels, float size, float verticalScale, int viewWidth,
                         int viewHeight, const float offset[3], bool coarse) {
    if (count_ == 0 || viewWidth <= 0 || viewHeight <= 0) {
        return;
    }
    PointFrameConstants constants = {};
    std::memcpy(constants.viewProjection, viewProjection, sizeof(constants.viewProjection));
    // The view is two units wide and two high, whatever its size in pixels.
    constants.halfSize[0] = pixels / static_cast<float>(viewWidth);
    constants.halfSize[1] = pixels / static_cast<float>(viewHeight);
    constants.worldReach[0] = size / 2.0f * verticalScale * static_cast<float>(viewHeight) /
                              static_cast<float>(viewWidth);
    constants.worldReach[1] = size / 2.0f * verticalScale;
    std::memcpy(constants.offset, offset, sizeof(constants.offset));
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(context->Map(constantBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &constants, sizeof(constants));
        context->Unmap(constantBuffer_.Get(), 0);
    }

    ID3D11Buffer* constantBuffer = constantBuffer_.Get();
    ID3D11Buffer* vertexBuffer = vertexBuffer_.Get();
    const UINT stride = sizeof(CloudPoint);
    const UINT first = 0;
    context->IASetInputLayout(inputLayout_.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    context->IASetVertexBuffers(0, 1, &vertexBuffer, &stride, &first);
    context->VSSetShader(vertexShader_.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, &constantBuffer);
    context->GSSetShader(geometryShader_.Get(), nullptr, 0);
    context->GSSetConstantBuffers(0, 1, &constantBuffer);
    context->PSSetShader(pixelShader_.Get(), nullptr, 0);
    // The first round holds the points 0, 8, 16...: one more than an eighth at most.
    context->Draw(coarse ? (count_ + kRounds - 1) / kRounds : count_, 0);
    // The other pipelines have no such stage.
    context->GSSetShader(nullptr, nullptr, 0);
}
