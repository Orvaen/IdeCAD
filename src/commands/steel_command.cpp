#include "commands/steel_command.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <utility>

#include "commands/cursor_math.h"

namespace {

const double kMinLength = 20.0;  // shorter than this is not a member
const double kHalfPi = 1.5707963267948966;

std::wstring Whole(double value) {
    return std::to_wstring(std::lround(value));
}

}  // namespace

void SteelCommand::SetProfile(int index) {
    profile_ = std::clamp(index, 0, static_cast<int>(SteelProfiles().size()) - 1);
    ++revision_;
}

void SteelCommand::Start(Mode mode) {
    active_ = true;
    mode_ = mode;
    asking_ = Asking::Point;
    start_.reset();
    startOn_.reset();
    cursor_.reset();
    cursorOn_.reset();
    ++revision_;
}

void SteelCommand::Cancel() {
    active_ = false;
    asking_ = Asking::Point;
    start_.reset();
    cursor_.reset();
    ++revision_;
}

void SteelCommand::AskElevation() {
    if (mode_ == Mode::Beam && !start_) {
        asking_ = Asking::Elevation;
    }
}

void SteelCommand::AskHeight() {
    if (mode_ == Mode::Column) {
        asking_ = Asking::Height;
    }
}

bool SteelCommand::EnterValue(double value) {
    if (asking_ == Asking::Elevation) {
        elevation_ = value;
    } else if (asking_ == Asking::Height && value >= kMinLength) {
        height_ = value;
    } else {
        return false;
    }
    asking_ = Asking::Point;
    ++revision_;
    return true;
}

void SteelCommand::TurnSection() {
    roll_ = roll_ == 0.0 ? kHalfPi : 0.0;
    ++revision_;
}

void SteelCommand::SetCursor(std::optional<Vec3> point, std::optional<SteelData> on) {
    const bool moved = static_cast<bool>(point) != static_cast<bool>(cursor_) ||
                       (point && Length(*point - *cursor_) > 0.0) ||
                       static_cast<bool>(on) != static_cast<bool>(cursorOn_);
    cursor_ = point;
    cursorOn_ = std::move(on);
    if (moved) {
        ++revision_;
    }
}

void SteelCommand::SnapCursor(Vec3 point) {
    if (active_ && !PicksMember()) {
        SetCursor(point, std::nullopt);
    }
}

void SteelCommand::MoveCursor(const Ray& ray, const Scene& scene, double tolerance,
                              bool vertical) {
    if (!active_ || PicksMember()) {
        return;
    }
    if (mode_ == Mode::Column) {
        // Columns stand on the floor.
        if (const std::optional<Vec3> hit = OnLevel(ray, 0.0)) {
            SetCursor(Vec3{SnapToStep(hit->x), SnapToStep(hit->y), 0.0}, std::nullopt);
        }
        return;
    }

    // The line of a member near the cursor wins over the free position.
    const double step = SnapStep();
    std::optional<Vec3> snapped;
    std::optional<SteelData> snappedOn;
    double nearestMiss = tolerance;
    const double raySquared = Dot(ray.direction, ray.direction);
    for (const SceneObject& object : scene.Objects()) {
        if (!object.steel || object.steel->kind != SteelData::Kind::Profile) {
            continue;
        }
        const SteelData& member = *object.steel;
        const double length = Length(member.end - member.start);
        const Vec3 axis = Normalize(member.end - member.start);
        const std::optional<double> closest = ClosestOnLine(member.start, axis, ray);
        if (!closest) {
            continue;
        }
        // On the member, at a whole number of steps from its start; its two
        // ends are always in reach.
        double along = std::clamp(std::round(*closest / step) * step, 0.0, length);
        if (*closest > length - step / 2.0) {
            along = length;
        }
        // From one upright to another, the beam stays level: the point is
        // taken at the height of the first, whatever height was pointed at.
        if (start_ && std::abs(axis.z) > 0.5) {
            const double level = (start_->z - member.start.z) / axis.z;
            if (level >= 0.0 && level <= length) {
                along = level;
            }
        }
        const Vec3 point = member.start + axis * along;
        const Vec3 offset = point - ray.origin;
        const double t = Dot(offset, ray.direction) / raySquared;
        if (t <= 0.0) {
            continue;  // behind the viewer
        }
        const double miss = Length(offset - ray.direction * t) / t;
        if (miss <= nearestMiss) {
            nearestMiss = miss;
            snapped = point;
            snappedOn = member;
        }
    }
    if (snapped && !(start_ && Length(*snapped - *start_) < kMinLength)) {
        SetCursor(snapped, std::move(snappedOn));
        return;
    }

    if (!start_) {
        if (const std::optional<Vec3> hit = OnLevel(ray, elevation_)) {
            SetCursor(Vec3{SnapToStep(hit->x), SnapToStep(hit->y), elevation_}, std::nullopt);
        }
        return;
    }
    if (vertical) {
        // Straight up or down from the first point: a post, or a hanger.
        if (const std::optional<double> rise = ClosestOnLine(*start_, {0.0, 0.0, 1.0}, ray)) {
            SetCursor(*start_ + Vec3{0.0, 0.0, SnapToStep(*rise)}, std::nullopt);
        }
        return;
    }
    if (const std::optional<Vec3> hit = OnLevel(ray, start_->z)) {
        Vec3 point = {SnapToStep(hit->x), SnapToStep(hit->y), start_->z};
        if (ortho_) {
            // In line with the first point, along X or Y.
            if (std::abs(point.x - start_->x) >= std::abs(point.y - start_->y)) {
                point.y = start_->y;
            } else {
                point.x = start_->x;
            }
        }
        SetCursor(point, std::nullopt);
    }
}

