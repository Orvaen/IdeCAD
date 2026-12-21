#pragma once

#include <cwchar>
#include <string>
#include <vector>

// What was typed on the command line in answer to "Specify a point", with
// AutoCAD's notations:
//   1250         a distance, in the direction of the cursor
//   100,200      a point, by its coordinates (X,Y or X,Y,Z)
//   @100,0,500   a point, by its offset from the previous point
// Decimals are written with a dot; the comma separates coordinates.
struct PointInput {
    enum class Kind { None, Distance, Absolute, Relative };
    Kind kind = Kind::None;
    double distance = 0.0;
    double x = 0.0, y = 0.0, z = 0.0;
    bool hasZ = false;
};

inline PointInput ParsePointInput(std::wstring text) {
    PointInput input;
    const bool relative = !text.empty() && text[0] == L'@';
    if (relative) {
        text.erase(0, 1);
    }

    // Split at the commas and read each part as a number.
    std::vector<double> numbers;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t comma = text.find(L',', start);
        if (comma == std::wstring::npos) {
            comma = text.size();
        }
        const std::wstring part = text.substr(start, comma - start);
        wchar_t* end = nullptr;
        const double value = std::wcstod(part.c_str(), &end);
        if (part.empty() || end != part.c_str() + part.size()) {
            return input;  // not a number: not a point
        }
        numbers.push_back(value);
        start = comma + 1;
    }

    if (numbers.size() == 1 && numbers[0] > 0.0) {
        input.kind = PointInput::Kind::Distance;
        input.distance = numbers[0];
    } else if (numbers.size() == 2 || numbers.size() == 3) {
        input.kind = relative ? PointInput::Kind::Relative : PointInput::Kind::Absolute;
        input.x = numbers[0];
        input.y = numbers[1];
        input.hasZ = numbers.size() == 3;
        input.z = input.hasZ ? numbers[2] : 0.0;
    }
    return input;
}
