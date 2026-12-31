#include "TableScript.h"
#include "DifPatch.h"
#include "platform/windows/PortableEnvironment.h"
#include "core/SignedUpdateContract.h"
#include "modules/game_import/archive/zip/Zip.h"
#include <fstream>

namespace kiki::native::table_script {
namespace fs = std::filesystem;
namespace {
constexpr char toolHash[] = "a16f43d074d372795ef1425523f0f45a1cc5f1190695337f7c8170334737c41e";
bool fail(std::wstring *error, const wchar_t *text) { if (error) *error = text; return false; }
bool correctTool(const fs::path &file) {
    std::string digest;
    return update::sha256File(file.wstring(), &digest, nullptr) && digest == toolHash;
}
bool writeResource(const wchar_t *id, const fs::path &path) {
    const auto instance = GetModuleHandleW(nullptr);
    const auto resource = FindResourceW(instance, id, MAKEINTRESOURCEW(10));
    const auto loaded = resource ? LoadResource(instance, resource) : nullptr;
    const auto bytes = loaded ? LockResource(loaded) : nullptr;
    if (!bytes) return false;
    const auto file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0, size = SizeofResource(instance, resource);
    const bool ok = WriteFile(file, bytes, size, &written, nullptr) && written == size;
    CloseHandle(file);
    return ok;
}
struct Temporary {
    fs::path path;
    ~Temporary() { if (!path.empty()) { std::error_code ec; fs::remove_all(path, ec); } }
};
bool tool(const fs::path &application, const fs::path &data, fs::path *executable, std::wstring *error) {
    *executable = application / L"tools/vpxtool/vpxtool.exe";
    if (fs::is_regular_file(*executable)) return true;
    const auto tools = data / L"tools" / wide(toolHash);
    *executable = tools / L"vpxtool.exe";
    if (fs::is_regular_file(*executable)) return true;
    std::error_code ec;
    fs::create_directories(tools, ec);
    if (ec) return fail(error, L"Could not prepare the bundled table tool.");
    const auto stage = tools / (L"vpxtool-stage-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(stage, ec)) return fail(error, L"The table tool is busy. Try again.");
    Temporary cleanup{stage};
    const auto archive = stage / L"tool.zip", unpacked = stage / L"unpacked";
    zip::ArchiveResult result;
    if (!writeResource(L"KIKI_VPXTOOL_ARCHIVE", archive) ||
        !zip::extractArchive(archive.wstring(), unpacked.wstring(), 20ULL * 1024 * 1024, &result, error) ||
        !correctTool(unpacked / L"vpxtool.exe")) return fail(error, L"The bundled table tool could not be verified.");
    if (!MoveFileExW((unpacked / L"vpxtool.exe").c_str(), executable->c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return fail(error, L"The table tool could not be replaced. Close other Gadget windows and retry.");
    const auto license = tools / L"vpxtool-LICENSE.txt";
    if (!fs::exists(license)) writeResource(L"KIKI_VPXTOOL_LICENSE", license);
    return true;
}
}

std::wstring applyDif(const fs::path &application, const fs::path &data, const fs::path &base,
                      const fs::path &patch, const fs::path &target, const std::atomic<bool> &cancel) {
    fs::path executable;
    std::wstring error;
    if (data.empty() || !data.is_absolute() || !tool(application, data, &executable, &error) ||
        !correctTool(executable))
        return error.empty() ? L"The bundled table tool could not be verified." : error;
    return dif_patch::apply(executable, base, patch, target, cancel);
}

bool read(const fs::path &application, const fs::path &data, const fs::path &table,
           std::string *script, std::wstring *error, const std::atomic<bool> *cancelled) {
    if (script) script->clear();
    if (!script || data.empty() || !data.is_absolute() || !fs::is_regular_file(table))
        return fail(error, L"Choose an existing table to inspect.");
    if (!localOverride(table).empty()) return readLocalOverride(table, script, error);
    fs::path executable;
    if (!tool(application, data, &executable, error)) return false;
    const auto directory = data / L"cache" / (L"table-script-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    std::error_code ec;
    fs::create_directories(directory.parent_path(), ec);
    if (ec || !fs::create_directory(directory, ec)) return fail(error, L"Could not prepare table inspection.");
    Temporary cleanup{directory};
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), nullptr, TRUE};
    const auto output = directory / L"script.vbs";
    const auto file = CreateFileW(output.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail(error, L"Could not capture the table script.");
    STARTUPINFOW startup{}; startup.cb = sizeof(startup); startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = file; startup.hStdError = file;
    PROCESS_INFORMATION process{};
    std::wstring command = L"\"" + executable.wstring() + L"\" script show \"" + table.wstring() + L"\"";
    const bool started = CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, application.c_str(), &startup, &process);
    CloseHandle(file);
    if (!started) return fail(error, L"The bundled table tool could not start.");
    CloseHandle(process.hThread);
    const auto deadline = GetTickCount64() + 20000;
    bool timeout = false;
    while (WaitForSingleObject(process.hProcess, 50) == WAIT_TIMEOUT) {
        const auto size = fs::file_size(output, ec);
        if ((cancelled && cancelled->load()) || GetTickCount64() >= deadline || (!ec && size > 4 * 1024 * 1024)) {
            timeout = true; TerminateProcess(process.hProcess, 1); WaitForSingleObject(process.hProcess, 2000); break;
        }
    }
    DWORD code = 1; GetExitCodeProcess(process.hProcess, &code); CloseHandle(process.hProcess);
    if (timeout || code) return fail(error, L"The table script could not be read. The table was left unchanged.");
    const auto size = fs::file_size(output, ec);
    if (ec || size > 4 * 1024 * 1024) return fail(error, L"The table script is too large to inspect.");
    std::ifstream input(output, std::ios::binary);
    script->assign(std::istreambuf_iterator<char>(input), {});
    if (error) error->clear();
    return true;
}
}
