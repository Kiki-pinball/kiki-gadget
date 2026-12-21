#pragma once

#include <string>

namespace kiki::native {

class ImageInput {
public:
    ImageInput() = default;
    ~ImageInput();
    ImageInput(const ImageInput &) = delete;
    ImageInput &operator=(const ImageInput &) = delete;

    bool open(const std::wstring &source, const std::wstring &rawCache,
              const std::string &imageMember,
              const std::wstring &temporaryDirectory,
              std::wstring *error = nullptr);
    const std::wstring &path() const { return path_; }
    bool temporary() const { return !temporaryPath_.empty(); }
    bool reusedCache() const { return reusedCache_; }

private:
    std::wstring path_;
    std::wstring temporaryPath_;
    std::wstring temporaryDirectory_;
    bool reusedCache_ = false;
};

}  // namespace kiki::native
