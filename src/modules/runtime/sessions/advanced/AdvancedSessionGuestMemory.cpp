#include "AdvancedSession.h"

#include "AdvancedSessionJson.h"

namespace kiki::native::advanced_session {

using detail::decodeHex;
using detail::encodeHex;
using detail::parseResult;
using detail::stringField;
using detail::unsignedField;

bool Session::guestThreads(std::vector<RuntimeGuestThread> *threads,
                           std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->guestThreads(threads, error);
    remote::Session *remote = attachedVpx();
    if (!remote || !threads) {
        if (error) *error = L"No inspectable runtime session is active.";
        return false;
    }
    std::string result;
    if (!remote->runtimeRequest("guest_threads", "{}", &result, error))
        return false;
    json::Value root;
    if (!parseResult(result, &root, error) || !root.isArray()) return false;
    threads->clear();
    for (const json::Value &item : root.array()) {
        RuntimeGuestThread thread;
        thread.tid =
            static_cast<std::uint32_t>(unsignedField(item, "tid"));
        thread.name = stringField(item, "name");
        thread.state = std::to_wstring(unsignedField(item, "state"));
        thread.waitReason =
            std::to_wstring(unsignedField(item, "wait_reason"));
        thread.programCounter = unsignedField(item, "program_counter");
        thread.syscallCount = unsignedField(item, "syscall_count");
        threads->push_back(std::move(thread));
    }
    return true;
}

bool Session::guestMemoryRegions(
    std::vector<RuntimeGuestMemoryRegion> *regions,
    std::uint64_t *topologyGeneration, std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->guestMemoryRegions(regions, topologyGeneration, error);
    remote::Session *remote = attachedVpx();
    if (!remote || !regions || !topologyGeneration) return false;
    std::string result;
    if (!remote->runtimeRequest(
            "guest_memory_regions", "{}", &result, error))
        return false;
    json::Value root;
    if (!parseResult(result, &root, error) || !root.isObject()) return false;
    *topologyGeneration = unsignedField(root, "topology_generation");
    const json::Value *items = root.find("regions");
    if (!items || !items->isArray()) return false;
    regions->clear();
    for (const json::Value &item : items->array()) {
        RuntimeGuestMemoryRegion region;
        region.base = unsignedField(item, "base");
        region.size = unsignedField(item, "size");
        region.presentBytes = unsignedField(item, "present_bytes");
        region.backingOffset = unsignedField(item, "backing_offset");
        region.protection =
            static_cast<std::uint32_t>(unsignedField(item, "protection"));
        region.kind =
            static_cast<std::uint32_t>(unsignedField(item, "kind"));
        region.flags =
            static_cast<std::uint32_t>(unsignedField(item, "flags"));
        region.name = stringField(item, "name");
        regions->push_back(std::move(region));
    }
    return true;
}

bool Session::readGuestMemory(std::uint64_t address, std::size_t length,
                              std::vector<std::uint8_t> *bytes,
                              std::wstring *error) const {
    if (RuntimeHost *local = localRuntime())
        return local->readGuestMemory(address, length, bytes, error);
    remote::Session *remote = attachedVpx();
    if (!remote || !bytes) return false;
    const std::string parameters = "{\"address\":" +
        std::to_string(address) + ",\"length\":" +
        std::to_string(length) + "}";
    std::string result;
    if (!remote->runtimeRequest(
            "read_guest_memory", parameters, &result, error))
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
    remote::Session *remote = attachedVpx();
    std::string result;
    return remote && remote->runtimeRequest(
        "enable_guest_memory_writes", "{}", &result, error);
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
    remote::Session *remote = attachedVpx();
    if (!remote || !observedTopologyGeneration) return false;
    const std::string parameters = "{\"address\":" +
        std::to_string(address) + ",\"expected\":\"" + encodeHex(expected) +
        "\",\"replacement\":\"" + encodeHex(replacement) +
        "\",\"topology_generation\":" +
        std::to_string(expectedTopologyGeneration) +
        ",\"allow_protection_override\":" +
        (allowProtectionOverride ? "true" : "false") + "}";
    std::string result;
    if (!remote->runtimeRequest(
            "compare_and_write_guest_memory", parameters, &result, error))
        return false;
    json::Value root;
    if (!parseResult(result, &root, error)) return false;
    *observedTopologyGeneration = unsignedField(root, "topology_generation");
    return true;
}

}  // namespace kiki::native::advanced_session
