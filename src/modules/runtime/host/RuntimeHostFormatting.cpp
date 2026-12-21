#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"

#include "../loading/RuntimeInstallation.h"

#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>

namespace kiki::native::detail {

std::wstring driverKind(std::uint32_t kind) {
    switch (kind) {
        case KIKI_MACHINE_DRIVER_COIL: return L"COIL";
        case KIKI_MACHINE_DRIVER_MOTOR: return L"MOTOR";
        case KIKI_MACHINE_DRIVER_SERVO: return L"SERVO";
        case KIKI_MACHINE_DRIVER_MAGNET: return L"MAGNET";
        case KIKI_MACHINE_DRIVER_DIGITAL: return L"DIGITAL";
        default: return L"UNKNOWN";
    }
}

std::wstring lampKind(std::uint32_t kind) {
    switch (kind) {
        case KIKI_MACHINE_LAMP_GI: return L"GI";
        case KIKI_MACHINE_LAMP_FEATURE: return L"FEATURE";
        case KIKI_MACHINE_LAMP_RGB_R: return L"RGB_R";
        case KIKI_MACHINE_LAMP_RGB_G: return L"RGB_G";
        case KIKI_MACHINE_LAMP_RGB_B: return L"RGB_B";
        case KIKI_MACHINE_LAMP_FLASHER: return L"FLASHER";
        case KIKI_MACHINE_LAMP_DIGITAL: return L"DIGITAL";
        case 7: return L"MOTOR_DRIVE";
        default: return L"LAMP";
    }
}

std::wstring guestThreadState(std::uint32_t state) {
    switch (state) {
        case KIKI_THREAD_RUNNABLE: return L"Runnable";
        case KIKI_THREAD_WAITING: return L"Waiting";
        case KIKI_THREAD_DONE: return L"Done";
        default: return L"Unknown";
    }
}

std::wstring guestThreadWaitReason(std::uint32_t reason) {
    switch (reason) {
        case KIKI_THREAD_WAIT_NONE: return L"";
        case KIKI_THREAD_WAIT_BQL: return L"Runtime lock";
        case KIKI_THREAD_WAIT_UART: return L"UART";
        case KIKI_THREAD_WAIT_EVENTFD: return L"Event";
        case KIKI_THREAD_WAIT_NANOSLEEP: return L"Sleep";
        case KIKI_THREAD_WAIT_POLL: return L"Poll";
        case KIKI_THREAD_WAIT_TIMER_SIGNAL: return L"Timer";
        case KIKI_THREAD_WAIT_FUTEX: return L"Futex";
        default: return L"Other";
    }
}

}  // namespace kiki::native::detail
