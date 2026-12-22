#include "model/steel.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <map>
#include <tuple>
#include <utility>

namespace {

const COLORREF kMemberColor = RGB(0x8F, 0xA6, 0xBE);
const COLORREF kPlateColor = RGB(0xC2, 0xB0, 0x8C);
const double kSteelDensity = 7.85e-6;  // kilograms per cubic millimeter

// The European tables (dimensions of HEA, HEB, HEM, IPE and UPE as in the
// table of profiles of FreeCAD; weights from the section and its fillets
// where the table of the maker was not at hand). The list of the ribbon
// shows them in columns of kSteelProfilesPerFamily.
const std::vector<SteelProfile> kProfiles = {
    {L"HEA 100", L'H', 96, 100, 5, 8, 16.7},
    {L"HEA 120", L'H', 114, 120, 5, 8, 19.9},
    {L"HEA 140", L'H', 133, 140, 5.5, 8.5, 24.7},
    {L"HEA 160", L'H', 152, 160, 6, 9, 30.4},
    {L"HEA 180", L'H', 171, 180, 6, 9.5, 35.5},
    {L"HEA 200", L'H', 190, 200, 6.5, 10, 42.3},
    {L"HEA 220", L'H', 210, 220, 7, 11, 50.5},
    {L"HEA 240", L'H', 230, 240, 7.5, 12, 60.3},
    {L"HEA 260", L'H', 250, 260, 7.5, 12.5, 68.2},
    {L"HEA 280", L'H', 270, 280, 8, 13, 76.4},
    {L"HEA 300", L'H', 290, 300, 8.5, 14, 88.3},
    {L"HEA 320", L'H', 310, 300, 9, 15.5, 97.6},
    {L"HEA 340", L'H', 330, 300, 9.5, 16.5, 104.8},
    {L"HEA 360", L'H', 350, 300, 10, 17.5, 112.1},
    {L"HEA 400", L'H', 390, 300, 11, 19, 124.8},
    {L"HEA 450", L'H', 440, 300, 11.5, 21, 139.8},
    {L"HEA 500", L'H', 490, 300, 12, 23, 155.1},
    {L"HEA 550", L'H', 540, 300, 12.5, 24, 166.2},
    {L"HEA 600", L'H', 590, 300, 13, 25, 177.8},
    {L"HEA 650", L'H', 640, 300, 13.5, 26, 190.8},
    {L"HEA 700", L'H', 690, 300, 14.5, 27, 205.6},
    {L"HEA 800", L'H', 790, 300, 15, 28, 224.4},
    {L"HEA 900", L'H', 890, 300, 16, 30, 251.6},
    {L"HEA 1000", L'H', 990, 300, 16.5, 31, 272.3},
    {L"HEB 100", L'H', 100, 100, 6, 10, 20.4},
    {L"HEB 120", L'H', 120, 120, 6.5, 11, 26.7},
    {L"HEB 140", L'H', 140, 140, 7, 12, 33.7},
    {L"HEB 160", L'H', 160, 160, 8, 13, 42.6},
    {L"HEB 180", L'H', 180, 180, 8.5, 14, 51.2},
    {L"HEB 200", L'H', 200, 200, 9, 15, 61.3},
    {L"HEB 220", L'H', 220, 220, 9.5, 16, 71.5},
    {L"HEB 240", L'H', 240, 240, 10, 17, 83.2},
    {L"HEB 260", L'H', 260, 260, 10, 17.5, 93},
    {L"HEB 280", L'H', 280, 280, 10.5, 18, 103},
    {L"HEB 300", L'H', 300, 300, 11, 19, 117},
    {L"HEB 320", L'H', 320, 300, 11.5, 20.5, 126.7},
    {L"HEB 340", L'H', 340, 300, 12, 21.5, 134.2},
    {L"HEB 360", L'H', 360, 300, 12.5, 22.5, 141.8},
    {L"HEB 400", L'H', 400, 300, 13.5, 24, 155.3},
    {L"HEB 450", L'H', 450, 300, 14, 26, 171.1},
    {L"HEB 500", L'H', 500, 300, 14.5, 28, 187.3},
    {L"HEB 550", L'H', 550, 300, 15, 29, 199.4},
    {L"HEB 600", L'H', 600, 300, 15.5, 30, 211.9},
    {L"HEB 650", L'H', 650, 300, 16, 31, 225.9},
    {L"HEB 700", L'H', 700, 300, 17, 32, 241.7},
    {L"HEB 800", L'H', 800, 300, 17.5, 33, 262.3},
    {L"HEB 900", L'H', 900, 300, 18.5, 35, 291.5},
    {L"HEB 1000", L'H', 1000, 300, 19, 36, 314},
    {L"HEM 100", L'H', 120, 106, 12, 20, 41.8},
    {L"HEM 120", L'H', 140, 126, 12.5, 21, 52.1},
    {L"HEM 140", L'H', 160, 146, 13, 22, 63.2},
    {L"HEM 160", L'H', 180, 166, 14, 23, 76.2},
    {L"HEM 180", L'H', 200, 186, 14.5, 24, 88.9},
    {L"HEM 200", L'H', 220, 206, 15, 25, 103.1},
    {L"HEM 220", L'H', 240, 226, 15.5, 26, 117.3},
    {L"HEM 240", L'H', 270, 248, 18, 32, 155.9},
    {L"HEM 260", L'H', 290, 268, 18, 32.5, 172.4},
    {L"HEM 280", L'H', 310, 288, 18.5, 33, 188.5},
    {L"HEM 300", L'H', 340, 310, 21, 39, 236.9},
    {L"HEM 320", L'H', 359, 309, 21, 40, 245},
    {L"HEM 340", L'H', 377, 309, 21, 40, 247.9},
    {L"HEM 360", L'H', 395, 308, 21, 40, 250.3},
    {L"HEM 400", L'H', 432, 307, 21, 40, 255.7},
    {L"HEM 450", L'H', 478, 307, 21, 40, 263.3},
    {L"HEM 500", L'H', 524, 306, 21, 40, 270.3},
    {L"HEM 550", L'H', 572, 306, 21, 40, 278.2},
    {L"HEM 600", L'H', 620, 305, 21, 40, 285.5},
    {L"HEM 650", L'H', 668, 305, 21, 40, 294.5},
    {L"HEM 700", L'H', 716, 304, 21, 40, 301.8},
    {L"HEM 800", L'H', 814, 303, 21, 40, 317.3},
    {L"HEM 900", L'H', 910, 302, 21, 40, 332.5},
    {L"HEM 1000", L'H', 1008, 302, 21, 40, 348.7},
    {L"IPE 80", L'H', 80, 46, 3.8, 5.2, 6},
    {L"IPE 100", L'H', 100, 55, 4.1, 5.7, 8.1},
    {L"IPE 120", L'H', 120, 64, 4.4, 6.3, 10.4},
    {L"IPE 140", L'H', 140, 73, 4.7, 6.9, 12.9},
    {L"IPE 160", L'H', 160, 82, 5, 7.4, 15.8},
    {L"IPE 180", L'H', 180, 91, 5.3, 8, 18.8},
    {L"IPE 200", L'H', 200, 100, 5.6, 8.5, 22.4},
    {L"IPE 220", L'H', 220, 110, 5.9, 9.2, 26.2},
    {L"IPE 240", L'H', 240, 120, 6.2, 9.8, 30.7},
    {L"IPE 270", L'H', 270, 135, 6.6, 10.2, 36.1},
    {L"IPE 300", L'H', 300, 150, 7.1, 10.7, 42.2},
    {L"IPE 330", L'H', 330, 160, 7.5, 11.5, 49.1},
    {L"IPE 360", L'H', 360, 170, 8, 12.7, 57.1},
    {L"IPE 400", L'H', 400, 180, 8.6, 13.5, 66.3},
    {L"IPE 450", L'H', 450, 190, 9.4, 14.6, 77.6},
    {L"IPE 500", L'H', 500, 200, 10.2, 16, 90.7},
    {L"IPE 550", L'H', 550, 210, 11.1, 17.2, 105.5},
    {L"IPE 600", L'H', 600, 220, 12, 19, 122.4},
    {L"L 50x5", L'L', 50, 50, 5, 5, 3.77},
    {L"L 60x6", L'L', 60, 60, 6, 6, 5.42},
    {L"L 70x7", L'L', 70, 70, 7, 7, 7.38},
    {L"L 80x8", L'L', 80, 80, 8, 8, 9.63},
    {L"L 100x10", L'L', 100, 100, 10, 10, 15},
    {L"L 120x12", L'L', 120, 120, 12, 12, 21.6},
    {L"UPN 50", L'U', 50, 38, 5, 7, 5.59},
    {L"UPN 65", L'U', 65, 42, 5.5, 7.5, 7.09},
    {L"UPN 80", L'U', 80, 45, 6, 8, 8.64},
    {L"UPN 100", L'U', 100, 50, 6, 8.5, 10.6},
    {L"UPN 120", L'U', 120, 55, 7, 9, 13.4},
    {L"UPN 140", L'U', 140, 60, 7, 10, 16},
    {L"UPN 160", L'U', 160, 65, 7.5, 10.5, 18.8},
    {L"UPN 180", L'U', 180, 70, 8, 11, 22},
    {L"UPN 200", L'U', 200, 75, 8.5, 11.5, 25.3},
    {L"UPN 220", L'U', 220, 80, 9, 12.5, 29.4},
    {L"UPN 240", L'U', 240, 85, 9.5, 13, 33.2},
    {L"UPN 260", L'U', 260, 90, 10, 14, 37.9},
    {L"UPN 280", L'U', 280, 95, 10, 15, 41.8},
    {L"UPN 300", L'U', 300, 100, 10, 16, 46.2},
    {L"UPE 80", L'U', 80, 50, 4, 7, 7.9},
    {L"UPE 100", L'U', 100, 55, 4.5, 7.5, 9.8},
    {L"UPE 120", L'U', 120, 60, 5, 8, 12.1},
    {L"UPE 140", L'U', 140, 65, 5, 9, 14.5},
    {L"UPE 160", L'U', 160, 70, 5.5, 9.5, 17},
    {L"UPE 180", L'U', 180, 75, 5.5, 10.5, 19.7},
    {L"UPE 200", L'U', 200, 80, 6, 11, 22.7},
    {L"UPE 220", L'U', 220, 85, 6.5, 12, 26.6},
    {L"UPE 240", L'U', 240, 90, 7, 12.5, 30},
    {L"UPE 270", L'U', 270, 95, 7.5, 13.5, 35.2},
    {L"UPE 300", L'U', 300, 100, 9.5, 15, 44.4},
    {L"UPE 330", L'U', 330, 105, 11, 16, 53.2},
    {L"UPE 360", L'U', 360, 110, 12, 17, 61.2},
    {L"UPE 400", L'U', 400, 115, 13.5, 18, 72.2},
};

// The section of a profile, turning counter-clockwise, centered on the
// middle of its height and width.
std::vector<std::pair<double, double>> Outline(const SteelProfile& p) {
    const double x = p.b / 2.0, y = p.h / 2.0, w = p.tw / 2.0, in = p.h / 2.0 - p.tf;
    if (p.shape == L'L') {
        // An angle: one leg lying, the other standing on its left.
        return {{-x, -y}, {x, -y}, {x, -y + p.tf}, {-x + p.tw, -y + p.tf}, {-x + p.tw, y}, {-x, y}};
    }
    if (p.shape == L'U') {
        const double web = -x + p.tw;  // the web is on the left
        return {{-x, -y}, {x, -y}, {x, -in}, {web, -in}, {web, in}, {x, in}, {x, y}, {-x, y}};
    }
    return {{-x, -y}, {x, -y},  {x, -in},  {w, -in}, {w, in},   {x, in},
            {x, y},   {-x, y},  {-x, in},  {-w, in}, {-w, -in}, {-x, -in}};
}

std::wstring Number(double value) {
    wchar_t text[32];
    // Whole numbers without decimals, the others with one.
    if (std::abs(value - std::round(value)) < 0.05) {
        swprintf(text, 32, L"%ld", std::lround(value));
    } else {
        swprintf(text, 32, L"%.1f", value);
    }
    return text;
}

}  // namespace

