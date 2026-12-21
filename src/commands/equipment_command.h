#pragma once

#include <optional>

#include "commands/cursor_math.h"
#include "model/equipment.h"

// The interactive placing of a piece of equipment: it follows the cursor on
// the ground (snapped to a 50 mm step) until a click sets it down.
class EquipmentCommand {
public:
    bool Active() const { return active_; }
    EquipmentKind Kind() const { return kind_; }
    void SetKind(EquipmentKind kind) {
        kind_ = kind;
        ++revision_;
    }

    // Changes every time what Preview() shows changes.
    unsigned long long Revision() const { return revision_; }

    void Start() {
        active_ = true;
        position_.reset();
        ++revision_;
    }
    void Cancel() {
        active_ = false;
        ++revision_;
    }

    // "ray" is the line of sight through the cursor.
    void MoveCursor(const Ray& ray) {
        if (const std::optional<Vec3> hit = OnLevel(ray, 0.0)) {
            const Vec3 position = {SnapToStep(hit->x), SnapToStep(hit->y), 0.0};
            if (!position_ || Length(*position_ - position) > 0.0) {
                position_ = position;
                ++revision_;
            }
        }
    }

    // Sets the position by its coordinates instead of the cursor.
    void SetPosition(Vec3 position) {
        position_ = position;
        ++revision_;
    }

    // Ends the command. Returns the equipment to add to the model, if the
    // cursor ever pointed at the ground.
    std::optional<SceneObject> Place() {
        active_ = false;
        ++revision_;
        return Build();
    }

    // What to display while placing; "color" replaces the equipment's own.
    std::optional<SceneObject> Preview(COLORREF color) const {
        std::optional<SceneObject> preview = active_ ? Build() : std::nullopt;
        if (preview) {
            preview->color = color;
        }
        return preview;
    }

private:
    std::optional<SceneObject> Build() const {
        if (!position_) {
            return std::nullopt;
        }
        return BuildEquipment(kind_, *position_);
    }

    bool active_ = false;
    unsigned long long revision_ = 0;
    EquipmentKind kind_ = EquipmentKind::Tank;
    std::optional<Vec3> position_;
};
