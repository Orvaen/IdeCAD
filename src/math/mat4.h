#pragma once

#include <cmath>

#include "math/vec3.h"

// A 4x4 transform. Row-vector convention, as in Direct3D: a point is
// transformed with "point * matrix", so "a * b" applies a first, then b.
struct Mat4 {
    double m[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

    // Camera transform: moves the world so the eye sits at the origin,
    // looking down -Z (right-handed).
    static Mat4 LookAt(Vec3 eye, Vec3 target, Vec3 up) {
        const Vec3 back = Normalize(eye - target);
        const Vec3 right = Normalize(Cross(up, back));
        const Vec3 trueUp = Cross(back, right);
        Mat4 r;
        r.m[0][0] = right.x; r.m[0][1] = trueUp.x; r.m[0][2] = back.x;
        r.m[1][0] = right.y; r.m[1][1] = trueUp.y; r.m[1][2] = back.y;
        r.m[2][0] = right.z; r.m[2][1] = trueUp.z; r.m[2][2] = back.z;
        r.m[3][0] = -Dot(right, eye);
        r.m[3][1] = -Dot(trueUp, eye);
        r.m[3][2] = -Dot(back, eye);
        return r;
    }

    // Perspective projection (right-handed, depth from 0 to 1).
    // verticalFov is in radians; aspect is width / height.
    static Mat4 Perspective(double verticalFov, double aspect, double nearPlane, double farPlane) {
        const double yScale = 1.0 / std::tan(verticalFov / 2.0);
        Mat4 r;
        r.m[0][0] = yScale / aspect;
        r.m[1][1] = yScale;
        r.m[2][2] = farPlane / (nearPlane - farPlane);
        r.m[2][3] = -1.0;
        r.m[3][2] = nearPlane * farPlane / (nearPlane - farPlane);
        r.m[3][3] = 0.0;
        return r;
    }

    // Copies the 16 values, row by row, in the precision the GPU uses.
    void CopyTo(float out[16]) const {
        for (int row = 0; row < 4; ++row) {
            for (int column = 0; column < 4; ++column) {
                out[row * 4 + column] = static_cast<float>(m[row][column]);
            }
        }
    }
};

inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k) {
                sum += a.m[row][k] * b.m[k][column];
            }
            r.m[row][column] = sum;
        }
    }
    return r;
}
