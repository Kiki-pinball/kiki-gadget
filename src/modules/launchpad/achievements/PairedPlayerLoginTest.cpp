#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "PairedPlayerLogin.h"
#include "modules/game_library/workbench/VpxPairing.h"
#include "modules/launchpad/controls/VpxPlayerKeys.h"
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;
using kiki::native::achievements::enableLoginAfterPairing;

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #condition); return 1; \
} } while (false)

int main() {
    const auto root = fs::temp_directory_path() /
        ("kiki-pair-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
    CHECK(fs::create_directory(root));
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
    } cleanup{root};
    const auto ini = root / "10.9" / "VPinballX.ini";
    const auto read = [&] {
        std::ifstream input(ini, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(input), {});
    };
    kiki_host_ic_pair_state reply{};
    const auto apply = [&](uint32_t action, uint32_t state) {
        reply.state = state;
        reply.message[0] = 0;
        enableLoginAfterPairing(action, reply, ini.wstring());
    };
    apply(KIKI_IC_BEGIN, KIKI_IC_CODE);
    apply(KIKI_IC_CHECK, KIKI_IC_PENDING);
    apply(KIKI_IC_ACCEPT, 0);
    apply(KIKI_IC_CANCEL, KIKI_IC_CLOSED);
    apply(KIKI_IC_CHECK, KIKI_IC_CLOSED);
    apply(KIKI_IC_PROFILE, KIKI_IC_LINKED);
    CHECK(!fs::exists(ini));

    apply(KIKI_IC_CHECK, KIKI_IC_LINKED);
    CHECK(read() == "[Plugin.Kiki]\r\nIcOnline = 1\r\n");
    const std::string prefix = "\xEF\xBB\xBF[Plugin.Kiki]\n; keep this\nEnable = 1\n";
    const std::string suffix = "IcPairedLoginKey = 0\n[Other]\nIcOnline = 0\n";
    const auto disabled = prefix + "IcOnline = 0\n" + suffix;
    std::ofstream(ini, std::ios::binary) << disabled;
    apply(KIKI_IC_PROFILE, KIKI_IC_LINKED);
    CHECK(read() == disabled);
    apply(KIKI_IC_ACCEPT, KIKI_IC_LINKED);
    CHECK(read() == prefix + "IcOnline = 1\n" + suffix);
#ifdef KIKI_IC_CONNECT
    std::ofstream(ini, std::ios::binary) << "[Plugin.Kiki]\nIcOnline = \n";
    apply(KIKI_IC_CONNECT, KIKI_IC_LINKED);
    CHECK(read() == "[Plugin.Kiki]\nIcOnline = 1\n");
#endif
    const std::string unsupported("A\0B\0", 4);
    std::ofstream(ini, std::ios::binary) << unsupported;
    apply(KIKI_IC_CHECK, KIKI_IC_LINKED);
    CHECK(reply.state == KIKI_IC_LINKED && reply.message[0] && read() == unsupported);

    namespace wb = kiki::native::workbench;
    using Update = wb::PairingUpdate;
    const auto config = (root / "Gadget.ini").wstring();
    bool enabled = false;
    CHECK(wb::applyVpxPairing(config, enabled, 0) == Update::Unchanged && !fs::exists(config));
    CHECK(WritePrivateProfileStringW(L"workbench", L"topper_enabled", L"1", config.c_str()));
    CHECK(wb::applyVpxPairing(config, enabled, 123) == Update::Enabled && enabled);
    CHECK(GetPrivateProfileIntW(L"workbench", L"insider_connected_enabled", 0, config.c_str()) == 1);
    CHECK(GetPrivateProfileIntW(L"workbench", L"topper_enabled", 0, config.c_str()) == 1);
    // A re-pair while enabled is acknowledged too. A subsequent opt-out wins.
    CHECK(wb::applyVpxPairing(config, enabled, 456) == Update::Enabled);
    CHECK(WritePrivateProfileStringW(L"workbench", L"insider_connected_enabled", L"0", config.c_str()));
    enabled = false;
    CHECK(wb::applyVpxPairing(config, enabled, 456) == Update::Unchanged && !enabled);
    CHECK(GetPrivateProfileIntW(L"workbench", L"insider_connected_enabled", 1, config.c_str()) == 0);
    CHECK(wb::applyVpxPairing(root.wstring(), enabled, 789) == Update::Failed && !enabled);
    CHECK(wb::applyVpxPairing(config, enabled, 789) == Update::Enabled && enabled);
    enabled = false;
    CHECK(wb::applyVpxPairing((root / "Second.ini").wstring(), enabled, 789) == Update::Enabled && enabled);
    namespace keys = kiki::native::bindings::vpx;
    const auto shared = root / "10.9" / "kiki" / "player-keys.ini";
    CHECK(!keys::read(shared, 0));
    CHECK(keys::scancode(VK_F8) == 65 && keys::virtualKey(65) == VK_F8);
    CHECK(keys::scancode('6') == 35 && keys::virtualKey(35) == '6');
    CHECK(keys::scancode(VK_RSHIFT) == 229 && keys::virtualKey(229) == VK_RSHIFT);
    CHECK(keys::write(shared, 0, {65, 1, 33, L"ic", L"alex"}).empty());
    CHECK(keys::read(shared, 0)->text() == L"65 1 33 ic alex");
    CHECK(!keys::write(shared, 1, {65, 1, 0, L"local", L"sam"}).empty());
    CHECK(!keys::write(shared, 1, {0, 0, 33, L"local", L"sam"}).empty());
    CHECK(keys::write(shared, 1, {65, 0, 0, L"local", L"sam"}).empty());
    CHECK(!keys::write(shared, 2, {65, 0, 0, L"ic", L"bad\nid"}).empty());
    std::ofstream(shared.parent_path() / "player-keys.txt", std::ios::binary) << "KikiPlayerKeys1\n3 5 local old\n";
    CHECK(WritePrivateProfileStringW(L"IC", L"VpxPairing", L"1234", shared.c_str()));
    CHECK(keys::write(shared, 0, {}).empty());
    CHECK(wb::latestVpxPairing(shared.wstring()) == 1234);
    CHECK(!keys::read(shared, 0)->assigned() && keys::read(shared, 1)->uuid == L"sam");
    CHECK(keys::read(shared, 2)->uuid == L"old");
    CHECK(keys::write(shared, 2, {}).empty() && !keys::read(shared, 2)->assigned());
    return 0;
}