std::optional<SceneObject> SteelCommand::BuildBeam(Vec3 start,
                                                   const std::optional<SteelData>& startOn,
                                                   Vec3 end,
                                                   const std::optional<SteelData>& endOn) const {
    if (Length(end - start) < kMinLength) {
        return std::nullopt;
    }
    const Vec3 direction = Normalize(end - start);
    // An end snapped onto another member stops at the face of that member:
    // half of its section, measured along this beam.
    const auto cutBack = [&](const std::optional<SteelData>& on) {
        const SteelProfile* profile = on ? FindSteelProfile(on->profile) : nullptr;
        if (!profile) {
            return 0.0;
        }
        const Frame frame = MemberFrame(on->start, on->end, on->roll);
        if (std::abs(Dot(direction, frame.zAxis)) > 0.7) {
            return 0.0;  // in line with it: an extension, not a junction
        }
        return std::abs(Dot(direction, frame.xAxis)) * profile->b / 2.0 +
               std::abs(Dot(direction, frame.yAxis)) * profile->h / 2.0;
    };
    const Vec3 from = start + direction * cutBack(startOn);
    const Vec3 to = end - direction * cutBack(endOn);
    if (Dot(to - from, direction) < kMinLength) {
        return std::nullopt;
    }
    return BuildSteelMember(Profile(), from, to, roll_);
}

std::optional<SceneObject> SteelCommand::Complete(Vec3 point,
                                                  const std::optional<SteelData>& on) {
    if (mode_ == Mode::Column) {
        ++revision_;
        return BuildSteelMember(Profile(), point, point + Vec3{0.0, 0.0, height_}, roll_);
    }
    if (!start_) {
        start_ = point;
        startOn_ = on;
        ++revision_;
        return std::nullopt;
    }
    std::optional<SceneObject> beam = BuildBeam(*start_, startOn_, point, on);
    if (beam) {
        // Ready for the next beam.
        start_.reset();
        startOn_.reset();
        ++revision_;
    }
    return beam;
}

std::optional<SceneObject> SteelCommand::Click() {
    if (!active_ || PicksMember() || !cursor_) {
        return std::nullopt;
    }
    asking_ = Asking::Point;
    return Complete(*cursor_, cursorOn_);
}

bool SteelCommand::EnterPoint(const PointInput& input, std::optional<SceneObject>& made) {
    if (!active_ || PicksMember()) {
        return false;
    }
    Vec3 point;
    switch (input.kind) {
        case PointInput::Kind::Absolute:
            // Without a Z: on the floor for a column, at the elevation of
            // the beam otherwise.
            point = {input.x, input.y,
                     input.hasZ ? input.z
                                : (mode_ == Mode::Column ? 0.0
                                                         : (start_ ? start_->z : elevation_))};
            break;
        case PointInput::Kind::Relative:
            if (!start_) {
                return false;
            }
            point = *start_ + Vec3{input.x, input.y, input.z};
            break;
        case PointInput::Kind::Distance:
            // From the first point, towards the cursor.
            if (!start_ || !cursor_ || Length(*cursor_ - *start_) <= 0.0) {
                return false;
            }
            point = *start_ + Normalize(*cursor_ - *start_) * input.distance;
            break;
        default:
            return false;
    }
    const bool hadStart = static_cast<bool>(start_);
    made = Complete(point, std::nullopt);
    // A second point that makes no beam (too short) is refused.
    return made.has_value() || !hadStart;
}

