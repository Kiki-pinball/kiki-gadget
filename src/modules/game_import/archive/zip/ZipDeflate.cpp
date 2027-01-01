#include "ZipDetail.h"

#include <algorithm>

namespace kiki::native::zip::detail {
namespace {

bool construct(const std::vector<unsigned> &lengths, Huffman *table,
               bool allowIncomplete, std::wstring *error) {
    table->count.fill(0);
    for (unsigned length : lengths) {
        if (length > 15) return false;
        ++table->count[length];
    }
    if (table->count[0] == lengths.size()) {
        setError(error, L"The deflate stream has an empty Huffman alphabet.");
        return false;
    }
    int left = 1;
    for (unsigned length = 1; length <= 15; ++length) {
        left <<= 1;
        left -= table->count[length];
        if (left < 0) {
            setError(error,
                     L"The deflate stream has an oversubscribed Huffman tree.");
            return false;
        }
    }
    if (left && !allowIncomplete) {
        setError(error, L"The deflate stream has an incomplete Huffman tree.");
        return false;
    }
    std::array<unsigned, 16> offsets{};
    for (unsigned length = 1; length < 15; ++length)
        offsets[length + 1] = offsets[length] + table->count[length];
    table->symbols.resize(lengths.size() - table->count[0]);
    for (unsigned symbol = 0; symbol < lengths.size(); ++symbol)
        if (lengths[symbol])
            table->symbols[offsets[lengths[symbol]]++] = symbol;
    return true;
}

bool decode(Bits *bits, const Huffman &table, unsigned *symbol,
            std::wstring *error) {
    unsigned code = 0, first = 0, index = 0;
    for (unsigned length = 1; length <= 15; ++length) {
        unsigned bit = 0;
        if (!bits->take(1, &bit, error)) return false;
        code |= bit;
        const unsigned amount = table.count[length];
        if (code >= first && code - first < amount) {
            *symbol = table.symbols[index + code - first];
            return true;
        }
        index += amount;
        first = (first + amount) << 1;
        code <<= 1;
    }
    setError(error, L"The deflate stream contains an invalid Huffman code.");
    return false;
}

bool compressedBlock(Bits *bits, const Huffman &literal,
                     const Huffman &distance, Output *output, bool last,
                     DeflateIndex *index, std::uint64_t end, std::wstring *error) {
    static constexpr unsigned lengthBase[] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,
        115,131,163,195,227,258};
    static constexpr unsigned lengthExtra[] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static constexpr unsigned distanceBase[] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,
        1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static constexpr unsigned distanceExtra[] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,
        12,12,13,13};
    auto boundary = index ? index->back().position + pointSpacing : end;
    for (;;) {
        if (output->total() >= boundary) {
            if (!index) return true;
            auto &point = index->emplace_back();
            bits->save(point);
            output->save(point);
            point.last = last;
            point.literal = literal;
            point.distance = distance;
            boundary = point.position + pointSpacing;
        }
        unsigned symbol = 0;
        if (!decode(bits, literal, &symbol, error)) return false;
        if (symbol < 256) {
            if (!output->emit(static_cast<std::uint8_t>(symbol), error))
                return false;
        } else if (symbol == 256) {
            return true;
        } else {
            if (symbol < 257 || symbol > 285) {
                setError(error,
                         L"The deflate stream has an invalid length code.");
                return false;
            }
            const unsigned lengthIndex = symbol - 257;
            unsigned extra = 0;
            if (lengthExtra[lengthIndex] &&
                !bits->take(lengthExtra[lengthIndex], &extra, error))
                return false;
            const unsigned length = lengthBase[lengthIndex] + extra;
            if (!decode(bits, distance, &symbol, error) || symbol >= 30) {
                setError(error,
                         L"The deflate stream has an invalid distance code.");
                return false;
            }
            extra = 0;
            if (distanceExtra[symbol] &&
                !bits->take(distanceExtra[symbol], &extra, error))
                return false;
            if (!output->copy(distanceBase[symbol] + extra, length, error))
                return false;
        }
    }
}

bool fixedTables(Huffman *literal, Huffman *distance, std::wstring *error) {
    std::vector<unsigned> lengths(288, 8);
    std::fill(lengths.begin() + 144, lengths.begin() + 256, 9);
    std::fill(lengths.begin() + 256, lengths.begin() + 280, 7);
    std::vector<unsigned> distances(32, 5);
    return construct(lengths, literal, false, error) &&
           construct(distances, distance, false, error);
}

