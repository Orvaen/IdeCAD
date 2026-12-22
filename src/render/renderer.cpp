#include "render/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "geometry/scene_meshes.h"
#include "geometry/tessellator.h"

namespace {

// Share of the light that reaches faces turned away from the light source.
const float kAmbientLight = 0.38f;

// The edges of a solid are drawn in its own color, this much darker.
const float kEdgeShade = 0.42f;
// ... and this much nearer than the faces they lie on (in depth, where 1 is
// the far end of the view), so that the faces do not cover them.
const float kEdgeLift = 6e-6f;

// Side of a point of a scan on screen, in pixels.
const float kCloudPointSize = 2.0f;
// ... and in the model (mm): about the distance between two points of a scan.
const float kCloudPointSpan = 6.0f;

// How much of the selection color replaces the color of a selected object.
const double kSelectionStrength = 0.7;

COLORREF Blend(COLORREF from, COLORREF to, double amount) {
    const auto channel = [amount](int a, int b) {
        return static_cast<BYTE>(a + (b - a) * amount + 0.5);
    };
    return RGB(channel(GetRValue(from), GetRValue(to)), channel(GetGValue(from), GetGValue(to)),
               channel(GetBValue(from), GetBValue(to)));
}

}  // namespace

bool Renderer::Initialize(HWND hwnd) {
    hwnd_ = hwnd;
    RECT client;
    GetClientRect(hwnd, &client);
    width_ = static_cast<UINT>(client.right);
    height_ = static_cast<UINT>(client.bottom);
    // A window that has no size yet gets its resources on the first Render.
    return width_ == 0 || height_ == 0 || EnsureResources();
}

bool Renderer::EnsureResources() {
    if (device_.IsReady()) {
        return true;
    }
    if (width_ == 0 || height_ == 0) {
        return false;
    }
    if (!device_.Initialize(hwnd_, width_, height_) || !flat_.Initialize(device_.Device()) ||
        !solids_.Initialize(device_.Device()) || !points_.Initialize(device_.Device()) ||
        !canvas_.Initialize()) {
        ReleaseResources();
        return false;
    }
    return true;
}

void Renderer::ReleaseResources() {
    canvas_.Release();
    previewBuffer_.Release();
    sceneBuffer_.Release();
    points_.Release();
    cloudUploaded_ = false;
    solids_.Release();
    flat_.Release();
    device_.Release();
    sceneUploaded_ = false;
    viewImageValid_ = false;
}

void Renderer::Resize(UINT width, UINT height) {
    width_ = width;
    height_ = height;
    if (!device_.IsReady()) {
        return;
    }
    canvas_.ReleaseTarget();  // it holds the screen image, which is about to change
    viewImageValid_ = false;
    if (!device_.Resize(width, height)) {
        ReleaseResources();  // rebuilt by the next Render
    }
}

void Renderer::SetAntialiasing(bool enabled) {
    canvas_.ReleaseTarget();  // it holds the screen image
    viewImageValid_ = false;
    if (!device_.SetAntialiasing(enabled)) {
        ReleaseResources();  // rebuilt by the next Render
    }
}

void Renderer::SyncScene(const Frame& frame, const AppConfig& config) {
    const Scene& scene = frame.scene;
    if (sceneUploaded_ && sceneRevision_ == scene.Revision() &&
        sceneSelection_ == frame.selected) {
        return;
    }

    sceneMesh_.Clear();
    sceneEdges_.clear();
    const auto& objects = scene.Objects();
    for (std::size_t index = 0; index < objects.size(); ++index) {
        const std::size_t firstVertex = sceneMesh_.vertices.size();
        AppendMesh(frame.meshes.Of(scene, index), sceneMesh_);
        const bool selected =
            std::binary_search(frame.selected.begin(), frame.selected.end(), index);
        const COLORREF shown = selected
                                   ? Blend(objects[index].color, config.selection,
                                           kSelectionStrength)
                                   : objects[index].color;
        const float r = GetRValue(shown) / 255.0f * kEdgeShade;
        const float g = GetGValue(shown) / 255.0f * kEdgeShade;
        const float b = GetBValue(shown) / 255.0f * kEdgeShade;
        const std::vector<float>& edges = frame.meshes.EdgesOf(scene, index);
        for (std::size_t i = 0; i + 2 < edges.size(); i += 3) {
            sceneEdges_.push_back({edges[i], edges[i + 1], edges[i + 2], r, g, b});
        }
        if (selected) {
            // The selected object takes a tint of the selection color.
            const COLORREF color = shown;
            for (std::size_t v = firstVertex; v < sceneMesh_.vertices.size(); ++v) {
                sceneMesh_.vertices[v].r = GetRValue(color) / 255.0f;
                sceneMesh_.vertices[v].g = GetGValue(color) / 255.0f;
                sceneMesh_.vertices[v].b = GetBValue(color) / 255.0f;
            }
        }
    }

    sceneUploaded_ = sceneBuffer_.Upload(device_.Device(), sceneMesh_);
    sceneRevision_ = scene.Revision();
    sceneSelection_ = frame.selected;
}

