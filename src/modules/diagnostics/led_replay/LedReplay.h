#pragma once

#include <cstdint>
#include <functional>
#include <iosfwd>
#include <map>
#include <string>
#include <string_view>
#include <vector>
#include "LedFadeModel.h"

namespace kiki::native::led_replay {

struct Event {
    std::uint32_t kind = 1;
    int slot = 0;
    int index = 0;
    int level = 0;
    std::wstring letter;
    std::wstring source;
    int fade = 0;
    int fadeTime = 0;
    bool fadeKnown = false;
};

struct PacketComparison {
    std::wstring capturedKind;
    int slot = -1;
    int command = -1;
    std::wstring domain = L"node";
    std::wstring stage = L"output";
    std::wstring rawLine;
    std::wstring platform;
    bool repeatedTargets = false;
    std::wstring profile;
    std::size_t lineNumber = 0;
    bool malformed = false;
    bool capturedComplete = true;
    bool stateComplete = true;
    bool optionalMaskValid = false;
    std::uint64_t optionalMask = 0;
    bool processingDisabled = false;

    std::vector<std::uint8_t> payload;
    std::vector<Event> captured;
    std::vector<Event> current;
    std::uint64_t offsetMs = 0;
    bool timestamped = false;
    bool currentAvailable = true;
    std::wstring decodeError;
    bool truncated = false;
    bool differs = false;
};

struct Comparison {
    std::uint64_t runtimeDurationMs = 0;
    std::vector<PacketComparison> packets;
    std::size_t differingPackets = 0;
    std::size_t rejectedPackets = 0;
    std::size_t malformedPackets = 0;
    bool timed = true;
    bool transportRecords = false;
    std::size_t capturedEvents = 0;
    std::size_t currentEvents = 0;
};

using DecodePacket = bool (*)(std::wstring_view profileId, PacketComparison *packet,
                              std::wstring *error, void *context);
std::wstring commandName(const PacketComparison &packet);
std::wstring commandStatus(const PacketComparison &packet);
std::wstring commandSummary(const PacketComparison &packet, std::size_t index);


bool compareLog(std::string_view logBytes, std::wstring_view profileId,
                DecodePacket decodePacket, void *context,
                Comparison *comparison, std::wstring *error = nullptr);

// Reads one line at a time; only replay records are retained in memory.
// Returning false from progress cancels the load and discards partial results.
using LogProgress = std::function<bool(std::uint64_t bytesRead)>;
// Explicit recording identity wins over the library selection. Scans without
// retaining records and rejects mixed-game files before any decoding begins.
struct RecordingProfile {
    std::wstring id;
    bool fromLog = false;
};
bool recordingProfile(std::istream &input, std::wstring_view fallback,
                      RecordingProfile *result, std::wstring *error,
                      const LogProgress &progress = {});
bool recordingProfileFile(const std::wstring &path, std::wstring_view fallback,
                          RecordingProfile *result, std::wstring *error,
                          const LogProgress &progress = {});
struct ReplayGame {
    std::wstring profile, title, tableDirectory, gamePath;
    bool fromLog = false;
};
ReplayGame recordingGame(const RecordingProfile &profile, const std::wstring &logPath,
                         const ReplayGame &fallback, const std::vector<ReplayGame> &games);
bool compareLog(std::istream &input, std::wstring_view profileId,
                DecodePacket decodePacket, void *context,
                Comparison *comparison, std::wstring *error = nullptr,
                const LogProgress &progress = {});
bool compareLogFile(const std::wstring &path, std::wstring_view profileId,
                    DecodePacket decodePacket, void *context,
                    Comparison *comparison, std::wstring *error = nullptr,
                    const LogProgress &progress = {});

struct LampInfo {
    int slot = 0;
    int index = 0;
    std::wstring manualId;
    std::wstring name;
    std::wstring kind;
};

// Playback owns presentation state only; it never sends commands to a machine.
class Playback {
public:
    void reset(const Comparison *comparison, bool current);
    void seek(std::uint64_t offsetMs);
    void advance(std::uint64_t offsetMs);
    void step();
    void back();
    void seekPacket(std::size_t appliedCount);
    void seekPoint(std::uint64_t offsetMs, std::size_t appliedCount);

    std::uint64_t duration() const;
    std::uint64_t offset() const { return offsetMs_; }
    size_t cursor() const { return cursor_; }
    bool finished() const;
    int displayLevel(bool current, int slot, int index, bool modeled) const;
    const FadeModel::Transition *transition(bool current, int slot, int index) const;
    bool activeFades() const;
    const std::map<std::pair<int, int>, int> &levels() const { return levels(current_); }
    const std::map<std::pair<int, int>, int> &levels(bool current) const {
        return current ? currentLevels_ : levels_;
    }
private:
    void clear();
    const Comparison *comparison_ = nullptr;
    bool current_ = false;
    size_t cursor_ = 0;
    std::uint64_t offsetMs_ = 0;
    std::uint64_t durationMs_ = 0;
    FadeModel capturedFades_, currentFades_;
    std::map<std::pair<int, int>, int> levels_;
    std::map<std::pair<int, int>, int> currentLevels_;
};

class RuntimeDecoder {
public:
    RuntimeDecoder() = default;
    ~RuntimeDecoder();
    RuntimeDecoder(const RuntimeDecoder &) = delete;
    RuntimeDecoder &operator=(const RuntimeDecoder &) = delete;

    bool open(const std::wstring &runtimeLibrary, std::wstring *error = nullptr);
    bool lamps(std::wstring_view profileId, std::vector<LampInfo> *lamps,
               std::wstring *error) const;
    bool decode(std::wstring_view profileId, PacketComparison *packet,
                std::wstring *error = nullptr);
    static bool callback(std::wstring_view profileId, PacketComparison *packet,
                         std::wstring *error, void *context);

private:
    void *library_ = nullptr;
    void *decode_ = nullptr;
    void *create_ = nullptr;
    void *destroy_ = nullptr;
    void *session_ = nullptr;
    std::wstring profile_;
    void close();
};

}  // namespace kiki::native::led_replay
