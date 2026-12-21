#pragma once

// Dimensions of a pipe line, in millimeters.
struct PipeSpec {
    double radius = 110.0;       // outside radius (about DN 200)
    double elbowRadius = 305.0;  // bend radius of the elbows, at the centerline
};
