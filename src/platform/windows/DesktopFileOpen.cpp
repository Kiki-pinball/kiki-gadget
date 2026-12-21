#include "DesktopFileOpen.h"
#include <exdisp.h>
#include <shlobj.h>
#include <shldisp.h>
#include <shlguid.h>
#include <filesystem>
#include <algorithm>

namespace kiki::native::desktop_file {
namespace {
template<class T> struct ComReference {
    T *value = nullptr;
    ~ComReference() { if (value) value->Release(); }
    ComReference() = default;
    ComReference(const ComReference &) = delete;
    ComReference &operator=(const ComReference &) = delete;
    T *operator->() const { return value; }
    void **out() { return reinterpret_cast<void **>(&value); }
};
struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};
struct StringVariant {
    VARIANT value{};
    explicit StringVariant(const std::wstring &text) {
        value.vt = VT_BSTR; value.bstrVal = SysAllocString(text.c_str());
    }
    ~StringVariant() { VariantClear(&value); }
};
HRESULT launch(const std::wstring &target, const std::wstring &workingDirectory) {
    Apartment apartment;
    if (FAILED(apartment.result)) return apartment.result;
    ComReference<IShellWindows> windows;
    HRESULT result = CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER,
                                     IID_IShellWindows, windows.out());
    if (FAILED(result)) return result;
    VARIANT empty{};
    long handle = 0;
    ComReference<IDispatch> desktop;
    result = windows->FindWindowSW(&empty, &empty, SWC_DESKTOP, &handle,
                                  SWFO_NEEDDISPATCH, &desktop.value);
    if (FAILED(result)) return result;
    if (!desktop.value) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    ComReference<IServiceProvider> services;
    result = desktop->QueryInterface(IID_IServiceProvider, services.out());
    if (FAILED(result)) return result;
    ComReference<IShellBrowser> browser;
    result = services->QueryService(SID_STopLevelBrowser, IID_IShellBrowser, browser.out());
    if (FAILED(result)) return result;
    ComReference<IShellView> view;
    result = browser->QueryActiveShellView(&view.value);
    if (FAILED(result)) return result;
    ComReference<IDispatch> background;
    result = view->GetItemObject(SVGIO_BACKGROUND, IID_IDispatch, background.out());
    if (FAILED(result)) return result;
    ComReference<IShellFolderViewDual> folder;
    result = background->QueryInterface(IID_IShellFolderViewDual, folder.out());
    if (FAILED(result)) return result;
    ComReference<IDispatch> application;
    result = folder->get_Application(&application.value);
    if (FAILED(result)) return result;
    ComReference<IShellDispatch2> shell;
    result = application->QueryInterface(IID_IShellDispatch2, shell.out());
    if (FAILED(result)) return result;
    StringVariant file(target), directory(workingDirectory), verb(L"open");
    if (!file.value.bstrVal || !directory.value.bstrVal || !verb.value.bstrVal) return E_OUTOFMEMORY;
    VARIANT show{}; show.vt = VT_I4; show.lVal = SW_SHOWNORMAL;
    // Do not fall back to local ShellExecute: that recreates environment leakage.
    return shell->ShellExecute(file.value.bstrVal, empty, directory.value, verb.value, show);
}
}
bool webAddress(const std::wstring &url) {
    const size_t prefix = url.size() >= 8 && _wcsnicmp(url.c_str(),L"https://",8)==0 ? 8 :
        url.size() >= 7 && _wcsnicmp(url.c_str(),L"http://",7)==0 ? 7 : 0;
    if (!prefix || std::any_of(url.begin(),url.end(),[](wchar_t c) { return c<=32 || c==127 || c==L'"' || c==L'\\'; })) return false;
    const auto hostEnd=url.find_first_of(L"/?#",prefix);
    const auto host=url.substr(prefix,hostEnd==url.npos ? url.size()-prefix : hostEnd-prefix);
    return !host.empty() && host.find(L'@')==host.npos;
}
HRESULT openUrl(const std::wstring &url) {
    return webAddress(url) ? launch(url,{}) : E_INVALIDARG;
}
HRESULT open(const std::wstring &path) {
    if (path.empty() || path.find(L'\0') != std::wstring::npos ||
        !std::filesystem::path(path).is_absolute()) return E_INVALIDARG;
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return HRESULT_FROM_WIN32(GetLastError());
    if (attributes & FILE_ATTRIBUTE_DIRECTORY) return E_INVALIDARG;
    return launch(path,std::filesystem::path(path).parent_path().wstring());
}
}
