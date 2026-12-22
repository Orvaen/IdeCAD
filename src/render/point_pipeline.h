#pragma once

#include <d3d11.h>

#include <vector>

#include "core/com_ptr.h"
#include "io/point_cloud.h"

// Draws the points of a scan: each one a small square of its own color,
// always the same size on screen. The points are sent to the graphics card
// once and stay there.
class PointPipeline {
public:
    bool Initialize(ID3D11Device* device);
    void Release();

    // Replaces the points on the graphics card. No points: nothing is drawn.
    bool Upload(ID3D11Device* device, const std::vector<CloudPoint>& points);
    bool HasPoints() const { return count_ > 0; }

    // A point is a square of "size" model units, so that the points of a
    // surface seen from near still touch; it is never smaller on screen than
    // "pixels" nor larger than four times that. "verticalScale" is the
    // scale of the projection (one over the tangent of half its angle).
    // "offset" moves all the points. "coarse" draws one point in eight, for
    // a view that is moving: the eye does not see more, the card draws faster.
    void Draw(ID3D11DeviceContext* context, const float viewProjection[16], float pixels,
              float size, float verticalScale, int viewWidth, int viewHeight,
              const float offset[3], bool coarse);

private:
    ComPtr<ID3D11VertexShader> vertexShader_;
    ComPtr<ID3D11GeometryShader> geometryShader_;
    ComPtr<ID3D11PixelShader> pixelShader_;
    ComPtr<ID3D11InputLayout> inputLayout_;
    ComPtr<ID3D11Buffer> constantBuffer_;
    ComPtr<ID3D11Buffer> vertexBuffer_;
    UINT count_ = 0;
};
