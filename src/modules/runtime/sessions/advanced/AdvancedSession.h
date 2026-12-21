#pragma once

#include "../remote/RemoteSession.h"
#include "../../host/RuntimeHost.h"

#include <set>
#include <string>

namespace kiki::native::advanced_session {

enum class Mode {
    None,
    LocalRuntime,
    AttachedVpx,
};

inline constexpr wchar_t GuestSystem[] = L"guest_system";
inline constexpr wchar_t GuestMemoryWrite[] = L"guest_memory_write";
inline constexpr wchar_t Checkpoints[] = L"checkpoints";
inline constexpr wchar_t ScenarioEvidence[] = L"scenario_evidence";
inline constexpr wchar_t InsiderConnectedEvents[] = L"insider_connected_events";
inline constexpr wchar_t QrScanInput[] = L"qr_scan_input";

struct State {
    Mode mode = Mode::None;
    std::wstring profile;
    std::wstring status = L"Start a ROM or attach to VPX";
    std::set<std::wstring> capabilities;
    std::uint64_t generation = 0;

    bool supports(std::wstring_view capability) const {
        return capabilities.count(std::wstring(capability)) != 0;
    }
};

struct OutputChange {
    std::uint64_t sequence = 0;
    std::wstring kind;
    std::wstring manualId;
    std::wstring name;
    double value = 0;
    std::wstring deviceKey;
    std::wstring operation;
    std::uint64_t observedMs = 0;
    std::uint32_t durationMs = 0;
    bool active = false;
    bool powerKnown = false;
    bool durationKnown = false;
    std::optional<RuntimeNativeSignal> native;
};

struct SwitchInventoryEntry {
    std::wstring manualId;
    std::wstring name;
};

struct OutputQuery {
    std::wstring kind;
    std::wstring manualIdOrName;
};

struct DisplayTextSnapshot {
    std::uint64_t sequence = 0;
    std::vector<std::wstring> items;
    bool ordered = false;
};

struct BallDeviceCount {
    std::uint32_t index = 0;
    std::uint32_t count = 0;
    std::wstring name;
};

struct StartDiagnostics {
    std::uint32_t validFields = 0;
    std::uint32_t phaseMask = 0;
    std::vector<BallDeviceCount> devices;
};

struct ScenarioHealth {
    bool conclusive = false;
    std::vector<std::wstring> losses;
};

struct ProfileProbe {
    bool conclusive = false;
    bool found = false;
    bool valid = false;
    std::uint32_t value = 0;
    std::wstring label;
};

class Session {
public:
    Session(RuntimeHost *localRuntime, remote::Session *attachedVpx)
        : localRuntime_(localRuntime), attachedVpx_(attachedVpx) {}

    void setLocalRuntime(RuntimeHost *runtime) { localRuntime_ = runtime; }
    State state() const;
    // Cheap presentation identity: mode/profile/generation only, no runtime APIs.
    State identity() const;
    switch_history::Batch switchHistoryAfter(std::uint64_t after) const;
    remote::Snapshot deviceSnapshot() const;
    // Presentation only: asynchronous local observation or attached cache.
    // deviceSnapshot remains the fresh synchronous API for causal checks.
    remote::Snapshot observedDeviceSnapshot() const;
    RuntimeHost *localRuntime() const;
    remote::Session *attachedVpx() const;
    bool setSwitch(const std::wstring &manualId, bool closed,
                   std::wstring *error = nullptr) const;
    bool switchInventory(std::vector<SwitchInventoryEntry> *switches,
                         std::wstring *error = nullptr) const;
    std::uint64_t outputChangeCursor() const;
    std::vector<OutputChange> outputChangesAfter(
        std::uint64_t sequence) const;
    bool readOutputChangesAfter(std::uint64_t sequence,
        std::vector<OutputChange> *changes, std::wstring *error) const;
    bool currentOutputValue(const std::wstring &kind,
                            const std::wstring &manualIdOrName,
                            double *value,
                            std::wstring *error = nullptr) const;
    bool currentOutputValues(const std::vector<OutputQuery> &queries,
                             std::vector<double> *values,
                             std::wstring *error = nullptr) const;
    std::uint64_t displayTextCursor() const;
    std::vector<DisplayTextSnapshot> displayTextAfter(
        std::uint64_t sequence) const;
    bool startDiagnostics(StartDiagnostics *diagnostics,
                          std::wstring *error = nullptr) const;
    bool scenarioHealth(ScenarioHealth *health,
                        std::wstring *error = nullptr) const;
    bool profileProbe(const std::wstring &tag, ProfileProbe *probe,
                      std::wstring *error = nullptr) const;
    bool switchVisible(const std::wstring &manualId, bool *closed,
                       std::wstring *error = nullptr) const;
    bool switchDiagnosticsAvailable(const std::wstring &manualId,
                                    std::wstring *error = nullptr) const;
    bool guestThreads(std::vector<RuntimeGuestThread> *threads,
                      std::wstring *error = nullptr) const;
    bool guestMemoryRegions(std::vector<RuntimeGuestMemoryRegion> *regions,
                            std::uint64_t *topologyGeneration,
                            std::wstring *error = nullptr) const;
    bool readGuestMemory(std::uint64_t address, std::size_t length,
                         std::vector<std::uint8_t> *bytes,
                         std::wstring *error = nullptr) const;
    bool enableGuestMemoryWrites(std::wstring *error = nullptr) const;
    bool compareAndWriteGuestMemory(
        std::uint64_t address, const std::vector<std::uint8_t> &expected,
        const std::vector<std::uint8_t> &replacement,
        std::uint64_t expectedTopologyGeneration,
        bool allowProtectionOverride,
        std::uint64_t *observedTopologyGeneration,
        std::wstring *error = nullptr) const;
    std::vector<std::wstring> checkpointNames(
        std::wstring *error = nullptr) const;
    bool saveCheckpoint(const std::wstring &name,
                        std::wstring *error = nullptr) const;
    bool restoreCheckpoint(const std::wstring &name,
                           std::wstring *error = nullptr) const;
    bool dropCheckpoint(const std::wstring &name,
                        std::wstring *error = nullptr) const;
    bool insiderConnectedEvents(
        std::uint64_t afterSequence, std::vector<RuntimeIcEvent> *events,
        std::uint64_t *latestSequence,
        std::uint64_t *droppedBeforeSequence,
        std::wstring *error = nullptr) const;
    bool queueQrScan(const std::string &payload,
                     std::wstring *error = nullptr) const;
    /* Updates player presentation through the active runtime. */
    bool setPlayerIdentity(const std::string &playerUuid,
                           const std::string &playerName,
                           std::wstring *error = nullptr,
                           const std::string &playerAvatar = {},
                           const std::string &playerColor = {}) const;
    bool logInPlayer(const std::string &playerUuid,
                     const std::string &playerName,
                     const std::string &payload,
                     std::wstring *error = nullptr,
                     const std::string &playerAvatar = {},
                     const std::string &playerColor = {}) const;

private:
    RuntimeHost *localRuntime_ = nullptr;
    remote::Session *attachedVpx_ = nullptr;
};

}  // namespace kiki::native::advanced_session
