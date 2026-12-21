#include "platform/windows/PortableEnvironment.h"
#include "TableGuidanceStorage.h"
#include <filesystem>
#include <fstream>

namespace kiki::native::workshop_storage {
namespace {
bool writeAtomic(const std::wstring &path, const std::string &text, std::wstring *error) {
    const auto target = extendedLengthPath(path);
    const auto temporary = target + L".tmp-" + std::to_wstring(GetCurrentProcessId());
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) { *error = L"Cannot write file: " + windowsError(GetLastError()); return false; }
    DWORD written = 0;
    bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size() && FlushFileBuffers(file);
    DWORD failure = GetLastError();
    CloseHandle(file);
    if (ok) {
        ok = MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        failure = GetLastError();
    }
    if (!ok) { DeleteFileW(temporary.c_str()); *error = L"Cannot save file: " + windowsError(failure); }
    return ok;
}
}
bool loadPublication(const std::wstring &dataRoot, gadget::workshop::Publication *publication, std::wstring *error) {
    const auto path=std::filesystem::path(dataRoot)/L"table-workshop"/L"publication.json";
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    if (!input) return false;
    const auto size=input.tellg();
    if (size<0 || size>static_cast<std::streamoff>(gadget::workshop::kMaximumLibraryBytes)) { *error=L"Saved guidance has an invalid size. Using the bundled library."; return false; }
    std::string bytes(static_cast<size_t>(size),'\0'); input.seekg(0);
    if (!input.read(bytes.data(),size)) { *error=L"Could not read saved guidance."; return false; }
    std::string detail;
    if (!gadget::workshop::decodePublication(bytes,publication,&detail)) { *error=wide(detail); return false; }
    return true;
}
bool savePublication(const std::wstring &dataRoot, const gadget::workshop::Publication &publication, std::wstring *error) {
    gadget::workshop::Publication verified; std::string detail;
    if (!gadget::workshop::decodePublication(publication.bytes,&verified,&detail)) { *error=wide(detail); return false; }
    const auto directory=std::filesystem::path(dataRoot)/L"table-workshop";
    std::error_code ec; std::filesystem::create_directories(directory,ec);
    if (ec) { *error=L"Could not create guidance cache."; return false; }
    return writeAtomic((directory/L"publication.json").wstring(),publication.bytes,error);
}
}