bool Renderer::SameView(const Frame& frame) const {
    const OrbitCamera& camera = frame.camera;
    const bool sameCamera =
        Length(camera.target - viewCamera_.target) == 0.0 &&
        camera.distance == viewCamera_.distance && camera.yaw == viewCamera_.yaw &&
        camera.pitch == viewCamera_.pitch;
    const bool sameViewport =
        frame.viewport.x == viewViewport_.x && frame.viewport.y == viewViewport_.y &&
        frame.viewport.width == viewViewport_.width &&
        frame.viewport.height == viewViewport_.height;
    const bool hasPreview = frame.preview != nullptr;
    return viewImageValid_ && sameCamera && sameViewport &&
           frame.scene.Revision() == viewSceneRevision_ && frame.selected == viewSelection_ &&
           hasPreview == viewHasPreview_ &&
           (!hasPreview || frame.previewRevision == viewPreviewRevision_);
}

void Renderer::RememberView(const Frame& frame) {
    viewImageValid_ = true;
    viewCamera_ = frame.camera;
    viewViewport_ = frame.viewport;
    viewSceneRevision_ = frame.scene.Revision();
    viewSelection_ = frame.selected;
    viewHasPreview_ = frame.preview != nullptr;
    viewPreviewRevision_ = frame.previewRevision;
}

