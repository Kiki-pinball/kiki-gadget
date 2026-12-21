#pragma once
#include <string>
#include <vector>
namespace kiki::native::systems {
int command(const std::vector<std::wstring> &arguments, std::wstring *message);
}
