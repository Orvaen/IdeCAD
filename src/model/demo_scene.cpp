#include "model/demo_scene.h"

#include <utility>

#include "model/equipment.h"
#include "model/pipe_catalog.h"
#include "model/pipe_route.h"

namespace {

const COLORREF kConcrete = RGB(0x4A, 0x48, 0x54);
const COLORREF kPipe = RGB(0xA3, 0x94, 0xD6);

}  // namespace

Scene BuildDemoScene() {
    Scene scene;

    // Concrete slab, 200 thick.
    const double slabTop = 200.0;
    scene.Add({{{Frame{{1400.0, 0.0, slabTop / 2.0}}, Box{6200.0, 2800.0, slabTop}}}, kConcrete});

    // A tank and a pump standing on the slab.
    SceneObject tank = BuildEquipment(EquipmentKind::Tank, {0.0, 0.0, slabTop});
    SceneObject pump = BuildEquipment(EquipmentKind::Pump, {3200.0, 0.0, slabTop});
    const Vec3 outlet = tank.nozzles[0].position;   // on the side of the tank
    const Vec3 suction = pump.nozzles[0].position;  // at the end of the pump casing
    scene.Add(std::move(tank));
    scene.Add(std::move(pump));

    // The line from the tank to the pump: along X, down to the level of the
    // pump, then along X again into its suction.
    const PipeSize& size = PipeSizes()[DefaultPipeSize()];
    const double dropX = 1900.0;
    scene.Add(MakePipeLine({outlet, {dropX, 0.0, outlet.z}, {dropX, 0.0, suction.z}, suction},
                           ToSpec(size), size.name, L"L-001", kPipe, scene));

    return scene;
}
