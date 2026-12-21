#pragma once
#include <filesystem>
#include <string>
namespace kiki::native::artwork {
bool copyCustomImage(const std::filesystem::path &source,
                      const std::filesystem::path &config,
                      std::filesystem::path *stored, std::wstring *error,
                      bool *created = nullptr);
}
