#include "model/pipe_catalog.h"

const std::vector<PipeSize>& PipeSizes() {
    static const std::vector<PipeSize> sizes = {
        {L"DN 15", 21.3, 38.0},    {L"DN 20", 26.9, 38.0},    {L"DN 25", 33.7, 38.0},
        {L"DN 32", 42.4, 48.0},    {L"DN 40", 48.3, 57.0},    {L"DN 50", 60.3, 76.0},
        {L"DN 65", 76.1, 95.0},    {L"DN 80", 88.9, 114.0},   {L"DN 100", 114.3, 152.0},
        {L"DN 125", 139.7, 190.0}, {L"DN 150", 168.3, 229.0}, {L"DN 200", 219.1, 305.0},
        {L"DN 250", 273.0, 381.0}, {L"DN 300", 323.9, 457.0},
    };
    return sizes;
}

int DefaultPipeSize() {
    return 11;  // DN 200
}

PipeSpec ToSpec(const PipeSize& size) {
    return {size.outsideDiameter / 2.0, size.elbowRadius};
}