const std::vector<SteelProfile>& SteelProfiles() {
    return kProfiles;
}

double SteelDensity(const std::wstring& material) {
    for (const SteelMaterial& known : kSteelMaterials) {
        if (material == known.name) {
            return known.density;
        }
    }
    return 7850.0;
}

const SteelProfile* FindSteelProfile(const std::wstring& name) {
    for (const SteelProfile& profile : kProfiles) {
        if (name == profile.name) {
            return &profile;
        }
    }
    return nullptr;
}

int DefaultSteelProfile() {
    for (int i = 0; i < static_cast<int>(kProfiles.size()); ++i) {
        if (std::wstring(kProfiles[i].name) == L"HEB 200") {
            return i;
        }
    }
    return 0;
}

Frame MemberFrame(Vec3 start, Vec3 end, double roll) {
    Frame frame;
    frame.origin = start;
    frame.zAxis = Normalize(end - start);
    Vec3 across, web;
    if (std::abs(frame.zAxis.z) < 0.99) {
        // The web stands as upright as the slope of the member allows.
        web = Normalize(Vec3{0.0, 0.0, 1.0} - frame.zAxis * frame.zAxis.z);
        across = Cross(web, frame.zAxis);
    } else {
        // A column: nothing is "up" across it; the flanges face east and west.
        across = Normalize(Vec3{1.0, 0.0, 0.0} - frame.zAxis * frame.zAxis.x);
        web = Cross(frame.zAxis, across);
    }
    const double c = std::cos(roll), s = std::sin(roll);
    frame.xAxis = across * c + web * s;
    frame.yAxis = web * c - across * s;
    return frame;
}

