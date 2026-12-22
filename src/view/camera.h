#pragma once

#include <algorithm>
#include <cmath>

#include "math/mat4.h"
#include "math/ray.h"
#include "math/vec3.h"

// The 3D view: a camera that turns around a target point of the model.
// Angles are in radians. Z is up.
class OrbitCamera {
public:
    Vec3 target;                          // the point the camera looks at
    double distance = 15000.0;            // from the eye to the target, in model units
    double yaw = -1.0471975511965976;     // -60 degrees, around the Z axis
    double pitch = 0.5235987755982988;    // 30 degrees above the ground

    // A narrow angle, as in CAD: columns stay upright near the sides of the view.
    static constexpr double kVerticalFov = 0.5235987755982988;  // 30 degrees

    // Unit vector from the target towards the eye.
    Vec3 ToEye() const {
        return {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
    }
    Vec3 Eye() const { return target + ToEye() * distance; }

    // Directions of the screen's X and Y axes, in the model.
    Vec3 Right() const { return Normalize(Cross(ToEye() * -1.0, {0.0, 0.0, 1.0})); }
    Vec3 Up() const { return Cross(Right(), ToEye() * -1.0); }

    Mat4 ViewProjection(double aspect) const {
        const Mat4 view = Mat4::LookAt(Eye(), target, {0.0, 0.0, 1.0});
        // Planes follow the zoom so depth precision stays good at any scale.
        return view * Mat4::Perspective(kVerticalFov, aspect, distance * 0.01, distance * 1000.0);
    }

    // Size in model units of one screen pixel, at the distance of the target.
    double UnitsPerPixel(int viewportHeight) const {
        return 2.0 * distance * std::tan(kVerticalFov / 2.0) / std::max(viewportHeight, 1);
    }

    // Looks at the model from a given side, keeping target and distance.
    void SetDirection(double newYaw, double newPitch) {
        yaw = newYaw;
        pitch = std::clamp(newPitch, -kMaxPitch, kMaxPitch);
    }

    // Frames a sphere (center and radius) so it fills the view.
    // aspect is width / height of the view.
    void Fit(Vec3 center, double radius, double aspect) {
        const double halfVertical = kVerticalFov / 2.0;
        const double halfHorizontal = std::atan(std::tan(halfVertical) * aspect);
        const double narrowest = std::min(halfVertical, halfHorizontal);
        target = center;
        distance = std::clamp(radius / std::sin(narrowest), kMinDistance, kMaxDistance);
    }

    void Orbit(double deltaYaw, double deltaPitch) {
        yaw += deltaYaw;
        // Stops just short of the vertical, where "up" would be undefined.
        pitch = std::clamp(pitch + deltaPitch, -kMaxPitch, kMaxPitch);
    }

    // Turns the camera while "pivot" stays at the same place on the screen.
    void OrbitAround(Vec3 pivot, double deltaYaw, double deltaPitch) {
        // Where the pivot is, as seen from the eye...
        const Vec3 offset = pivot - Eye();
        const double right = Dot(offset, Right());
        const double up = Dot(offset, Up());
        const double forward = Dot(offset, ToEye() * -1.0);
        Orbit(deltaYaw, deltaPitch);
        // ...and the eye that sees it there again with the new angles.
        const Vec3 eye = pivot - Right() * right - Up() * up + ToEye() * forward;
        target = eye - ToEye() * distance;
    }

    // Slides the target in the plane of the screen, by a distance in pixels.
    // "depth" tells how far what is being dragged is, in multiples of the
    // distance to the target, so that it stays exactly under the cursor.
    void Pan(double pixelsX, double pixelsY, int viewportHeight, double depth = 1.0) {
        const double units = UnitsPerPixel(viewportHeight) * depth;
        target = target + Right() * (-pixelsX * units) + Up() * (pixelsY * units);
    }

    // The line of sight through a pixel, given by its offset from the
    // viewport center. Its direction reaches the plane of the target.
    Ray PixelRay(double offsetX, double offsetY, int viewportHeight) const {
        const double units = UnitsPerPixel(viewportHeight);
        return {Eye(),
                ToEye() * -distance + Right() * (offsetX * units) + Up() * (-offsetY * units)};
    }

    // Finds the point of the ground (Z = 0) seen through a pixel. Returns
    // false when that pixel shows the sky, or ground too far away to be a
    // useful reference.
    bool GroundPoint(double offsetX, double offsetY, int viewportHeight, Vec3& point) const {
        const Ray ray = PixelRay(offsetX, offsetY, viewportHeight);
        if (ray.direction.z == 0.0) {
            return false;
        }
        const double t = -ray.origin.z / ray.direction.z;
        if (t <= 0.0 || t > kMaxGroundReach) {
            return false;
        }
        point = ray.origin + ray.direction * t;
        return true;
    }

    // Multiplies the distance by "factor" while "pivot" stays at the same
    // place on the screen.
    void ZoomAbout(Vec3 pivot, double factor) {
        const double newDistance = std::clamp(distance * factor, kMinDistance, kMaxDistance);
        factor = newDistance / distance;
        target = pivot + (target - pivot) * factor;
        distance = newDistance;
    }

    // Farthest usable ground point, as a multiple of the target distance.
    static constexpr double kMaxGroundReach = 20.0;

private:
    static constexpr double kMaxPitch = 1.5533430342749532;  // 89 degrees
    static constexpr double kMinDistance = 1e-3;
    static constexpr double kMaxDistance = 1e9;
};
