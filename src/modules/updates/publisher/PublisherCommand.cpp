#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE

#include "Publisher.h"

#include "../../../core/SignedUpdateDetail.h"

#include <cwchar>
#include <iostream>

namespace kiki::publisher {

bool verify(bool systemRelease, const std::wstring &publicPath, const std::wstring &envelopePath,
            std::wstring *error) {
    Bytes publicKey;
    Bytes envelopeBytes;
    if (!readFile(publicPath, 64 * 1024, &publicKey, error) ||
        !readFile(envelopePath, 128 * 1024, &envelopeBytes, error))
        return false;
    const std::string envelope(
        reinterpret_cast<const char *>(envelopeBytes.data()),
        envelopeBytes.size());
    std::string envelopeHash;
    if (!kiki::native::update::sha256Bytes(envelope, &envelopeHash, error))
        return false;
    kiki::native::update::Contract contract;
    if (systemRelease) {
        if (!kiki::native::update::detail::verifySystemFeed(envelope, publicKey, &contract, error))
            return false;
        const auto &backend = contract.nativeBackends.front();
        std::cout << "Verified Shared Library system " << backend.system
                  << "\nArchive SHA-256: " << backend.archive.sha256
                  << "\nManifest SHA-256: " << backend.manifestSha256 << "\n";
        return true;
    }
    if (!kiki::native::update::verifySignedContract(
            envelope, envelopeHash, publicKey, &contract, error))
        return false;
    std::wcout << L"Verified signed feed for Kiki "
               << std::wstring(contract.releaseVersion.begin(),
                               contract.releaseVersion.end())
               << L" with " << contract.components.size()
               << L" component(s).\nEnvelope SHA-256: "
               << std::wstring(envelopeHash.begin(), envelopeHash.end())
               << L"\n";
    return true;
}

void usage() {
    std::wcerr <<
        L"Kiki update publisher (keep this tool and the private key private)\n\n"
        L"  KikiUpdatePublisher.exe keygen PUBLIC.bcrypt PRIVATE.bcrypt\n"
        L"  KikiUpdatePublisher.exe system PRIVATE.bcrypt PACKAGE.zip RECORD.json MIN_GADGET OUTPUT.json\n"
        L"  KikiUpdatePublisher.exe verify-system PUBLIC.bcrypt SYSTEM.json\n"
        L"  KikiUpdatePublisher.exe app --private PRIVATE.bcrypt --version 0.86.0\n"
        L"    --revision 40_HEX --payload kiki-gadget.exe --url HTTPS_PAYLOAD_URL\n"
        L"    [--accept INSTALLED_SHA256 ...]  (none for the first release)\n"
        L"    [--installer Kiki-Gadget-Setup.exe --installer-url HTTPS_SETUP_URL]\n"
        L"    [--vpx-package MATCHED_PACKAGE.zip --vpx-package-url HTTPS_ZIP_URL]\n"
        L"    [--machine-package MODERN_PACKAGE.zip --machine-package-url HTTPS_ZIP_URL]\n"
        L"    [--package-metadata PACKAGE_METADATA.json]\n"
        L"    [--development-vpx-package DEV_PACKAGE.zip --development-vpx-package-url HTTPS_ZIP_URL]\n"
        L"    --out kiki-stable-feed.json [--summary TEXT]\n"
        L"  KikiUpdatePublisher.exe verify PUBLIC.bcrypt kiki-stable-feed.json\n";
}

}  // namespace kiki::publisher

int wmain(int count, wchar_t **arguments) {
    std::wstring error;
    bool ok = false;
    if (count == 4 && wcscmp(arguments[1], L"keygen") == 0) {
        ok = kiki::publisher::keygen(arguments[2], arguments[3], &error);
    } else if (count == 7 && wcscmp(arguments[1], L"system") == 0) {
        ok = kiki::publisher::publishSystem(arguments[2], arguments[3], arguments[4],
                                            arguments[5], arguments[6], &error);
    } else if (count >= 3 && wcscmp(arguments[1], L"app") == 0) {
        kiki::publisher::AppOptions options;
        ok = kiki::publisher::parseApp(count, arguments, &options, &error) &&
             kiki::publisher::publishApp(options, &error);
    } else if (count == 4 && wcscmp(arguments[1], L"verify") == 0) {
        ok = kiki::publisher::verify(false, arguments[2], arguments[3], &error);
    } else if (count == 4 && wcscmp(arguments[1], L"verify-system") == 0) {
        ok = kiki::publisher::verify(true, arguments[2], arguments[3], &error);
    } else {
        kiki::publisher::usage();
        return 2;
    }
    if (!ok) {
        std::wcerr << L"Error: " << error << L"\n";
        return 1;
    }
    return 0;
}
