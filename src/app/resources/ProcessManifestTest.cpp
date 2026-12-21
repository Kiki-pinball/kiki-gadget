#include <windows.h>

#include <iostream>
#include <fstream>
#include <filesystem>
#include <string>

namespace {

bool expect(bool condition, const char *message) {
    if (!condition) std::cerr << "FAIL: " << message << '\n';
    return condition;
}

}  // namespace

int wmain(int argc, wchar_t **argv) {
    if (!expect(argc == 2, "test receives the Kiki executable path")) return 1;

    std::ifstream executable(std::filesystem::path(argv[1]), std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    executable.read(reinterpret_cast<char *>(&dos), sizeof(dos));
    if (!expect(executable.good() && dos.e_magic == IMAGE_DOS_SIGNATURE,
                "executable has a valid DOS header")) return 1;
    executable.seekg(dos.e_lfanew);
    IMAGE_NT_HEADERS64 pe{};
    executable.read(reinterpret_cast<char *>(&pe), sizeof(pe));
    if (!expect(executable.good() && pe.Signature == IMAGE_NT_SIGNATURE &&
                pe.OptionalHeader.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI,
                "Gadget is a GUI application and does not create a console")) return 1;

    HMODULE image = LoadLibraryExW(
        argv[1], nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!expect(image != nullptr, "built Kiki executable opens as a resource image"))
        return 1;

    HRSRC resource = FindResourceW(
        image, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(24));
    bool passed = expect(resource != nullptr,
                         "Kiki embeds the process activation manifest");
    if (resource) {
        HGLOBAL loaded = LoadResource(image, resource);
        const DWORD size = SizeofResource(image, resource);
        const char *bytes = static_cast<const char *>(LockResource(loaded));
        passed &= expect(loaded != nullptr && bytes != nullptr && size > 0,
                         "embedded process manifest is readable");
        if (bytes && size) {
            const std::string manifest(bytes, bytes + size);
            passed &= expect(
                manifest.find("Microsoft.Windows.Common-Controls") !=
                    std::string::npos,
                "manifest activates Microsoft.Windows.Common-Controls");
            passed &= expect(manifest.find("version=\"6.0.0.0\"") !=
                                 std::string::npos,
                             "manifest requires Common Controls v6");
        }
    }
    FreeLibrary(image);
    return passed ? 0 : 1;
}
