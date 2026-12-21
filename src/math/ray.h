#pragma once

#include "math/vec3.h"

// A half-line in the model: what lies "behind" one pixel of the view.
struct Ray {
    Vec3 origin;
    Vec3 direction;  // not necessarily of length 1
};
