#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "commands/point_input.h"
#include "math/ray.h"
#include "model/scene.h"
#include "model/steel.h"

// The interactive placing of structural steel (the Structure tab):
//   Beam       two points, at the working elevation or on members already there;
//   Column     one point on the floor, the column rising by the working height;
//   Plate      a click on a member near the end to close with a plate;
//   Stiffener  a click on a member where two stiffeners go between its flanges.
// The command goes on after each piece, until Enter or Esc.
//
// Points snap to a step, as for pipes. Near the line of a member, they snap
// onto it instead: a beam started or ended there is cut back to the face of
// that member, so its length is the one to saw.
class SteelCommand {
public:
    enum class Mode { Beam, Column, Plate, Stiffener };
    // What a number typed on the command line answers at the moment.
    enum class Asking { Point, Elevation, Height };

    bool Active() const { return active_; }
    Mode GetMode() const { return mode_; }
    Asking GetAsking() const { return asking_; }
    // True for the modes that work by clicking a member, not by placing points.
    bool PicksMember() const { return mode_ == Mode::Plate || mode_ == Mode::Stiffener; }

    // Changes every time what Preview() shows changes.
    unsigned long long Revision() const { return revision_; }

    void SetProfile(int index);
    const SteelProfile& Profile() const { return SteelProfiles()[static_cast<std::size_t>(profile_)]; }
    void SetOrtho(bool ortho) { ortho_ = ortho; }
    double Elevation() const { return elevation_; }
    double Height() const { return height_; }

    void Start(Mode mode);
    void Cancel();

    // Options: the next number typed is the elevation of beams (E) or the
    // height of columns (H); R turns the section a quarter of a turn.
    void AskElevation();
    void AskHeight();
    bool EnterValue(double value);
    void TurnSection();

    // Moves the point that follows the cursor. "ray" is the line of sight
    // through the cursor; "tolerance" is how far it may pass from the line of
    // a member to snap onto it, per unit of distance along the ray.
    void MoveCursor(const Ray& ray, const Scene& scene, double tolerance, bool vertical);
    // Puts the cursor on an exact point found by the caller (a point of a
    // scan), whatever the step and the elevation.
    void SnapCursor(Vec3 point);
    // Fixes the point under the cursor. Returns the member this completes.
    std::optional<SceneObject> Click();
    // A point given by typing. Returns false when it cannot be used; "made"
    // receives the member it completes, if any.
    bool EnterPoint(const PointInput& input, std::optional<SceneObject>& made);

    // Plate and Stiffener: the member that was clicked and where. Returns
    // what to add to the model; "message" says what was done, or why not.
    std::vector<SceneObject> OnMember(const Scene& scene, std::size_t object, Vec3 hit,
                                      std::wstring& message) const;

    // A beam between two members already there, from "start" on the line of
    // the first to "end" on the line of the second, cut back to their faces.
    std::optional<SceneObject> Link(Vec3 start, const SteelData& first, Vec3 end,
                                    const SteelData& second) const {
        return BuildBeam(start, first, end, second);
    }

    // What to display while placing; "color" replaces the member's own.
    std::optional<SceneObject> Preview(COLORREF color) const;
    // What the command line shows.
    std::wstring Prompt() const;

private:
    std::optional<SceneObject> Complete(Vec3 point, const std::optional<SteelData>& on);
    std::optional<SceneObject> BuildBeam(Vec3 start, const std::optional<SteelData>& startOn,
                                         Vec3 end, const std::optional<SteelData>& endOn) const;
    void SetCursor(std::optional<Vec3> point, std::optional<SteelData> on);

    bool active_ = false;
    Mode mode_ = Mode::Beam;
    Asking asking_ = Asking::Point;
    unsigned long long revision_ = 0;
    int profile_ = DefaultSteelProfile();
    bool ortho_ = true;
    double elevation_ = 3000.0;  // of the line of new beams
    double height_ = 3000.0;     // of new columns
    double roll_ = 0.0;          // of the section, in radians
    std::optional<Vec3> start_;          // first point of the beam being placed
    std::optional<SteelData> startOn_;   // the member that point was snapped onto
    std::optional<Vec3> cursor_;
    std::optional<SteelData> cursorOn_;
};
