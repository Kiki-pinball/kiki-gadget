#pragma once

#include <string>
#include <vector>

namespace kiki::game_library::playfield {

struct FirmwareDeviceRecord {
    std::wstring imageLabel;
    std::wstring name;
    int matrixGroup = -1;
    int index = -1;
    unsigned x = 0;
    unsigned y = 0;
};

std::vector<FirmwareDeviceRecord> firmwareLampRecords(const std::wstring &gamePath);

}  // namespace kiki::game_library::playfield