void Renderer::Render(const Frame& frame, const AppConfig& config,
                      const std::function<void(UiCanvas&)>& drawInterface) {
    if (width_ == 0 || height_ == 0 || !EnsureResources()) {
        return;
    }

    if (!SameView(frame)) {
        DrawView(frame, config);
        RememberView(frame);
    }
    // Copies the image of the 3D view to the screen image, antialiased.
    device_.EndScene();

    DrawInterface(drawInterface);

    if (!device_.Present()) {
        // Graphics device lost: start over on the next frame.
        ReleaseResources();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Renderer::DrawView(const Frame& frame, const AppConfig& config) {
    SyncScene(frame, config);

    const float background[4] = {GetRValue(config.background) / 255.0f,
                                 GetGValue(config.background) / 255.0f,
                                 GetBValue(config.background) / 255.0f, 1.0f};
    float viewProjection[16];
    const Viewport& viewport = frame.viewport;
    frame.camera.ViewProjection(static_cast<double>(viewport.width) / viewport.height)
        .CopyTo(viewProjection);

    device_.BeginScene(background);
    device_.SetViewport(viewport.x, viewport.y, viewport.width, viewport.height);
    if (!cloudUploaded_) {
        static const std::vector<CloudPoint> none;
        points_.Upload(device_.Device(), cloud_ ? *cloud_ : none);
        cloudUploaded_ = true;
        cloudImageValid_ = false;
    }
    const OrbitCamera& camera = frame.camera;
    const bool kept =
        points_.HasPoints() && cloudImageValid_ && device_.HasSavedScene() &&
        config.background == cloudBackground_ &&
        Length(camera.target - cloudCamera_.target) == 0.0 &&
        camera.distance == cloudCamera_.distance && camera.yaw == cloudCamera_.yaw &&
        camera.pitch == cloudCamera_.pitch && viewport.x == cloudViewport_.x &&
        viewport.y == cloudViewport_.y && viewport.width == cloudViewport_.width &&
        viewport.height == cloudViewport_.height;
    if (kept) {
        // The scan is already drawn for this view: its image, as it was.
        device_.RestoreScene();
        drewCoarse_ = false;
        refine_ = false;
        DrawSolids(frame, viewProjection);
        DrawEdges(viewProjection);
        if (config.settings.showGrid) {
            DrawGrid(frame.camera, config, viewProjection, background);
        }
        return;
    }
    // Thinner while the view changes; its points larger then, to stay a surface.
    const bool coarse = points_.HasPoints() && !refine_;
    const float offset[3] = {static_cast<float>(cloudOffset_.x),
                             static_cast<float>(cloudOffset_.y),
                             static_cast<float>(cloudOffset_.z)};
    points_.Draw(device_.Context(), viewProjection, kCloudPointSize,
                 coarse ? kCloudPointSpan * 2.5f : kCloudPointSpan,
                 static_cast<float>(1.0 / std::tan(OrbitCamera::kVerticalFov / 2.0)),
                 viewport.width, viewport.height, offset, coarse);
    drewCoarse_ = coarse;
    refine_ = false;
    cloudImageValid_ = false;
    if (points_.HasPoints() && !coarse && device_.SaveScene()) {
        cloudImageValid_ = true;
        cloudCamera_ = camera;
        cloudViewport_ = viewport;
        cloudBackground_ = config.background;
    }
    DrawSolids(frame, viewProjection);
    DrawEdges(viewProjection);
    if (config.settings.showGrid) {
        DrawGrid(frame.camera, config, viewProjection, background);
    }
}

void Renderer::DrawSolids(const Frame& frame, const float viewProjection[16]) {
    const OrbitCamera& camera = frame.camera;
    MeshFrameConstants constants = {};
    std::memcpy(constants.viewProjection, viewProjection, sizeof(constants.viewProjection));

    // The light follows the camera, from above its left shoulder, so the
    // model is never seen from its dark side.
    const Vec3 towardsLight =
        Normalize(camera.ToEye() + camera.Right() * -0.45 + camera.Up() * 0.6);
    constants.towardsLight[0] = static_cast<float>(towardsLight.x);
    constants.towardsLight[1] = static_cast<float>(towardsLight.y);
    constants.towardsLight[2] = static_cast<float>(towardsLight.z);
    constants.ambient = kAmbientLight;
    const Vec3 eye = camera.Eye();
    constants.eyePosition[0] = static_cast<float>(eye.x);
    constants.eyePosition[1] = static_cast<float>(eye.y);
    constants.eyePosition[2] = static_cast<float>(eye.z);

    solids_.Begin(device_.Context(), constants);
    solids_.Draw(device_.Context(), sceneBuffer_);

    // The preview changes with every move of the cursor: rebuilt each frame.
    if (frame.preview) {
        previewMesh_.Clear();
        AppendObject(*frame.preview, previewMesh_);
        if (previewBuffer_.Upload(device_.Device(), previewMesh_)) {
            solids_.Draw(device_.Context(), previewBuffer_);
        }
    }
}

void Renderer::DrawEdges(const float viewProjection[16]) {
    if (sceneEdges_.empty()) {
        return;
    }
    FlatFrameConstants constants = {};
    std::memcpy(constants.viewProjection, viewProjection, sizeof(constants.viewProjection));
    // Brought nearer: the depth of a point is its third number over its
    // fourth, once through the matrix.
    for (int row = 0; row < 4; ++row) {
        constants.viewProjection[row * 4 + 2] -= kEdgeLift * constants.viewProjection[row * 4 + 3];
    }
    // No fading with the distance, which is for the grid.
    constants.fadeStart = 1e30f;
    constants.fadeEnd = 2e30f;
    flat_.Draw(device_.Device(), device_.Context(), sceneEdges_, constants,
               D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
}

void Renderer::DrawGrid(const OrbitCamera& camera, const AppConfig& config,
                        const float viewProjection[16], const float background[4]) {
    BuildGroundGrid(camera, config, grid_);

    FlatFrameConstants constants = {};
    std::memcpy(constants.viewProjection, viewProjection, sizeof(constants.viewProjection));
    constants.fadeCenter[0] = grid_.fadeCenter[0];
    constants.fadeCenter[1] = grid_.fadeCenter[1];
    constants.fadeStart = grid_.fadeStart;
    constants.fadeEnd = grid_.fadeEnd;
    std::memcpy(constants.background, background, sizeof(constants.background));

    flat_.Draw(device_.Device(), device_.Context(), grid_.vertices, constants,
               D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
}

void Renderer::DrawInterface(const std::function<void(UiCanvas&)>& drawInterface) {
    if (!canvas_.HasTarget()) {
        ComPtr<IDXGISurface> surface;
        if (!device_.ScreenSurface(surface.Put()) || !canvas_.AttachTo(surface.Get())) {
            return;
        }
    }
    canvas_.Begin();
    drawInterface(canvas_);
    if (!canvas_.End()) {
        canvas_.ReleaseTarget();  // attached again on the next frame
    }
}
