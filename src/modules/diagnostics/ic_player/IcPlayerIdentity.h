#pragma once

#include <string>

namespace kiki::native::ic {

struct LocalIdentity {
    std::string userUuid;
    std::string loginCode;
};

bool generateLocalIdentity(LocalIdentity *identity,
                           std::wstring *error = nullptr);

}  // namespace kiki::native::ic
