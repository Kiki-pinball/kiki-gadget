#include "DownloadSource.h"

namespace kiki::native::download_source {

Source parse(std::wstring_view stored) {
    if ((stored == L"stern" || stored == L"manufacturer")) return Source::Manufacturer;
    if (stored == L"drive") return Source::KikiDrive;
    return Source::Ask;
}

std::wstring_view storedValue(Source source) {
    switch (source) {
        case Source::Manufacturer: return L"manufacturer";
        case Source::KikiDrive: return L"drive";
        case Source::Ask: break;
    }
    return L"";
}

std::wstring_view title(Source source) {
    switch (source) {
        case Source::Manufacturer: return L"Manufacturer";
        case Source::KikiDrive: return L"Kiki's Google Drive";
        case Source::Ask: break;
    }
    return L"Ask every time";
}

std::wstring_view detail(Source source) {
    switch (source) {
        case Source::Manufacturer:
            return L"Open service manuals from the manufacturer's website.";
        case Source::KikiDrive:
            return L"The Kiki project's copies of the same files, verified by "
                   L"hash after download. Keeps working when a manufacturer moves a link.";
        case Source::Ask: break;
    }
    return L"Choose the source each time a manual is fetched.";
}

}  // namespace kiki::native::download_source