bool dynamicTables(Bits *bits, Huffman *literal, Huffman *distance,
                   std::wstring *error) {
    static constexpr unsigned order[] =
        {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    unsigned hlit = 0, hdist = 0, hclen = 0;
    if (!bits->take(5, &hlit, error) || !bits->take(5, &hdist, error) ||
        !bits->take(4, &hclen, error))
        return false;
    hlit += 257;
    hdist += 1;
    hclen += 4;
    std::vector<unsigned> codeLengths(19, 0);
    for (unsigned index = 0; index < hclen; ++index)
        if (!bits->take(3, &codeLengths[order[index]], error)) return false;
    Huffman codeTable;
    if (!construct(codeLengths, &codeTable, true, error)) return false;
    std::vector<unsigned> lengths;
    lengths.reserve(hlit + hdist);
    while (lengths.size() < hlit + hdist) {
        unsigned symbol = 0;
        if (!decode(bits, codeTable, &symbol, error)) return false;
        if (symbol <= 15) {
            lengths.push_back(symbol);
            continue;
        }
        unsigned repeat = 0, extra = 0, value = 0;
        if (symbol == 16) {
            if (lengths.empty() || !bits->take(2, &extra, error)) return false;
            repeat = 3 + extra;
            value = lengths.back();
        } else if (symbol == 17) {
            if (!bits->take(3, &extra, error)) return false;
            repeat = 3 + extra;
        } else if (symbol == 18) {
            if (!bits->take(7, &extra, error)) return false;
            repeat = 11 + extra;
        } else {
            setError(error, L"The deflate code-length alphabet is invalid.");
            return false;
        }
        if (repeat > hlit + hdist - lengths.size()) {
            setError(error, L"The deflate code-length run is too long.");
            return false;
        }
        lengths.insert(lengths.end(), repeat, value);
    }
    if (!lengths[256]) {
        setError(error, L"The deflate literal tree has no end marker.");
        return false;
    }
    const std::vector<unsigned> literalLengths(
        lengths.begin(), lengths.begin() + hlit);
    const std::vector<unsigned> distanceLengths(
        lengths.begin() + hlit, lengths.end());
    if (!construct(literalLengths, literal, true, error)) return false;
    if (std::all_of(distanceLengths.begin(), distanceLengths.end(),
                    [](unsigned length) { return length == 0; })) {
        distance->count.fill(0);
        distance->symbols.clear();
        return true;
    }
    return construct(distanceLengths, distance, true, error);
}

}  // namespace

bool inflate(const Reader &reader, std::uint64_t offset, std::uint64_t bytes,
             Output *output, std::wstring *error, DeflateIndex *index,
             const DeflatePoint *start, std::uint64_t end) {
    if (index) {
        index->emplace_back();
        index->back().input = offset;
    }
    if (start) {
        if (start->input < offset || start->input - offset > bytes) return false;
        bytes -= start->input - offset;
        offset = start->input;
        output->resume(*start);
    }
    CompressedInput input(reader, offset, bytes);
    Bits bits(input);
    bool final = false;
    if (start) {
        unsigned ignored = 0;
        if (!bits.take(start->skipBits, &ignored, error)) return false;
        if (!start->literal.symbols.empty()) {
            final = start->last;
            if (!compressedBlock(&bits, start->literal, start->distance, output, final, nullptr, end, error))
                return false;
        }
    }
    while (!final && output->total() < end) {
        unsigned last = 0, type = 0;
        if (!bits.take(1, &last, error) || !bits.take(2, &type, error))
            return false;
        final = last != 0;
        if (type == 0) {
            bits.align();
            std::uint8_t raw[4]{};
            for (auto &value : raw)
                if (!input.byte(&value, error)) return false;
            const unsigned length = u16(raw);
            if ((length ^ 0xffffU) != u16(raw + 2)) {
                setError(error,
                         L"The deflate stored block length is invalid.");
                return false;
            }
            for (unsigned index = 0; index < length; ++index) {
                std::uint8_t value = 0;
                if (!input.byte(&value, error) || !output->emit(value, error))
                    return false;
            }
            if (index && !final && output->total() - index->back().position >= pointSpacing) {
                auto &point = index->emplace_back();
                bits.save(point);
                output->save(point);
            }
        } else if (type == 1 || type == 2) {
            Huffman literal, distance;
            if ((type == 1 && !fixedTables(&literal, &distance, error)) ||
                (type == 2 &&
                 !dynamicTables(&bits, &literal, &distance, error)) ||
                !compressedBlock(&bits, literal, distance, output, final, index, end, error))
                return false;
        } else {
            setError(error,
                     L"The deflate stream uses a reserved block type.");
            return false;
        }
    }
    return true;
}

}  // namespace kiki::native::zip::detail