SceneObject BuildSteelMember(const SteelProfile& profile, Vec3 start, Vec3 end, double roll) {
    SceneObject object;
    object.color = kMemberColor;
    SteelData steel;
    steel.kind = SteelData::Kind::Profile;
    steel.profile = profile.name;
    steel.material = kSteelMemberMaterial;
    steel.start = start;
    steel.end = end;
    steel.roll = roll;
    object.steel = std::move(steel);
    RebuildSteel(object);
    return object;
}

SceneObject BuildSteelPlate(const Frame& frame, double width, double length, double thickness,
                            std::vector<SteelHole> holes) {
    SceneObject object;
    object.color = kPlateColor;
    SteelData steel;
    steel.kind = SteelData::Kind::Plate;
    steel.profile = PlateName(thickness, width, length);
    steel.material = kSteelPlateMaterial;
    steel.frame = frame;
    steel.width = width;
    steel.length = length;
    steel.thickness = thickness;
    steel.holes = std::move(holes);
    object.steel = std::move(steel);
    RebuildSteel(object);
    return object;
}

bool RebuildSteel(SceneObject& object) {
    if (!object.steel) {
        return true;
    }
    const SteelData& steel = *object.steel;
    object.solids.clear();
    if (steel.kind == SteelData::Kind::Profile) {
        const SteelProfile* profile = FindSteelProfile(steel.profile);
        if (!profile || Length(steel.end - steel.start) <= 0.0) {
            return false;
        }
        object.solids.push_back({MemberFrame(steel.start, steel.end, steel.roll),
                                 Prism{Outline(*profile), Length(steel.end - steel.start)}});
        return true;
    }
    const double x = steel.width / 2.0, y = steel.length / 2.0;
    object.solids.push_back(
        {steel.frame, Prism{{{-x, -y}, {x, -y}, {x, y}, {-x, y}}, steel.thickness}});
    // A bolt in each hole: its shank through the plate and what it holds, its
    // head on the free face.
    for (const SteelHole& hole : steel.holes) {
        const double radius = hole.diameter / 2.0 - 1.0;
        Frame shank = steel.frame;
        shank.origin = steel.frame.Point(hole.x, hole.y, -hole.diameter);
        object.solids.push_back({shank, Cylinder{radius, steel.thickness + hole.diameter}});
        Frame head = steel.frame;
        head.origin = steel.frame.Point(hole.x, hole.y, steel.thickness);
        object.solids.push_back({head, Cylinder{radius * 1.6, hole.diameter * 0.6}});
    }
    return true;
}

