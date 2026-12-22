#pragma once

#include <windows.h>

#include <cstddef>
#include <functional>
#include <optional>

#include "core/config.h"
#include "geometry/scene_meshes.h"
#include "model/scene.h"
#include "render/flat_pipeline.h"
#include "render/graphics_device.h"
#include "render/ground_grid.h"
#include "render/mesh_pipeline.h"
#include "render/point_pipeline.h"
#include "render/ui_canvas.h"
#include "view/camera.h"
#include "view/viewport.h"

// Draws the content of the window: the 3D view (solids of the model and
// ground grid) with Direct3D 11, then the 2D interface on top.
class Renderer {
public:
    bool Initialize(HWND hwnd);
    void Resize(UINT width, UINT height);
    void SetAntialiasing(bool enabled);
    // Forgets the kept image of the 3D view: something changed that the
    // renderer cannot see by itself (a display setting).
    void InvalidateView() { viewImageValid_ = false; }
    // To call when the scene object itself is replaced (project opened or
    // created): its revision numbers start over, so they prove nothing.
    void InvalidateScene() {
        sceneUploaded_ = false;
        viewImageValid_ = false;
    }
    // The points of a scan to show behind the model, or none. They belong
    // to the caller and must stay where they are while they are shown.
    void SetPointCloud(const std::vector<CloudPoint>* points) {
        cloud_ = points;
        cloudUploaded_ = false;
        viewImageValid_ = false;
    }
    // Where the scan was moved to.
    void SetPointCloudOffset(Vec3 offset) {
        cloudOffset_ = offset;
        viewImageValid_ = false;
        cloudImageValid_ = false;
    }
    // While the view changes, a scan is drawn thinner, to keep up with the
    // mouse. True once after such a frame: the caller then asks for the
    // whole scan with Refine() when the view has stopped changing.
    bool TakeCoarse() {
        const bool coarse = drewCoarse_;
        drewCoarse_ = false;
        return coarse;
    }
    void Refine() {
        refine_ = true;
        viewImageValid_ = false;
    }
    // What to draw in one frame.
    struct Frame {
        const OrbitCamera& camera;
        const Scene& scene;
        SceneMeshes& meshes;  // triangles of the scene's objects
        // Positions in the scene of the objects to highlight, in order.
        std::vector<std::size_t> selected;
        // An object being drawn by a command, not yet part of the scene.
        const SceneObject* preview = nullptr;
        // Changes when the preview does (see the commands' Revision()).
        unsigned long long previewRevision = 0;
        // Where the 3D view goes in the window.
        Viewport viewport;
    };
    // "drawInterface" is called once the scene is drawn, to add the interface.
    void Render(const Frame& frame, const AppConfig& config,
                const std::function<void(UiCanvas&)>& drawInterface);

private:
    // Builds the GPU resources if they do not exist (first frame, or after
    // the graphics device was lost).
    bool EnsureResources();
    void ReleaseResources();
    // Sends the solids to the graphics card again when the scene or the
    // selection changed.
    void SyncScene(const Frame& frame, const AppConfig& config);
    // True when the image of the 3D view drawn last time is still right.
    bool SameView(const Frame& frame) const;
    void RememberView(const Frame& frame);

    void DrawView(const Frame& frame, const AppConfig& config);
    void DrawSolids(const Frame& frame, const float viewProjection[16]);
    void DrawEdges(const float viewProjection[16]);
    void DrawGrid(const OrbitCamera& camera, const AppConfig& config,
                  const float viewProjection[16], const float background[4]);
    void DrawInterface(const std::function<void(UiCanvas&)>& drawInterface);

    HWND hwnd_ = nullptr;
    UINT width_ = 0;
    UINT height_ = 0;
    GraphicsDevice device_;
    UiCanvas canvas_;
    FlatPipeline flat_;
    MeshPipeline solids_;
    PointPipeline points_;
    const std::vector<CloudPoint>* cloud_ = nullptr;
    bool cloudUploaded_ = false;
    Vec3 cloudOffset_;
    bool refine_ = false;      // the next frame shows every point
    bool drewCoarse_ = false;  // the last frame drawn did not
    // The whole scan as last drawn, kept by the device: while the view stays
    // the same, it is put back instead of being drawn again.
    bool cloudImageValid_ = false;
    OrbitCamera cloudCamera_;
    Viewport cloudViewport_;
    COLORREF cloudBackground_ = 0;
    GroundGrid grid_;
    MeshBuffer sceneBuffer_;
    MeshBuffer previewBuffer_;
    Mesh sceneMesh_;
    std::vector<FlatVertex> sceneEdges_;  // the edges of the solids, two corners each
    Mesh previewMesh_;
    bool sceneUploaded_ = false;
    unsigned long long sceneRevision_ = 0;
    std::vector<std::size_t> sceneSelection_;

    // The 3D view is drawn in an image that is kept between frames: while
    // nothing in it changes (the mouse only moves over the ribbon, a letter
    // is typed...), that image is shown again instead of being drawn again.
    bool viewImageValid_ = false;
    OrbitCamera viewCamera_;
    Viewport viewViewport_;
    unsigned long long viewSceneRevision_ = 0;
    std::vector<std::size_t> viewSelection_;
    bool viewHasPreview_ = false;
    unsigned long long viewPreviewRevision_ = 0;
};
