#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <memory>
#include <cstring>

namespace kiki::native::video_conversion::detail {
template<class T> class Com {
public:
    ~Com() { if (value_) value_->Release(); }
    Com() = default;
    Com(const Com &) = delete;
    Com &operator=(const Com &) = delete;
    T *operator->() const { return value_; }
    T *get() const { return value_; }
    T **put() { if (value_) value_->Release(); value_ = nullptr; return &value_; }
private:
    T *value_ = nullptr;
};

// Optional system components are loaded on demand so Windows N can still run
// Gadget and use compatible videos when Media Foundation is absent.
class MediaFoundation {
public:
    decltype(&MFStartup) startup = nullptr;
    decltype(&MFShutdown) shutdown = nullptr;
    decltype(&MFCreateAttributes) attributes = nullptr;
    decltype(&MFCreateMediaType) mediaType = nullptr;
    decltype(&MFCreateSourceReaderFromURL) reader = nullptr;
    decltype(&MFCreateSinkWriterFromURL) writer = nullptr;
    HRESULT start() {
        com_ = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(com_)) return com_;
        platform_ = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        readwrite_ = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!platform_ || !readwrite_) return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
        load(platform_, "MFStartup", startup); load(platform_, "MFShutdown", shutdown);
        load(platform_, "MFCreateAttributes", attributes); load(platform_, "MFCreateMediaType", mediaType);
        load(readwrite_, "MFCreateSourceReaderFromURL", reader); load(readwrite_, "MFCreateSinkWriterFromURL", writer);
        if (!startup || !shutdown || !attributes || !mediaType || !reader || !writer)
            return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
        const auto result = startup(MF_VERSION, MFSTARTUP_FULL);
        started_ = SUCCEEDED(result);
        return result;
    }
    ~MediaFoundation() {
        if (started_) shutdown();
        if (readwrite_) FreeLibrary(readwrite_);
        if (platform_) FreeLibrary(platform_);
        if (SUCCEEDED(com_)) CoUninitialize();
    }
private:
    template<class T> void load(HMODULE module, const char *name, T &function) {
        const auto address = GetProcAddress(module, name);
        static_assert(sizeof(address) == sizeof(function));
        std::memcpy(&function, &address, sizeof(function));
    }
    HMODULE platform_ = nullptr, readwrite_ = nullptr;
    HRESULT com_ = E_FAIL;
    bool started_ = false;
};
} // namespace kiki::native::video_conversion::detail
