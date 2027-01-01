#pragma once

#include "ZipDetail.h"
#include "../../filesystem/ext/Ext.h"
#include <list>

namespace kiki::native::zip {
// Single import worker. The ZIP stays open from initial lookup through publication.
class CardImage final : public ext::RandomAccessSource {
public:
    bool open(const std::wstring &path, const ImageProgress &progress, std::wstring *error);
    std::uint64_t size() const override { return member_.uncompressed; }
    bool read(std::uint64_t offset, void *data, size_t count, std::wstring *error = nullptr) const override;
private:
    struct Page {
        std::uint64_t position;
        std::vector<std::uint8_t> data;
    };
    const Page *page(std::uint64_t offset, std::wstring *error) const;
    detail::Reader reader_;
    detail::Member member_;
    std::uint64_t offset_ = 0;
    detail::DeflateIndex index_;
    mutable std::list<Page> pages_;
};
} // namespace kiki::native::zip
