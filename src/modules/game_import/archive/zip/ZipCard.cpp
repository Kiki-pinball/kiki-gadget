#include "ZipCard.h"
#include <algorithm>
#include <cstring>

namespace kiki::native::zip {
bool CardImage::open(const std::wstring &path, const ImageProgress &progress, std::wstring *error) {
    if (!reader_.open(path, error) || !detail::findImportMember(reader_, {}, &member_, error) ||
        !detail::memberOffset(reader_, member_, &offset_, error)) return false;
    if (size() < 512 || !canStreamCard(size(), member_.method == 0)) {
        detail::setError(error, L"The SD-card image is too small or exceeds the compressed card index limit.");
        return false;
    }

    // A stored card is already seekable. Bound reads to its actual payload.
    if (!member_.method) {
        if (member_.compressed != size()) {
            detail::setError(error, L"A stored SD-card image has inconsistent sizes.");
            return false;
        }
        if (!progress || progress(0, size(), member_.name)) return true;
        detail::setError(error, L"SD-card import was cancelled.");
        return false;
    }

    // DEFLATE needs a sequential pass to build restart points.
    std::uint64_t done = 0;
    const auto consume = [&](const std::uint8_t *, std::size_t bytes) {
        done += bytes;
        if (!progress || progress(done, size(), member_.name)) return true;
        detail::setError(error, L"SD-card import was cancelled.");
        return false;
    };

    index_.reserve(static_cast<size_t>(size() / detail::pointSpacing) + 1);
    detail::Output output(detail::Output::Check::SizeOnly);
    output.open(consume, size());
    return detail::inflate(reader_, offset_, member_.compressed, &output, error, &index_) &&
           output.finish(size(), member_.crc, error);
}

const CardImage::Page *CardImage::page(std::uint64_t offset, std::wstring *error) const {
    const auto next = std::upper_bound(index_.begin(), index_.end(), offset,
        [](auto at, const auto &point) { return at < point.position; });
    if (next == index_.begin()) return nullptr;
    const auto &start = *std::prev(next);
    const auto end = next == index_.end() ? size() : next->position;
    for (auto it = pages_.begin(); it != pages_.end(); ++it) {
        if (it->position != start.position) continue;
        pages_.splice(pages_.begin(), pages_, it);
        return &pages_.front();
    }

    // Retain hot filesystem metadata while streaming large game files.
    if (pages_.size() == 16) pages_.pop_back();
    Page decoded{start.position, {}};
    const auto length = static_cast<size_t>(end - start.position);
    decoded.data.reserve(length);
    detail::Output output(detail::Output::Check::SizeOnly);
    output.open([&](const std::uint8_t *bytes, size_t count) {
        if (count > length - decoded.data.size()) return false;
        decoded.data.insert(decoded.data.end(), bytes, bytes + count);
        return true;
    }, end);
    if (!detail::inflate(reader_, offset_, member_.compressed, &output, error, nullptr, &start, end) ||
        !output.finishRange(error) || decoded.data.size() != length) {
        detail::setError(error, L"Could not read an SD-card range from the ZIP.");
        return nullptr;
    }
    pages_.push_front(std::move(decoded));
    return &pages_.front();
}

bool CardImage::read(std::uint64_t offset, void *data, size_t count, std::wstring *error) const {
    if (offset > size() || count > size() - offset) {
        detail::setError(error, L"Read outside the zipped SD card.");
        return false;
    }
    if (!member_.method) return reader_.read(offset_ + offset, data, count, error);
    auto *out = static_cast<std::uint8_t *>(data);
    while (count) {
        const auto *chunk = page(offset, error);
        if (!chunk) return false;
        const auto at = static_cast<size_t>(offset - chunk->position);
        const auto bytes = std::min(count, chunk->data.size() - at);
        std::memcpy(out, chunk->data.data() + at, bytes);
        count -= bytes;
        offset += bytes;
        out += bytes;
    }
    return true;
}
} // namespace kiki::native::zip
