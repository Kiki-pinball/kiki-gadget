#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <string>

namespace kiki::native::update_availability {
struct TableMetadata { std::wstring title, author, version, website; };
inline TableMetadata readTableMetadata(const std::wstring &path) {
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    TableMetadata result;
    IStorage *root = nullptr, *info = nullptr;
    if (SUCCEEDED(StgOpenStorage(path.c_str(), nullptr, STGM_READ | STGM_TRANSACTED | STGM_SHARE_DENY_NONE, nullptr, 0, &root)) &&
        SUCCEEDED(root->OpenStorage(L"TableInfo", nullptr, STGM_READ | STGM_SHARE_EXCLUSIVE, nullptr, 0, &info))) {
        const auto read = [&](const wchar_t *name) {
            std::wstring text;
            IStream *stream = nullptr;
            if (SUCCEEDED(info->OpenStream(name, nullptr, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &stream))) {
                STATSTG status{};
                if (SUCCEEDED(stream->Stat(&status, STATFLAG_NONAME)) && status.cbSize.QuadPart <= 16384 && status.cbSize.QuadPart % 2 == 0) {
                    text.resize(static_cast<size_t>(status.cbSize.QuadPart / sizeof(wchar_t)));
                    ULONG read = 0;
                    if (FAILED(stream->Read(text.data(), static_cast<ULONG>(status.cbSize.QuadPart), &read)) || read != status.cbSize.QuadPart) text.clear();
                    while (!text.empty() && text.back() == 0) text.pop_back();
                }
                stream->Release();
            }
            return text;
        };
        result = {read(L"TableName"), read(L"AuthorName"), read(L"TableVersion"), read(L"AuthorWebSite")};
    }
    if (info) info->Release();
    if (root) root->Release();
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}
} // namespace kiki::native::update_availability
