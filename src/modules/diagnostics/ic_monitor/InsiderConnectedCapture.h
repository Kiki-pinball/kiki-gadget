#pragma once

#include "../../runtime/host/RuntimeHostTypes.h"

#include <string>
#include <vector>

namespace kiki::native::insider_connected {

std::string encodeCaptureJsonl(const std::vector<RuntimeIcEvent> &events);

}  // namespace kiki::native::insider_connected
