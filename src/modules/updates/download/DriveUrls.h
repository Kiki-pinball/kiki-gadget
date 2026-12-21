#pragma once

#include <string>
#include <string_view>

// The two Google Drive URL shapes Gadget builds from a file id. Callers
// validate the id first (Drive ids are 10+ characters of [A-Za-z0-9_-]).
namespace kiki::native::drive {

// Direct download. The confirm=t form pre-empts the "Google Drive can't scan
// this file for viruses" interstitial that the plain uc?export=download URL
// returns for large files, so the response body is the file itself.
inline std::wstring downloadUrl(std::wstring_view fileId) {
    std::wstring url = L"https://drive.usercontent.google.com/download?id=";
    url.append(fileId);
    url.append(L"&export=download&confirm=t");
    return url;
}

// Human-facing viewer page for the same file.
inline std::wstring viewUrl(std::wstring_view fileId) {
    std::wstring url = L"https://drive.google.com/file/d/";
    url.append(fileId);
    url.append(L"/view");
    return url;
}

}  // namespace kiki::native::drive
