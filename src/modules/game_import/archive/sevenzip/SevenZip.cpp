#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "SevenZip.h"

#include "platform/windows/PortableEnvironment.h"

extern "C" {
#include "third_party/lzma/7z.h"
#include "third_party/lzma/7zAlloc.h"
#include "third_party/lzma/7zCrc.h"
#include "third_party/lzma/7zFile.h"
}

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace kiki::native::sevenzip {
namespace {

constexpr size_t kInputBufferBytes = size_t{1} << 18;
constexpr std::uint64_t kMaxMemberBytes = std::uint64_t{1} << 30;

/* p7zip and 7-Zip store POSIX modes in the high 16 bits of the attribute
 * word and flag them with 0x8000; S_IFLNK there marks a symbolic link. */
constexpr UInt32 kUnixExtension = 0x8000;
constexpr UInt32 kUnixTypeMask = 0xF000u << 16;
constexpr UInt32 kUnixLink = 0xA000u << 16;

bool fail(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
    return false;
}

std::wstring describe(SRes result) {
    switch (result) {
        case SZ_ERROR_UNSUPPORTED:
            return L"Password-protected or unusually encoded 7z files are not "
                   L"supported. Extract the backglass first.";
        case SZ_ERROR_MEM:
            return L"This 7z needs too much memory. Extract the backglass first.";
        case SZ_ERROR_CRC:
            return L"The 7z backglass failed its checksum. The file may be "
                   L"damaged or incomplete.";
        default:
            return L"Cannot read the 7z file. It may be damaged or incomplete "
                   L"(error " + std::to_wstring(result) + L").";
    }
}

void prepareCrcTable() {
    static std::once_flag once;
    std::call_once(once, [] { CrcGenerateTable(); });
}

/* One opened archive: the file, the look-ahead stream over it, and the
 * parsed database. Everything is released in reverse order. */
class Archive {
public:
    Archive() = default;
    Archive(const Archive &) = delete;
    Archive &operator=(const Archive &) = delete;
    ~Archive() {
        if (databaseOpen_) SzArEx_Free(&database_, &allocator_);
        if (lookStream_.buf) ISzAlloc_Free(&allocator_, lookStream_.buf);
        if (fileOpen_) File_Close(&fileStream_.file);
    }

    bool open(const std::wstring &path, std::wstring *error) {
        prepareCrcTable();
        allocator_.Alloc = SzAlloc;
        allocator_.Free = SzFree;
        if (InFile_OpenW(&fileStream_.file, path.c_str()) != 0)
            return fail(error, L"Cannot open the 7z file: " +
                                   windowsError(GetLastError()));
        fileOpen_ = true;
        FileInStream_CreateVTable(&fileStream_);
        fileStream_.wres = 0;
        LookToRead2_CreateVTable(&lookStream_, False);
        lookStream_.buf =
            static_cast<Byte *>(ISzAlloc_Alloc(&allocator_, kInputBufferBytes));
        if (!lookStream_.buf) return fail(error, describe(SZ_ERROR_MEM));
        lookStream_.bufSize = kInputBufferBytes;
        lookStream_.realStream = &fileStream_.vt;
        LookToRead2_INIT(&lookStream_)
        SzArEx_Init(&database_);
        databaseOpen_ = true;
        const SRes result =
            SzArEx_Open(&database_, &lookStream_.vt, &allocator_, &allocator_);
        if (result != SZ_OK) return fail(error, describe(result));
        return true;
    }

    UInt32 count() const { return database_.NumFiles; }
    bool isDirectory(UInt32 index) const {
        return SzArEx_IsDir(&database_, index);
    }
    std::uint64_t size(UInt32 index) const {
        return SzArEx_GetFileSize(&database_, index);
    }
    bool isLink(UInt32 index) const {
        if (!SzBitWithVals_Check(&database_.Attribs, index)) return false;
        const UInt32 attributes = database_.Attribs.Vals[index];
        if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) return true;
        return (attributes & kUnixExtension) &&
               (attributes & kUnixTypeMask) == kUnixLink;
    }

    /* Member names are stored as UTF-16; the installer compares UTF-8. */
    std::string name(UInt32 index) const {
        const size_t length = SzArEx_GetFileNameUtf16(&database_, index, nullptr);
        if (length == 0) return {};
        std::unique_ptr<UInt16[]> wide(new UInt16[length]);
        SzArEx_GetFileNameUtf16(&database_, index, wide.get());
        std::wstring text(reinterpret_cast<const wchar_t *>(wide.get()),
                          length - 1);
        return utf8(text);
    }

    /* Decodes the member (and, for a solid block, its predecessors) into a
     * buffer the SDK owns; the caller copies out `bytes` at `offset`. */
    bool extract(UInt32 index, std::vector<std::uint8_t> *bytes,
                 std::wstring *error) {
        UInt32 blockIndex = 0xFFFFFFFF;
        Byte *buffer = nullptr;
        size_t bufferBytes = 0;
        size_t offset = 0;
        size_t produced = 0;
        const SRes result = SzArEx_Extract(&database_, &lookStream_.vt, index,
                                           &blockIndex, &buffer, &bufferBytes,
                                           &offset, &produced, &allocator_,
                                           &allocator_);
        bool ok = true;
        if (result != SZ_OK) {
            ok = fail(error, describe(result));
        } else {
            bytes->assign(buffer + offset, buffer + offset + produced);
        }
        ISzAlloc_Free(&allocator_, buffer);
        return ok;
    }

private:
    ISzAlloc allocator_{};
    CFileInStream fileStream_{};
    CLookToRead2 lookStream_{};
    CSzArEx database_{};
    bool fileOpen_ = false;
    bool databaseOpen_ = false;
};

bool writeNewFile(const std::wstring &outputPath,
                  const std::vector<std::uint8_t> &bytes, std::wstring *error) {
    HANDLE file = CreateFileW(outputPath.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return fail(error, L"Cannot create the extracted backglass: " +
                               windowsError(GetLastError()));
    bool ok = true;
    size_t written = 0;
    while (ok && written < bytes.size()) {
        const DWORD chunk = static_cast<DWORD>(
            std::min<size_t>(bytes.size() - written, 1u << 24));
        DWORD done = 0;
        if (!WriteFile(file, bytes.data() + written, chunk, &done, nullptr) ||
            done != chunk)
            ok = fail(error, L"Cannot write the extracted backglass: " +
                                 windowsError(GetLastError()));
        written += done;
    }
    if (ok && !FlushFileBuffers(file))
        ok = fail(error, L"Cannot finish writing the extracted backglass.");
    CloseHandle(file);
    if (!ok) DeleteFileW(outputPath.c_str());
    return ok;
}

}  // namespace

bool inspectArchive(const std::wstring &path,
                    std::vector<zip::ArchiveMember> *members,
                    std::wstring *error) {
    if (!members) return false;
    members->clear();
    Archive archive;
    if (!archive.open(path, error)) return false;
    for (UInt32 index = 0; index < archive.count(); ++index) {
        if (archive.isLink(index)) continue;
        zip::ArchiveMember member;
        member.name = archive.name(index);
        if (member.name.empty())
            return fail(error, L"The 7z contains an unnamed member.");
        member.directory = archive.isDirectory(index);
        member.uncompressedBytes = member.directory ? 0 : archive.size(index);
        members->push_back(std::move(member));
    }
    if (error) error->clear();
    return true;
}

bool extractNamedMember(const std::wstring &path, const std::string &name,
                        const std::wstring &outputPath, std::wstring *error) {
    Archive archive;
    if (!archive.open(path, error)) return false;
    for (UInt32 index = 0; index < archive.count(); ++index) {
        if (archive.name(index) != name) continue;
        if (archive.isLink(index))
            return fail(error, L"The 7z contains a link instead of a regular "
                               L"file. Extract the backglass first.");
        if (archive.isDirectory(index) || archive.size(index) > kMaxMemberBytes)
            return fail(error, L"The selected 7z member is a folder or exceeds "
                               L"the 1 GB backglass limit.");
        std::vector<std::uint8_t> bytes;
        if (!archive.extract(index, &bytes, error)) return false;
        if (bytes.size() != archive.size(index))
            return fail(error, L"The 7z backglass is incomplete.");
        return writeNewFile(outputPath, bytes, error);
    }
    return fail(error, L"The 7z does not contain the requested backglass.");
}

}  // namespace kiki::native::sevenzip
