#include "ManualReference.h"

#include <algorithm>
#include <cwctype>

namespace kiki::native::manual_reference {
namespace {

std::wstring upper(std::wstring_view value) {
    std::wstring result(value);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](wchar_t character) { return std::towupper(character); });
    return result;
}

bool onMotorWire(std::wstring_view address) {
    return upper(address).find(L"-MTR-") != std::wstring::npos;
}

bool lampDrivenMotor(std::wstring_view kind) {
    return upper(kind) == L"MOTOR_DRIVE";
}

}  // namespace

std::wstring_view title(Table table) {
    switch (table) {
        case Table::Driver: return L"Driver Reference";
        case Table::Switch: return L"Switch Reference";
        case Table::Light: return L"Light Reference";
        case Table::Motor: return L"Motor Reference";
    }
    return L"Reference";
}

Table tableFor(Family family, std::wstring_view kind,
               std::wstring_view address) {
    if (family == Family::Switch) return Table::Switch;
    if (onMotorWire(address) || lampDrivenMotor(kind) || (family == Family::Servo &&
        upper(address).find(L"-LP-") != std::wstring::npos)) return Table::Motor;
    if (family == Family::Lamp) return Table::Light;
    return Table::Driver;
}

}  // namespace kiki::native::manual_reference
