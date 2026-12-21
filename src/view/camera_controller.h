#pragma once

#include <cmath>
#include <functional>
#include <optional>

#include "view/camera.h"
#include "view/viewport.h"

// Turns mouse gestures into camera movements, with AutoCAD's conventions:
// middle-button drag pans, Shift + middle-button drag orbits, the wheel zooms.
//
// Every gesture is anchored on what is under the cursor when it starts (an
// object, else the ground, else the depth of the camera's target): that
// point follows the cursor in a pan, stays still in an orbit or a zoom.
//
// Positions are pixels in the window; the 3D view occupies the "viewport"
// rectangle of it. Knows nothing about Windows itself.
class CameraController {
public:
    // Tells where a line of sight meets the model, as a distance in multiples
    // of the ray's direction, or nothing when it meets no object.
    using SurfaceFinder = std::function<std::optional<double>(const Ray&)>;

    explicit CameraController(OrbitCamera& camera) : camera_(camera) {}

    void SetSurfaceFinder(SurfaceFinder finder) { findSurface_ = std::move(finder); }

    void SetViewport(const Viewport& viewport) { viewport_ = viewport; }
    const Viewport& GetViewport() const { return viewport_; }

    // The line of sight through a pixel of the window.
    Ray PixelRay(int x, int y) const {
        return camera_.PixelRay(OffsetX(x), OffsetY(y), viewport_.height);
    }

    void BeginDrag(int x, int y, bool orbit) {
        dragging_ = true;
        orbiting_ = orbit;
        lastX_ = x;
        lastY_ = y;
        anchor_ = FindAnchor(x, y);
    }

    bool Dragging() const { return dragging_; }

    // Returns true when the camera moved and the view must be redrawn.
    bool MoveTo(int x, int y) {
        if (!dragging_) {
            return false;
        }
        const int deltaX = x - lastX_;
        const int deltaY = y - lastY_;
        if (deltaX == 0 && deltaY == 0) {
            return false;
        }
        lastX_ = x;
        lastY_ = y;
        if (orbiting_) {
            camera_.OrbitAround(anchor_.point, -deltaX * kRadiansPerPixel,
                                deltaY * kRadiansPerPixel);
        } else {
            camera_.Pan(deltaX, deltaY, viewport_.height, anchor_.depth);
        }
        return true;
    }

    void EndDrag() { dragging_ = false; }

    // One notch is one step of the mouse wheel; positive zooms in.
    void Zoom(int x, int y, double notches) {
        camera_.ZoomAbout(FindAnchor(x, y).point, std::pow(kZoomPerNotch, -notches));
    }

private:
    static constexpr double kZoomPerNotch = 1.25;
    static constexpr double kRadiansPerPixel = 0.007;  // about 0.4 degree

    struct Anchor {
        Vec3 point;
        double depth = 1.0;  // in multiples of the distance to the target
    };

    Anchor FindAnchor(int x, int y) const {
        const Ray ray = PixelRay(x, y);
        // The ray's direction reaches the depth of the target, so a distance
        // along the ray is directly a depth in multiples of it.
        double depth = 1.0;
        const std::optional<double> surface = findSurface_ ? findSurface_(ray) : std::nullopt;
        if (surface) {
            depth = *surface;
        } else if (ray.direction.z != 0.0) {
            const double ground = -ray.origin.z / ray.direction.z;
            if (ground > 0.0 && ground <= OrbitCamera::kMaxGroundReach) {
                depth = ground;
            }
        }
        return {ray.origin + ray.direction * depth, depth};
    }

    // Position of a pixel relative to the center of the 3D view.
    double OffsetX(int x) const { return x - viewport_.x - viewport_.width / 2.0; }
    double OffsetY(int y) const { return y - viewport_.y - viewport_.height / 2.0; }

    OrbitCamera& camera_;
    SurfaceFinder findSurface_;
    Viewport viewport_;
    bool dragging_ = false;
    bool orbiting_ = false;
    int lastX_ = 0;
    int lastY_ = 0;
    Anchor anchor_;
};
