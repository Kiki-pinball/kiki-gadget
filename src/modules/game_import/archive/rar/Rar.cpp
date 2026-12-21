#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "Rar.h"
#include "modules/updates/download/Download.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>

namespace kiki::native::rar {
namespace {
namespace fs = std::filesystem;
fs::path toolDirectory;
std::mutex installMutex;
constexpr std::uint64_t maximumMemberBytes = 1024ULL * 1024 * 1024;
constexpr unsigned maximumMembers = 100000;

bool fail(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
    return false;
}

struct Handle {
    HANDLE value = nullptr;
    ~Handle() { close(); }
    void close() {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = nullptr;
    }
};

// Only the pipe and NUL may be inherited. No shell, console or interactive input.
bool run(const fs::path &program, std::wstring arguments, const fs::path &cwd,
         const std::function<bool(const char *, DWORD)> &consume, std::wstring *error) {
    const auto failed = [&](const std::wstring &reason) {
        return fail(error, program.filename().wstring() + L" failed: " + reason +
            L"\r\n" + program.wstring() + L"\r\nYou can extract the file manually.");
    };
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    Handle read, write, nul;
    nul.value = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    if (nul.value == INVALID_HANDLE_VALUE ||
        !CreatePipe(&read.value, &write.value, &inherit, 65536) ||
        !SetHandleInformation(read.value, HANDLE_FLAG_INHERIT, 0))
        return failed(windowsError(GetLastError()));

    STARTUPINFOEXW start{};
    start.StartupInfo.cb = sizeof(start);
    start.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    start.StartupInfo.hStdInput = start.StartupInfo.hStdError = nul.value;
    start.StartupInfo.hStdOutput = write.value;
    SIZE_T bytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    std::vector<unsigned char> attributes(bytes);
    start.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    if (!InitializeProcThreadAttributeList(start.lpAttributeList, 1, 0, &bytes))
        return failed(windowsError(GetLastError()));
    HANDLE allowed[] = {nul.value, write.value};
    PROCESS_INFORMATION process{};
    auto command = L"\"" + program.wstring() + L"\" " + arguments;
    const bool started = UpdateProcThreadAttribute(start.lpAttributeList, 0,
        PROC_THREAD_ATTRIBUTE_HANDLE_LIST, allowed, sizeof(allowed), nullptr, nullptr) &&
        CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, cwd.c_str(),
            &start.StartupInfo, &process);
    const DWORD launchError = GetLastError();
    DeleteProcThreadAttributeList(start.lpAttributeList);
    if (!started) return failed(windowsError(launchError));
    Handle child{process.hProcess};
    CloseHandle(process.hThread);
    write.close();
    const auto stop = [&] {
        TerminateProcess(child.value, 1);
        WaitForSingleObject(child.value, 5000);
        return false;
    };
    const auto deadline = GetTickCount64() + 300000;
    for (;;) {
        if (GetTickCount64() >= deadline) {
            stop();
            return failed(L"timed out");
        }
        DWORD ready = 0;
        if (!PeekNamedPipe(read.value, nullptr, 0, nullptr, &ready, nullptr)) {
            if (GetLastError() == ERROR_BROKEN_PIPE) break;
            stop();
            return failed(L"cannot read tool output");
        }
        if (!ready) {
            if (WaitForSingleObject(child.value, 2) == WAIT_OBJECT_0) {
                if (!PeekNamedPipe(read.value, nullptr, 0, nullptr, &ready, nullptr) || !ready) break;
            }
            continue;
        }
        char buffer[65536];
        DWORD count = 0;
        if (!ReadFile(read.value, buffer, sizeof(buffer), &count, nullptr)) {
            stop();
            return failed(L"cannot read tool output");
        }
        if (!consume(buffer, count)) return stop();
    }
    DWORD code = 0;
    if (WaitForSingleObject(child.value, 5000) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(child.value, &code)) {
        stop();
        return failed(L"did not exit normally");
    }
    if (code == 11) return failed(L"password-protected RAR files are unsupported");
    if (code) return failed(L"exit code " + std::to_wstring(code) +
        L". Check the archive and the installed tool.");
    return true;
}

bool number(std::string_view value, std::uint64_t &result) {
    auto end = value.data() + value.size();
    auto parsed = std::from_chars(value.data(), end, result);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool parse(const std::string &listing, std::vector<zip::ArchiveMember> &members,
           std::wstring *error) {
    std::istringstream lines(listing);
    std::set<std::string> names;
    bool details = false, type = false, size = false, packed = false;
    auto invalid = [&] { return fail(error, L"UnRAR.exe returned an unsupported or incomplete listing. Extract the archive manually."); };
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto first = line.find_first_not_of(' ');
        if (first == std::string::npos) continue;
        const auto split = line.find(": ", first);
        if (split == std::string::npos) continue;
        const auto key = line.substr(first, split - first);
        auto value = line.substr(split + 2);
        if (key == "Details") {
            if (details || value.find("volume") != std::string::npos)
                return fail(error, L"Multi-part RAR files are not supported. Extract the archive first.");
            details = true;
        } else if (key == "Name") {
            if (!details || (!members.empty() && !(type && size && packed))) return invalid();
            std::replace(value.begin(), value.end(), '\\', '/');
            if (value.empty() || value.size() >= 1023 || value.find_first_of("\"*?\r\n") != std::string::npos ||
                value.find('\0') != std::string::npos || utf8(wide(value)) != value ||
                members.size() >= maximumMembers || !names.insert(value).second) return invalid();
            members.push_back({value});
            type = size = packed = false;
        } else if (!members.empty()) {
            auto &entry = members.back();
            if (key == "Type") {
                if (type || (value != "File" && value != "Directory")) return invalid();
                type = true;
                entry.directory = value == "Directory";
                if (entry.directory) size = packed = true;
            } else if (key == "Size") {
                if (!number(value, entry.uncompressedBytes)) return invalid();
                size = true;
            } else if (key == "Packed size") {
                if (!number(value, entry.compressedBytes)) return invalid();
                packed = true;
            } else if (key == "Flags" && value.find("encrypted") != std::string::npos) {
                return fail(error, L"Password-protected RAR files are not supported.");
            } else if (key == "Compression") {
                const auto pos = value.find("-md=");
                if (pos == std::string::npos) continue;
                const auto dict = value.substr(pos + 4);
                std::uint64_t amount = 0;
                if (dict.size() < 2 || !number(dict.substr(0, dict.size()-1), amount)) return invalid();
                const unsigned limit = dict.back() == 'k' ? 1048576 : dict.back() == 'm' ? 1024 :
                                       dict.back() == 'g' ? 1 : 0;
                if (!limit || amount > limit) return fail(error, L"This RAR needs too much memory.");
            }
        }
    }
    if (!details || members.empty() || !(type && size && packed)) return invalid();
    return true;
}

std::wstring switches(const std::wstring &path) {
    return L" -cfg- -c- -p- -@- -scfr -- \"" + path + L"\"";
}
} // namespace

