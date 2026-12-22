#include "model/bill_of_material.h"

#include <cmath>
#include <cwchar>
#include <map>

#include "model/pipe_route.h"

std::vector<BomRow> BillOfMaterial(const PipeData& line) {
    double pipeLength = 0.0;
    std::map<int, int> elbowsByAngle;  // angle in degrees -> how many
    for (const RoutePiece& piece : RoutePieces(line.points, line.spec)) {
        if (piece.elbow) {
            ++elbowsByAngle[static_cast<int>(std::lround(piece.angle * 180.0 / 3.14159265358979))];
        } else {
            pipeLength += piece.length;
        }
    }

    // The size without its "DN " prefix: the table has a DN column.
    std::wstring size = line.size;
    if (size.rfind(L"DN ", 0) == 0) {
        size.erase(0, 3);
    }

    // Pipe is ordered by the meter, rounded up to the next 0.1 m.
    wchar_t meters[32];
    swprintf(meters, 32, L"%.1fM", std::ceil(pipeLength / 100.0) / 10.0);

    std::vector<BomRow> rows;
    rows.push_back({L"TUBE", size, meters});
    for (const auto& [angle, count] : elbowsByAngle) {
        rows.push_back({L"COUDE " + std::to_wstring(angle) + L"\u00B0 LR (1.5D)", size,
                        std::to_wstring(count)});
    }
    const int flanges = (line.startConnected ? 1 : 0) + (line.endConnected ? 1 : 0);
    if (flanges > 0) {
        rows.push_back({L"BRIDE A SOUDER", size, std::to_wstring(flanges)});
    }
    // Valves, tees, reducers: counted by name, in the order they came.
    std::vector<std::pair<std::wstring, int>> fittings;
    for (const std::wstring& name : line.fittings) {
        bool known = false;
        for (auto& [seen, count] : fittings) {
            if (seen == name) {
                ++count;
                known = true;
            }
        }
        if (!known) {
            fittings.push_back({name, 1});
        }
    }
    for (const auto& [name, count] : fittings) {
        rows.push_back({name, size, std::to_wstring(count)});
    }
    return rows;
}