std::vector<SceneObject> SteelCommand::OnMember(const Scene& scene, std::size_t object, Vec3 hit,
                                                std::wstring& message) const {
    std::vector<SceneObject> made;
    const SceneObject& picked = scene.Objects()[object];
    if (!picked.steel || picked.steel->kind != SteelData::Kind::Profile) {
        message = L"Ce n'est pas une barre acier. Cliquez une poutre ou un poteau :";
        return made;
    }
    const SteelData& member = *picked.steel;
    const double length = Length(member.end - member.start);
    const Vec3 axis = Normalize(member.end - member.start);
    const double along = std::clamp(Dot(hit - member.start, axis), 0.0, length);

    if (mode_ == Mode::Stiffener) {
        const double distance = std::clamp(SnapToStep(along), 0.0, length);
        made = BuildStiffeners(member, distance);
        message = made.empty()
                      ? L"Un " + member.profile +
                            L" ne re\u00E7oit pas de raidisseurs entre ses ailes."
                      : L"Raidisseurs ajout\u00E9s \u00E0 " + Whole(distance) +
                            L" mm du d\u00E9but de la barre " + member.profile + L".";
        return made;
    }

    // The end the click is nearest to.
    const bool atEnd = along > length / 2.0;
    SceneObject plate = BuildEndPlate(member, atEnd);
    // Not twice at the same place.
    for (const SceneObject& other : scene.Objects()) {
        if (other.steel && other.steel->kind == SteelData::Kind::Plate &&
            Length(other.steel->frame.origin - plate.steel->frame.origin) < 1.0 &&
            Dot(other.steel->frame.zAxis, plate.steel->frame.zAxis) > 0.99) {
            message = L"Cette extr\u00E9mit\u00E9 a d\u00E9j\u00E0 une platine.";
            return made;
        }
    }
    message = plate.steel->profile + L" ajout\u00E9e " +
              (atEnd ? L"\u00E0 la fin" : L"au d\u00E9but") + L" de la barre " + member.profile +
              L".";
    made.push_back(std::move(plate));
    return made;
}

std::optional<SceneObject> SteelCommand::Preview(COLORREF color) const {
    if (!active_ || PicksMember() || !cursor_) {
        return std::nullopt;
    }
    std::optional<SceneObject> preview;
    if (mode_ == Mode::Column) {
        preview = BuildSteelMember(Profile(), *cursor_, *cursor_ + Vec3{0.0, 0.0, height_}, roll_);
    } else if (start_) {
        preview = BuildBeam(*start_, startOn_, *cursor_, cursorOn_);
    }
    if (!preview) {
        // Nothing to show yet but where the point would go: a small marker,
        // which also tells when the point has snapped onto a member.
        SceneObject marker;
        Frame frame;
        frame.origin = *cursor_ - Vec3{0.0, 0.0, 30.0};
        marker.solids.push_back({frame, Cylinder{cursorOn_ ? 60.0 : 35.0, 60.0}});
        preview = std::move(marker);
    }
    preview->color = color;
    return preview;
}

std::wstring SteelCommand::Prompt() const {
    switch (mode_) {
        case Mode::Beam:
            if (asking_ == Asking::Elevation) {
                return L"STEELBEAM Indiquez le niveau <" + Whole(elevation_) + L"> :";
            }
            if (start_) {
                return L"STEELBEAM Indiquez le point final (Maj : vertical) ou [Rotation] :";
            }
            return std::wstring(L"STEELBEAM ") + Profile().name +
                   L"  Indiquez le premier point ou [niveau (E)/Rotation] <niveau " +
                   Whole(elevation_) + L"> :";
        case Mode::Column:
            if (asking_ == Asking::Height) {
                return L"STEELCOLUMN Indiquez la hauteur <" + Whole(height_) + L"> :";
            }
            return std::wstring(L"STEELCOLUMN ") + Profile().name +
                   L"  Indiquez le point de base ou [Hauteur/Rotation] <H " + Whole(height_) +
                   L"> :";
        case Mode::Plate:
            return L"STEELPLATE Cliquez une barre pr\u00E8s de l'extr\u00E9mit\u00E9 \u00E0 fermer "
                   L"par une platine :";
        default:
            return L"STEELSTIFFENER Cliquez une barre \u00E0 l'endroit des "
                   L"raidisseurs :";
    }
}
