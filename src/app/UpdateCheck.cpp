#include "KikiGadgetOperations.h"

#include "modules/updates/policy/ReleaseVersionGuard.h"
#include "modules/updates/policy/ReleaseVersionStore.h"
#include "modules/updates/policy/InstalledBuildEligibility.h"
#include "modules/updates/sources/FeedAccess.h"

namespace kiki::gadget_app {

int checkUpdate(AppState *state, const CommandLine &command,
                UpdateCheckSummary *summary,
                const UpdateProgressCallback &progress) {
    using namespace kiki::native::update;
    if (state->updateCancelRequested.load()) return 6;
    if (progress)
        progress({kiki::native::update_progress::Phase::CheckingFeed,
                  {}, 0, 0});
    BoundLink link;
    std::wstring error;
    const auto captureFailure = [&]() {
        if (summary) {
            summary->failureDetail = error;
        }
    };
    if (!kiki::native::feed_access::permitted()) {
        error = kiki::native::feed_access::kUnavailable;
        state->log.write(error);
        writeConsole(error + L"\r\n", true);
        captureFailure();
        return 3;
    }
    if (!(command.allowStableSignedFeed
              ? parseSignedFeedLink(command.updateLink, &link, &error)
              : parseBoundLink(command.updateLink, &link, &error))) {
        state->log.write(L"Update link rejected: " + error);
        writeConsole(error + L"\r\n", true);
        captureFailure();
        return 3;
    }
    std::vector<std::uint8_t> publicKey;
    if (!command.publisherKeyPath.empty()) {
        if (!readBinaryFile(command.publisherKeyPath, &publicKey, &error)) {
            state->log.write(error);
            writeConsole(error + L"\r\n", true);
            captureFailure();
            return 3;
        }
        state->log.write(L"Using explicit developer publisher-key override.");
    } else if (!kiki::native::kEmbeddedPublisherPublicKey.empty()) {
        publicKey.assign(kiki::native::kEmbeddedPublisherPublicKey.begin(),
                         kiki::native::kEmbeddedPublisherPublicKey.end());
    } else {
        const std::wstring developmentKey = kiki::native::joinPath(
            state->paths.configDirectory, L"publisher-update-key.bcrypt");
        if (!readBinaryFile(developmentKey, &publicKey, &error)) {
            error = L"No publisher key is embedded or configured. " + error;
            state->log.write(error);
            writeConsole(error + L"\r\n", true);
            captureFailure();
            return 3;
        }
    }
    state->log.write(L"Downloading signed update contract from " +
                     link.requestUrl);
    std::string envelope;
    if (!kiki::native::feed_access::download(link.requestUrl, 128 * 1024,
                                             &envelope, &error)) {
        state->log.write(L"Update contract download failed: " + error);
        writeConsole(error + L"\r\n", true);
        captureFailure();
        return 3;
    }
    if (state->updateCancelRequested.load()) return 6;
    if (link.envelopeSha256.empty() &&
        !sha256Bytes(envelope, &link.envelopeSha256, &error)) {
        state->log.write(L"Update contract hashing failed: " + error);
        captureFailure();
        return 3;
    }
    if (progress)
        progress({kiki::native::update_progress::Phase::VerifyingFeed,
                  {}, 0, 0});
    Contract contract;
    if (!verifySignedContract(envelope, link.envelopeSha256, publicKey,
                              &contract, &error)) {
        state->log.write(L"Update verification failed: " + error);
        writeConsole(error + L"\r\n", true);
        captureFailure();
        return 3;
    }
    contract.components.erase(
        std::remove_if(contract.components.begin(), contract.components.end(),
                       [&](const Component &component) {
                           return !componentMatchesScope(component,
                                                         command.updateScope);
                       }),
        contract.components.end());
    if (contract.components.empty()) {
        error = L"The signed update does not contain a " +
                std::wstring(updateScopeName(command.updateScope)) +
                L" component.";
        state->log.write(error);
        captureFailure();
        return 3;
    }
    // Downgrade protection: a verified feed whose release version is
    // strictly below the highest release this installation has already
    // accepted is refused before any hash comparison or staging.
    const std::wstring feedRelease =
        kiki::native::wide(contract.releaseVersion);
    const std::wstring highestAccepted =
        kiki::native::update_policy::effectiveHighWaterMark(
            kiki::native::update_policy::loadHighestAcceptedReleaseVersion(
                state->paths.configFile),
            versionText());
    if (kiki::native::update_policy::classifyFeedReleaseVersion(
            highestAccepted, feedRelease) ==
        kiki::native::update_policy::FeedDecision::Downgrade) {
        error = L"The update feed offers an older release (" + feedRelease +
                L") than this installation already has (" +
                highestAccepted +
                L"), so it was not offered. No files were changed.";
        state->log.write(L"Refused signed update feed release " +
                         feedRelease + L": downgrade below accepted release " +
                         highestAccepted + L".");
        writeConsole(error + L"\r\n", true);
        captureFailure();
        if (summary) {
            summary->releaseVersion = feedRelease;
            summary->downgradeRefused = true;
        }
        return 3;
    }
    if (summary) {
        if (progress)
            progress({kiki::native::update_progress::Phase::ComparingInstalled,
                      {}, 0, 0});
        summary->releaseVersion = kiki::native::wide(contract.releaseVersion);
        summary->description = kiki::native::wide(contract.summary);
        summary->changedComponents = 0;
        summary->preparedHelper.clear();
        summary->preparedJournal.clear();
        summary->scope = command.updateScope;
        for (const Component &component : contract.components) {
            std::string installed;
            if (!sha256File(updateTarget(*state, component), &installed,
                            &error)) {
                state->log.write(L"Installed update target could not be hashed: " +
                                 error);
                captureFailure();
                return 3;
            }
            if (!native::update_availability::componentNeedsUpdate(component.id,
                    installed, component.file.sha256, feedRelease, versionText())) continue;
            if (!kiki::native::update_policy::installedBuildMayUpdate(
                    component, installed)) {
                error = L"The installed " + kiki::native::wide(component.id) +
                    L" could not be identified for rollback. No files were changed.";
                state->log.write(error);
                captureFailure();
                return 3;
            }
            ++summary->changedComponents;
        }
        if (!summary->changedComponents) {
            // Being current against this verified feed accepts its release
            // as the downgrade-protection high-water mark.
            std::wstring recordError;
            if (kiki::native::update_policy::recordAcceptedReleaseVersion(
                    state->paths.configFile, feedRelease, &recordError))
                state->log.write(L"Recorded release " + feedRelease +
                                 L" as the highest accepted update release.");
            else if (!recordError.empty())
                state->log.write(recordError);
        }
    }
    std::wstring output =
        L"Verified signed Kiki update " + kiki::native::wide(contract.releaseVersion) +
        L"\r\n" + kiki::native::wide(contract.summary) + L"\r\n";
    for (const Component &component : contract.components) {
        output += L"  " + kiki::native::wide(component.id) + L": " +
                  kiki::native::wide(component.file.name) + L" (" +
                  std::to_wstring(component.file.size) + L" bytes)\r\n";
    }
    output += L"No files were changed; --check-update is verification and preview only.\r\n";
    state->log.write(L"Signed update contract verified for release " +
                     kiki::native::wide(contract.releaseVersion));
    if (state->updateCancelRequested.load()) return 6;
    if (command.applyUpdate) {
        std::wstring message;
        if (!stageVerifiedUpdate(state, contract, envelope, command.includeVpxPackage, command.deferUpdateRestart,
                                 summary, &message, &error, progress)) {
            state->log.write(L"Update staging failed: " + error);
            writeConsole(error + L"\r\n", true);
            captureFailure();
            return 5;
        }
        state->log.write(message);
        writeConsole(message);
        return 0;
    }
    writeConsole(output);
    return 0;
}

}  // namespace kiki::gadget_app