void configure(const std::wstring &dataRoot) {
    toolDirectory = fs::path(dataRoot) / L"tools" / L"unrar";
}

bool needsTool(const std::wstring &path) {
    if (regularFile((toolDirectory / L"UnRAR.exe").wstring())) return false;
    std::ifstream input(fs::path(path), std::ios::binary);
    char magic[6]{};
    return input.read(magic, sizeof magic) && std::string_view(magic, 6) == "Rar!\x1a\x07";
}

bool installTool(std::wstring *error) {
    std::lock_guard<std::mutex> lock(installMutex);
    if (!toolDirectory.is_absolute()) return fail(error, L"UnRAR support is not configured.");
    const auto exe = toolDirectory / L"UnRAR.exe";
    if (regularFile(exe.wstring())) return true;
    std::error_code ec;
    fs::create_directories(toolDirectory, ec);
    const auto temp = toolDirectory / (L"download-" + std::to_wstring(GetCurrentProcessId()) +
                                      L"-" + std::to_wstring(GetTickCount64()));
    if (ec || !fs::create_directory(temp, ec)) return fail(error, L"Cannot prepare the UnRAR download directory.");
    struct Cleanup {
        fs::path dir;
        ~Cleanup() {
            std::error_code ignored;
            for (auto name : {L"package.exe", L"UnRAR.exe", L"license.txt"}) fs::remove(dir/name, ignored);
            fs::remove(dir, ignored);
        }
    } cleanup{temp};
    // RARLAB's signed Windows x64 SFX. Verify the download once, never on launch.
    std::wstring reason;
    if (!downloadVerifiedFile(L"https://www.rarlab.com/rar/unrarw64.exe",
        (temp/L"package.exe").wstring(), 724112,
        "45559dcbf0bd37416fede4ee657ee2129599da4d0cf0c1d31d033aeb8a637cd2", &reason))
        return fail(error, L"UnRAR download failed. " + reason + L" You can extract the archive manually.");
    wchar_t system[MAX_PATH]{};
    const auto length = GetSystemDirectoryW(system, MAX_PATH);
    if (!length || length >= MAX_PATH) return fail(error, L"Cannot locate Windows tar.exe.");
    if (!run(fs::path(system)/L"tar.exe", L"-xf package.exe UnRAR.exe license.txt", temp,
             [](const char *, DWORD) { return true; }, error)) return false;
    if (!regularFile((temp/L"UnRAR.exe").wstring()) ||
        !MoveFileExW((temp/L"license.txt").c_str(), (toolDirectory/L"license.txt").c_str(), MOVEFILE_REPLACE_EXISTING) ||
        !MoveFileW((temp/L"UnRAR.exe").c_str(), exe.c_str()))
        return fail(error, L"Could not install UnRAR.exe in " + toolDirectory.wstring());
    return true;
}

