#include "model/equipment.h"

#include <cmath>
#include <initializer_list>

namespace {

const COLORREF kTankColor = RGB(0xB8, 0xB6, 0xC2);
const COLORREF kPumpColor = RGB(0x6E, 0x56, 0x9F);

const double kFlangeThickness = 30.0;
const double kFlangeOverhang = 1.5;  // flange radius / pipe radius

const Vec3 kUp = {0.0, 0.0, 1.0};
const Vec3 kAlongX = {1.0, 0.0, 0.0};

// Adds a nozzle to "object": a stub of pipe from "from" along "direction",
// ended by a flange. Pipes connect at the outer face of the flange.
void AddNozzle(SceneObject& object, Vec3 from, Vec3 direction, double radius, double length) {
    const Vec3 end = from + direction * length;
    object.solids.push_back({Frame::Along(from, direction), Cylinder{radius, length}});
    object.solids.push_back({Frame::Along(end - direction * kFlangeThickness, direction),
                             Cylinder{radius * kFlangeOverhang, kFlangeThickness}});
    object.nozzles.push_back({end, direction});
}

// Adds a dished head (half of a flattened sphere) closing a vertical shell
// at "rim". "rise" is +1 for a head on top, -1 for one underneath.
// The curve is made of a few conical bands.
void AddDishedHead(SceneObject& object, Vec3 rim, double radius, double depth, double rise) {
    const int bands = 8;
    const double quarterTurn = 1.5707963267948966;
    for (int i = 0; i < bands; ++i) {
        const double inner = quarterTurn * i / bands;
        const double outer = quarterTurn * (i + 1) / bands;
        const double innerRadius = radius * std::cos(inner);
        const double outerRadius = radius * std::cos(outer);
        const double innerOffset = depth * std::sin(inner);
        const double outerOffset = depth * std::sin(outer);
        // A cone always rises along Z: start from the lower of the two rings.
        if (rise > 0.0) {
            object.solids.push_back({Frame{rim + kUp * innerOffset},
                                     Cone{innerRadius, outerRadius, outerOffset - innerOffset}});
        } else {
            object.solids.push_back({Frame{rim - kUp * outerOffset},
                                     Cone{outerRadius, innerRadius, outerOffset - innerOffset}});
        }
    }
}

// A vertical tank on four legs, with dished heads and three nozzles.
SceneObject BuildTank(Vec3 base) {
    const double radius = 700.0;
    const double legHeight = 600.0;
    const double shellHeight = 2200.0;
    const double headDepth = 300.0;
    const double largeNozzle = 109.55;  // DN 200
    const double smallNozzle = 84.15;   // DN 150

    SceneObject tank;
    tank.color = kTankColor;

    const Vec3 shellBottom = base + kUp * legHeight;
    const Vec3 shellTop = shellBottom + kUp * shellHeight;
    tank.solids.push_back({Frame{shellBottom}, Cylinder{radius, shellHeight}});
    AddDishedHead(tank, shellTop, radius, headDepth, +1.0);
    AddDishedHead(tank, shellBottom, radius, headDepth, -1.0);

    // Legs under the shell, each on a small base plate.
    const double legOffset = radius * 0.62;
    for (const double x : {-legOffset, legOffset}) {
        for (const double y : {-legOffset, legOffset}) {
            const Vec3 foot = base + Vec3{x, y, 0.0};
            tank.solids.push_back({Frame{foot}, Cylinder{55.0, legHeight + 120.0}});
            tank.solids.push_back({Frame{foot + kUp * 10.0}, Box{220.0, 220.0, 20.0}});
        }
    }

    // The stubs start a little inside the shell so no gap shows on its curve.
    AddNozzle(tank, shellBottom + Vec3{radius - 50.0, 0.0, 900.0}, kAlongX, largeNozzle, 200.0);
    AddNozzle(tank, shellBottom + Vec3{-(radius - 50.0), 0.0, 400.0}, kAlongX * -1.0, largeNozzle,
              200.0);
    AddNozzle(tank, shellTop + kUp * (headDepth - 40.0), kUp, smallNozzle, 190.0);
    return tank;
}

// A horizontal centrifugal pump: casing, bearing housing and motor in line
// along X on a base plate. Suction at the end of the casing, discharge on top.
SceneObject BuildPump(Vec3 base) {
    const double shaftHeight = 450.0;
    const double suctionRadius = 109.55;   // DN 200
    const double dischargeRadius = 84.15;  // DN 150

    SceneObject pump;
    pump.color = kPumpColor;
    const Vec3 shaft = base + kUp * shaftHeight;  // on the axis, at the middle of the pump
    const auto along = [&](double x) { return shaft + kAlongX * x; };

    // Base plate and the supports standing on it.
    pump.solids.push_back({Frame{base + Vec3{250.0, 0.0, 40.0}}, Box{1900.0, 650.0, 80.0}});
    pump.solids.push_back({Frame{base + Vec3{-240.0, 0.0, 160.0}}, Box{200.0, 420.0, 160.0}});
    pump.solids.push_back({Frame{base + Vec3{70.0, 0.0, 200.0}}, Box{160.0, 300.0, 240.0}});
    pump.solids.push_back({Frame{base + Vec3{760.0, 0.0, 150.0}}, Box{520.0, 440.0, 140.0}});

    // From the suction side to the back of the motor.
    pump.solids.push_back({Frame::Along(along(-350.0), kAlongX), Cylinder{330.0, 220.0}});  // casing
    pump.solids.push_back({Frame::Along(along(-130.0), kAlongX), Cone{250.0, 130.0, 80.0}});
    pump.solids.push_back({Frame::Along(along(-50.0), kAlongX), Cylinder{130.0, 300.0}});   // bearings
    pump.solids.push_back({Frame::Along(along(250.0), kAlongX), Cylinder{95.0, 170.0}});    // coupling
    pump.solids.push_back({Frame::Along(along(420.0), kAlongX), Cylinder{250.0, 40.0}});
    pump.solids.push_back({Frame::Along(along(460.0), kAlongX), Cylinder{230.0, 600.0}});   // motor
    pump.solids.push_back({Frame::Along(along(1060.0), kAlongX), Cone{250.0, 200.0, 110.0}});
    // The motor's terminal box.
    pump.solids.push_back({Frame{along(700.0) + kUp * 260.0}, Box{220.0, 180.0, 110.0}});

    AddNozzle(pump, along(-350.0), kAlongX * -1.0, suctionRadius, 200.0);
    AddNozzle(pump, along(-240.0) + kUp * 250.0, kUp, dischargeRadius, 300.0);
    return pump;
}

// A horizontal vessel along X on two saddles, with dished heads, two
// nozzles on top and one at an end.
SceneObject BuildVessel(Vec3 base) {
    const double radius = 600.0;
    const double shellLength = 3000.0;
    const double axisHeight = 1150.0;
    const double headDepth = 280.0;
    const double largeNozzle = 109.55;  // DN 200
    const double smallNozzle = 84.15;   // DN 150

    SceneObject vessel;
    vessel.color = kTankColor;
    const Vec3 axis = base + kUp * axisHeight;
    const Vec3 left = axis - kAlongX * (shellLength / 2.0);
    const Vec3 right = axis + kAlongX * (shellLength / 2.0);
    vessel.solids.push_back({Frame::Along(left, kAlongX), Cylinder{radius, shellLength}});
    // The heads: a few conical bands, each end.
    const int bands = 8;
    const double quarterTurn = 1.5707963267948966;
    for (const double side : {-1.0, 1.0}) {
        const Vec3 rim = side < 0.0 ? left : right;
        const Vec3 out = kAlongX * side;
        for (int i = 0; i < bands; ++i) {
            const double inner = quarterTurn * i / bands, outer = quarterTurn * (i + 1) / bands;
            vessel.solids.push_back(
                {Frame::Along(rim + out * (headDepth * std::sin(inner)), out),
                 Cone{radius * std::cos(inner), radius * std::cos(outer),
                      headDepth * (std::sin(outer) - std::sin(inner))}});
        }
    }
    // The saddles: a web under the shell, on a base plate.
    const double saddleHeight = axisHeight - radius * 0.6;
    for (const double x : {-shellLength * 0.3, shellLength * 0.3}) {
        vessel.solids.push_back({Frame{base + Vec3{x, 0.0, saddleHeight / 2.0}},
                                 Box{180.0, radius * 1.5, saddleHeight}});
        vessel.solids.push_back({Frame{base + Vec3{x, 0.0, 12.0}}, Box{340.0, radius * 1.8, 24.0}});
    }
    AddNozzle(vessel, axis + Vec3{-shellLength * 0.25, 0.0, radius - 50.0}, kUp, largeNozzle, 250.0);
    AddNozzle(vessel, axis + Vec3{shellLength * 0.25, 0.0, radius - 50.0}, kUp, smallNozzle, 250.0);
    AddNozzle(vessel, right + kAlongX * (headDepth - 40.0), kAlongX, largeNozzle, 240.0);
    return vessel;
}

}  // namespace

SceneObject BuildEquipment(EquipmentKind kind, Vec3 base) {
    switch (kind) {
        case EquipmentKind::Pump:   return BuildPump(base);
        case EquipmentKind::Vessel: return BuildVessel(base);
        default:                    return BuildTank(base);
    }
}

const wchar_t* EquipmentName(EquipmentKind kind) {
    switch (kind) {
        case EquipmentKind::Pump:   return L"Pompe";
        case EquipmentKind::Vessel: return L"Ballon horizontal";
        default:                    return L"R\u00E9servoir";
    }
}
