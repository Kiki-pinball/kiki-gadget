#pragma once
#include <cstdint>

namespace kiki::native::table_loading {
enum class Update { Waiting, Slow, Connected, ProcessExited, ConnectionFailed };

// A live process is not proof that a table loaded. Only the Kiki handshake
// confirms attachment; elapsed time alone is never treated as a load failure.
inline Update evaluate(bool processOpen, bool connected, bool connecting,
                       std::uint64_t elapsedMilliseconds) {
    if (!processOpen) return Update::ProcessExited;
    if (connected) return Update::Connected;
    if (!connecting) return Update::ConnectionFailed;
    return elapsedMilliseconds >= 60000 ? Update::Slow : Update::Waiting;
}
}
