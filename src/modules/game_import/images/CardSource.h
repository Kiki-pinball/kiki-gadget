#pragma once

#include "../filesystem/ext/Ext.h"
#include "platform/ImportFile.h"

namespace kiki::native::image {
// The caller owns the backing image until all partition reads finish.
struct CardSource {
    CardSource(const std::wstring &name) : path(name) {}
    std::wstring path;
    const ext::RandomAccessSource *stream = nullptr;
};

class CardReader {
public:
    bool open(const CardSource &source) {
        stream_ = source.stream;
        return stream_ || file_.open(source.path);
    }
    std::uint64_t size() const { return stream_ ? stream_->size() : file_.size(); }
    bool read(std::uint64_t offset, void *data, size_t bytes) const {
        return stream_ ? stream_->read(offset, data, bytes) : file_.read(offset, data, bytes);
    }
private:
    const ext::RandomAccessSource *stream_ = nullptr;
    io::File file_;
};
} // namespace kiki::native::image
