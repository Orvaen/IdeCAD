#include "model/bill_of_material.h"

#include <cmath>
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

    std::vector<BomRow> rows;
    rows.push_back({L"Pipe", line.size, std::to_wstring(std::lround(pipeLength)) + L" mm"});
    for (const auto& [angle, count] : elbowsByAngle) {
        rows.push_back({L"Elbow " + std::to_wstring(angle) + L"\u00B0 LR", line.size,
                        std::to_wstring(count)});
    }
    const int flanges = (line.startConnected ? 1 : 0) + (line.endConnected ? 1 : 0);
    if (flanges > 0) {
        rows.push_back({L"Flange", line.size, std::to_wstring(flanges)});
    }
    return rows;
}
