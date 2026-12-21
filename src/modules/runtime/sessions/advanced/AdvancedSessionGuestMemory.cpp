#include "AdvancedSession.h"

#include "AdvancedSessionJson.h"
#include "../remote/RemoteDiagnosticDecode.h"

namespace kiki::native::advanced_session {

using detail::decodeHex;
using detail::encodeHex;
using detail::parseResult;

bool Session::guestThreads(std::vector<RuntimeGuestThread> *threads,
                           std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->guestThreads(threads, error);
    remote::Session *peer = attachedVpx();
    if (!peer || !threads) {
        if (error) *error = L"No inspectable runtime session is active.";
        return false;
    }
    std::string result;
    if (!peer->runtimeRequest("guest_threads", "{}", &result, error, expectedGeneration_))
        return false;
    json::Value root;
    remote::DiagnosticData data;
    if (!parseResult(result, &root, error)) return false;
    if (!remote::detail::decodeThreads(root, data)) {
        if (error) *error = L"VPX returned an invalid guest thread list.";
        return false;
    }
    *threads = std::move(data.threads);
    return true;
}

bool Session::guestMemoryRegions(
    std::vector<RuntimeGuestMemoryRegion> *regions,
    std::uint64_t *topologyGeneration, std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->guestMemoryRegions(regions, topologyGeneration, error);
    remote::Session *peer = attachedVpx();
    if (!peer || !regions || !topologyGeneration) {
        if (error) *error = L"No guest memory map is available.";
        return false;
    }
    std::string result;
    if (!peer->runtimeRequest(
            "guest_memory_regions", "{}", &result, error, expectedGeneration_))
        return false;
    json::Value root;
    remote::DiagnosticData data;
    if (!parseResult(result, &root, error)) return false;
    if (!remote::detail::decodeRegions(root, data)) {
        if (error) *error = L"VPX returned an invalid guest memory map.";
        return false;
    }
    *regions = std::move(data.regions);
    *topologyGeneration = data.topology;
    return true;
}

bool Session::readGuestMemory(std::uint64_t address, std::size_t length,
                              std::vector<std::uint8_t> *bytes,
                              std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->readGuestMemory(address, length, bytes, error);
    remote::Session *peer = attachedVpx();
    if (!peer || !bytes) {
        if (error) *error = L"The guest session changed. Read the range again.";
        return false;
    }
    const std::string parameters = "{\"address\":" +
        std::to_string(address) + ",\"length\":" +
        std::to_string(length) + "}";
    std::string result;
    if (!peer->runtimeRequest(
            "read_guest_memory", parameters, &result, error, expectedGeneration_))
        return false;
    json::Value root;
    return parseResult(result, &root, error) &&
           decodeHex(root.find("bytes") && root.find("bytes")->isString()
                         ? root.find("bytes")->string()
                         : std::string_view(),
                     bytes);
}

bool Session::enableGuestMemoryWrites(std::wstring *error) const {
    if (localRuntime()) return true;
    remote::Session *peer = attachedVpx();
    std::string result;
    return peer && peer->runtimeRequest(
        "enable_guest_memory_writes", "{}", &result, error, expectedGeneration_);
}

bool Session::compareAndWriteGuestMemory(
    std::uint64_t address, const std::vector<std::uint8_t> &expected,
    const std::vector<std::uint8_t> &replacement,
    std::uint64_t expectedTopologyGeneration, bool allowProtectionOverride,
    std::uint64_t *observedTopologyGeneration, std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->compareAndWriteGuestMemory(
            address, expected, replacement, expectedTopologyGeneration,
            allowProtectionOverride, observedTopologyGeneration, error);
    remote::Session *peer = attachedVpx();
    if (!peer || !observedTopologyGeneration) {
        if (error) *error = L"The guest session changed. Read the range again.";
        return false;
    }
    const std::string parameters = "{\"address\":" +
        std::to_string(address) + ",\"expected\":\"" + encodeHex(expected) +
        "\",\"replacement\":\"" + encodeHex(replacement) +
        "\",\"topology_generation\":\"" +
        std::to_string(expectedTopologyGeneration) +
        "\",\"allow_protection_override\":" +
        (allowProtectionOverride ? "true" : "false") + "}";
    std::string result;
    if (!peer->runtimeRequest(
            "compare_and_write_guest_memory", parameters, &result, error, expectedGeneration_))
        return false;
    json::Value root;
    if (!parseResult(result, &root, error)) return false;
    if (remote::detail::topologyToken(root, *observedTopologyGeneration)) return true;
    if (error) *error = L"VPX acknowledged the edit without a valid memory map token. Read the range again.";
    return false;
}

}  // namespace kiki::native::advanced_session
