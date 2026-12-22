#pragma once

#include "math/vec3.h"
#include "model/scene.h"

// The kinds of equipment that can be placed in the model.
enum class EquipmentKind { Tank, Pump, Vessel };

// Builds a piece of equipment standing on "base" (the point of the floor
// under its center), with the nozzles pipes connect to.
// Dimensions are fixed for now; they will come from a catalogue.
SceneObject BuildEquipment(EquipmentKind kind, Vec3 base);

const wchar_t* EquipmentName(EquipmentKind kind);
