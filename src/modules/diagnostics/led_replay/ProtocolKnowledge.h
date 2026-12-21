#pragma once

#include "LedReplay.h"
#include <array>

namespace kiki::native::led_replay {

enum class CommandPurpose { Unknown, Lights, Other, Shared };
enum class TrafficFilter { All, LightsAndUnknown, LightsOnly };
inline constexpr std::size_t kProtocolGenerations = 2;
struct CommandKnowledge {
    const wchar_t *name;
    const wchar_t *meaning;
    std::array<CommandPurpose, kProtocolGenerations> purpose;
    std::array<const wchar_t *, kProtocolGenerations> implementation;
    const wchar_t *evidence;
};

const CommandKnowledge &protocolKnowledge(const PacketComparison &packet);
bool knownNonLighting(const PacketComparison &packet);
bool matchesTrafficFilter(const PacketComparison &packet, TrafficFilter filter);
std::wstring frameExplanation(const PacketComparison &packet);
std::wstring noopLabel(const PacketComparison &packet);

using TargetLevels = std::map<std::pair<int, int>, int>;
void noteRepeatedTargets(PacketComparison *packet, TargetLevels *captured,
                         TargetLevels *current);

std::vector<std::size_t> visibleCommands(const Comparison &comparison, TrafficFilter filter);
std::size_t nextVisibleCursor(const std::vector<std::size_t> &rows,
                              std::size_t cursor, std::size_t total);
std::size_t previousVisibleCursor(const std::vector<std::size_t> &rows,
                                  std::size_t cursor);
std::size_t commandTopRow(std::size_t row, std::size_t total, std::size_t page);
// Keep native accessibility enumeration bounded even for million-record logs.
inline constexpr std::size_t kCommandPageLimit = 256;
std::size_t commandPageSize(std::size_t start, std::size_t total);
std::size_t commandPageForRow(std::size_t row, std::size_t start, std::size_t total);

}  // namespace kiki::native::led_replay