SceneObject BuildEndPlate(const SteelData& member, bool atEnd) {
    const SteelProfile* profile = FindSteelProfile(member.profile);
    const Frame along = MemberFrame(member.start, member.end, member.roll);
    // The plate lies against the end, its thickness going away from the member.
    Frame frame;
    frame.origin = atEnd ? member.end : member.start;
    frame.xAxis = along.xAxis;
    frame.yAxis = atEnd ? along.yAxis : along.yAxis * -1.0;
    frame.zAxis = atEnd ? along.zAxis : along.zAxis * -1.0;

    const double h = profile ? profile->h : 200.0;
    const double b = profile ? profile->b : 200.0;
    const bool vertical = std::abs(along.zAxis.z) > 0.99;
    const bool foot = vertical && (atEnd ? member.end.z < member.start.z
                                         : member.start.z < member.end.z);
    if (foot) {
        // Under a column: a square that leaves room for an anchor at each corner.
        const double side = std::max(h, b) + 130.0;
        const double hole = side / 2.0 - 35.0;
        return BuildSteelPlate(frame, side, side, 15.0,
                               {{-hole, -hole, 22.0}, {hole, -hole, 22.0},
                                {hole, hole, 22.0},   {-hole, hole, 22.0}});
    }
    // Elsewhere: taller than the profile, to take two rows of bolts above
    // and below its flanges.
    const double width = b + 20.0;
    const double length = h + 120.0;
    const double thickness = h >= 200.0 ? 15.0 : 10.0;
    const double holeX = std::max(width / 2.0 - 35.0, 30.0);
    const double holeY = length / 2.0 - 30.0;
    return BuildSteelPlate(frame, width, length, thickness,
                           {{-holeX, -holeY, 18.0}, {holeX, -holeY, 18.0},
                            {holeX, holeY, 18.0},   {-holeX, holeY, 18.0}});
}