bool inspectArchive(const std::wstring &path, std::vector<zip::ArchiveMember> *members,
                    std::wstring *error) {
    if (!members) return false;
    members->clear();
    if (error) error->clear();
    if (!toolDirectory.is_absolute()) return fail(error, L"UnRAR support is not configured.");
    std::string listing;
    std::error_code ec;
    const auto archive = fs::absolute(path, ec);
    if (ec || path.find(L'"') != std::wstring::npos) return fail(error, L"Invalid RAR path.");
    if (!run(toolDirectory/L"UnRAR.exe", L"lt" + switches(archive.wstring()), toolDirectory,
        [&](const char *data, DWORD count) {
            if (listing.size() + count > 32 * 1024 * 1024)
                return fail(error, L"UnRAR.exe returned an oversized archive listing.");
            listing.append(data, count);
            return true;
        }, error)) return false;
    std::vector<zip::ArchiveMember> found;
    if (!parse(listing, found, error)) return false;
    *members = std::move(found);
    return true;
}

bool extractNamedMember(const std::wstring &path, const std::string &name,
                        const std::wstring &outputPath, std::wstring *error) {
    std::vector<zip::ArchiveMember> members;
    if (!rar::inspectArchive(path, &members, error)) return false;
    const auto it = std::find_if(members.begin(), members.end(),
                                 [&](const auto &item) { return item.name == name; });
    if (it == members.end() || it->directory || it->uncompressedBytes > maximumMemberBytes)
        return fail(error, L"Missing RAR member, folder or file over the 1 GB limit.");
    auto member = wide(name);
    std::replace(member.begin(), member.end(), L'/', L'\\');
    if (member.back() == L'\\') return fail(error, L"Invalid RAR filename.");
    Handle output{CreateFileW(outputPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (output.value == INVALID_HANDLE_VALUE) return fail(error, L"Cannot create the extracted file.");
    auto remaining = it->uncompressedBytes;
    // Print a single member to our pipe. Never extract archive paths to disk.
    bool ok = run(toolDirectory/L"UnRAR.exe", L"p -inul" + switches(fs::absolute(path).wstring()) +
                  L" \"" + member + L"\"", toolDirectory, [&](const char *data, DWORD count) {
        DWORD written = 0;
        if (count > remaining || !WriteFile(output.value, data, count, &written, nullptr) || written != count)
            return fail(error, L"Cannot write the selected UnRAR output within its declared size.");
        remaining -= count;
        return true;
    }, error);
    if (ok && (remaining || !FlushFileBuffers(output.value)))
        ok = fail(error, L"UnRAR.exe returned an incomplete file or the file could not be saved.");
    output.close();
    if (!ok) DeleteFileW(outputPath.c_str());
    return ok;
}
} // namespace kiki::native::rar
