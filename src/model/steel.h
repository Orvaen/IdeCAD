#pragma once

#include <string>
#include <vector>

#include "model/scene.h"

// Structural steel: the rolled profiles of the European tables (HEA, HEB,
// IPE, UPN) and the plates welded or bolted to them. Supports and frames are
// built from these, as with the Structure tab of Plant 3D.

// One profile of the catalogue. Dimensions in millimeters.
struct SteelProfile {
    const wchar_t* name;  // "HEB 200"
    wchar_t shape;        // 'H' (two flanges, web in the middle), 'U' (channel) or 'L' (angle)
    double h;             // height, along the web
    double b;             // width of the flanges
    double tw;            // thickness of the web
    double tf;            // thickness of the flanges
    double kgPerMeter;
};

const std::vector<SteelProfile>& SteelProfiles();
// Null when the catalogue has no profile of this name.
const SteelProfile* FindSteelProfile(const std::wstring& name);
// Position of the profile new members start with.
int DefaultSteelProfile();
// How many profiles the list of the ribbon shows per column: one family each.
inline constexpr int kSteelProfilesPerFamily = 24;

inline constexpr wchar_t kSteelMemberMaterial[] = L"S275";
inline constexpr wchar_t kSteelPlateMaterial[] = L"S355";
// The grades offered when placing steel; the second is the usual one.
struct SteelMaterial {
    const wchar_t* name;
    double density;  // kilograms per cubic meter
};
inline constexpr SteelMaterial kSteelMaterials[] = {
    {L"S235", 7850.0},     {L"S275", 7850.0},     {L"S355", 7850.0},    {L"S420", 7850.0},
    {L"S460", 7850.0},     {L"P265GH", 7850.0},   {L"304", 7900.0},     {L"304L", 7900.0},
    {L"316", 8000.0},      {L"316L", 8000.0},     {L"321", 7900.0},     {L"Duplex 2205", 7800.0},
    {L"Alu 5083", 2660.0}, {L"Alu 6061", 2700.0}, {L"Alu 6082", 2700.0}};
// The weight of the tables is for steel: other materials by their density.
double SteelDensity(const std::wstring& material);
inline constexpr int kDefaultSteelMaterial = 1;

// The frame of a member: its origin at "start", Z along the member, Y along
// the web (up, for a beam lying flat) and X across the flanges. "roll" turns
// the section around the member, in radians.
Frame MemberFrame(Vec3 start, Vec3 end, double roll);

// A beam, a column or a brace: the profile from "start" to "end", both on
// the line through the middle of its section.
SceneObject BuildSteelMember(const SteelProfile& profile, Vec3 start, Vec3 end, double roll);

// A plate lying on the XY plane of "frame", centered on its origin, its
// thickness rising along Z. Holes are given from the center.
SceneObject BuildSteelPlate(const Frame& frame, double width, double length, double thickness,
                            std::vector<SteelHole> holes);

// Makes the solids of a steel object again from its description: what a
// model file keeps of it is the description alone. Returns false when the
// profile is not in the catalogue.
bool RebuildSteel(SceneObject& object);

// The plate that closes one end of a member: a base plate with its four
// anchor holes under a column, an end plate to bolt on elsewhere.
SceneObject BuildEndPlate(const SteelData& member, bool atEnd);
// The two stiffeners welded between the flanges of an H profile, one on each
// side of the web, at "distance" from the start of the member. Empty for a
// profile that takes none.
std::vector<SceneObject> BuildStiffeners(const SteelData& member, double distance);

// "PL 15x350x350": how a plate is called in a list of material.
std::wstring PlateName(double thickness, double width, double length);
// Length to cut for a profile, longest side for a plate.
double SteelLength(const SteelData& steel);
double SteelWeight(const SteelData& steel);  // in kilograms

// One line of the list of material of a steel assembly.
struct SteelItem {
    int mark = 0;  // the number in the balloons of the drawings
    int quantity = 0;
    std::wstring profile;
    double length = 0.0;
    std::wstring material;
    double weight = 0.0;  // of all of them together
    bool plate = false;
};

// The list of material of all the steel of a model: identical parts share a
// line and a mark. Profiles come first, by size then length; plates follow.
struct SteelList {
    std::vector<SteelItem> items;
    std::vector<int> markOfObject;  // per object of the scene; 0 for what is not steel
    double totalWeight = 0.0;
};
SteelList BuildSteelList(const Scene& scene);
