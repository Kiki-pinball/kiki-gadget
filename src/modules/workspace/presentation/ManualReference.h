#pragma once

#include <string>
#include <string_view>

namespace kiki::native::manual_reference {

// The tables in Section 3 of a Stern service manual, in the manual's order.
// Gadget names its device views after them so a tinkerer reads the same
// words on screen and on the printed page: 3.2 Driver Reference, 3.3 Switch
// Reference, 3.4 Light Reference and, on games with motor mechanisms,
// 3.5 Motor Reference.
enum class Table { Driver, Switch, Light, Motor };

// The exact heading Stern prints, e.g. L"Light Reference".
std::wstring_view title(Table table);

// The device families the runtime reports on its device bus.
enum class Family { Driver, Servo, Lamp, Switch };

// Which manual table a reported device row is printed in. Kiki profiles do
// not record the source table, so this is derived the way Kiki's own
// profile guide describes it:
//  - anything on an MTR wire (a node board motor block, "10-MTR-A") is a
//    Motor Reference row even when the runtime reports it on the servo bus;
//  - a lamp-line driven mechanism (lamp kind MOTOR_DRIVE, Deadpool's Disco
//    Ball Motor at 9-LP-27) is a Motor Reference row;
//  - every other lamp is a Light Reference row, every switch a Switch
//    Reference row, and every other driver or servo (including a topper
//    servo on a DR wire) a Driver Reference row.
Table tableFor(Family family, std::wstring_view kind, std::wstring_view address);

}  // namespace kiki::native::manual_reference