std::vector<SceneObject> BuildStiffeners(const SteelData& member, double distance) {
    const SteelProfile* profile = FindSteelProfile(member.profile);
    std::vector<SceneObject> stiffeners;
    if (!profile || profile->shape != L'H') {
        return stiffeners;
    }
    const double thickness = 10.0;
    const double width = (profile->b - profile->tw) / 2.0;  // from the web to the edge
    const double length = profile->h - 2.0 * profile->tf;   // between the flanges
    const Frame along = MemberFrame(member.start, member.end, member.roll);
    for (const double side : {-1.0, 1.0}) {
        Frame frame = along;  // across the member: its thickness along the axis
        frame.origin = along.Point(side * (profile->tw / 2.0 + width / 2.0), 0.0,
                                   distance - thickness / 2.0);
        stiffeners.push_back(BuildSteelPlate(frame, width, length, thickness, {}));
    }
    return stiffeners;
}

std::wstring PlateName(double thickness, double width, double length) {
    // The longest side first, as in a list of material.
    return L"PL " + Number(thickness) + L"x" + Number(std::max(width, length)) + L"x" +
           Number(std::min(width, length));
}

double SteelLength(const SteelData& steel) {
    return steel.kind == SteelData::Kind::Profile ? Length(steel.end - steel.start)
                                                  : std::max(steel.width, steel.length);
}

double SteelWeight(const SteelData& steel) {
    if (steel.kind == SteelData::Kind::Profile) {
        const SteelProfile* profile = FindSteelProfile(steel.profile);
        return profile ? profile->kgPerMeter * SteelLength(steel) / 1000.0 *
                             SteelDensity(steel.material) / 7850.0
                       : 0.0;
    }
    // The holes are not taken off: plates are bought and weighed whole.
    return steel.width * steel.length * steel.thickness * kSteelDensity *
           SteelDensity(steel.material) / 7850.0;
}

SteelList BuildSteelList(const Scene& scene) {
    const auto& objects = scene.Objects();
    // What makes two parts the same one: kind, name, length to the tenth of
    // a millimeter, material and number of holes.
    using Key = std::tuple<int, int, std::wstring, long long, std::wstring, std::size_t>;
    std::map<Key, std::vector<std::size_t>> groups;
    for (std::size_t index = 0; index < objects.size(); ++index) {
        if (!objects[index].steel) {
            continue;
        }
        const SteelData& steel = *objects[index].steel;
        const bool plate = steel.kind == SteelData::Kind::Plate;
        // Profiles in the order of the catalogue, the longest first.
        int rank = 0;
        if (!plate) {
            const SteelProfile* profile = FindSteelProfile(steel.profile);
            rank = profile ? static_cast<int>(profile - SteelProfiles().data()) : 0;
        }
        groups[{plate ? 1 : 0, rank, steel.profile, -std::llround(SteelLength(steel) * 10.0),
                steel.material, steel.holes.size()}]
            .push_back(index);
    }

    SteelList list;
    list.markOfObject.assign(objects.size(), 0);
    for (const auto& [key, members] : groups) {
        const SteelData& first = *objects[members.front()].steel;
        SteelItem item;
        item.mark = static_cast<int>(list.items.size()) + 1;
        item.quantity = static_cast<int>(members.size());
        item.profile = first.profile;
        item.length = SteelLength(first);
        item.material = first.material;
        item.plate = first.kind == SteelData::Kind::Plate;
        for (const std::size_t index : members) {
            item.weight += SteelWeight(*objects[index].steel);
            list.markOfObject[index] = item.mark;
        }
        list.totalWeight += item.weight;
        list.items.push_back(std::move(item));
    }
    return list;
}
