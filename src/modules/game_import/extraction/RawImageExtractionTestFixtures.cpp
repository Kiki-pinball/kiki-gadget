#include "RawImageExtraction.h"
#include "RawImageExtractionTestSupport.h"
#include "../encryption/Crypto.h"

#include <cstring>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::native::extract::test_support {

void makeInode(std::vector<std::uint8_t> *bytes, size_t partition,
               std::uint32_t number, std::uint16_t mode, std::uint32_t size,
               std::uint32_t block) {
    const size_t offset = partition + 5 * 1024 + (number - 1) * 128;
    put16(bytes, offset, mode);
    put32(bytes, offset + 4, size);
    put32(bytes, offset + 40, block);
}

void dirent(std::vector<std::uint8_t> *bytes, size_t offset,
            std::uint32_t child, std::uint16_t record, std::uint8_t type,
            const std::string &name) {
    put32(bytes, offset, child);
    put16(bytes, offset + 4, record);
    (*bytes)[offset + 6] = static_cast<std::uint8_t>(name.size());
    (*bytes)[offset + 7] = type;
    std::copy(name.begin(), name.end(), bytes->begin() + offset + 8);
}

void superblock(std::vector<std::uint8_t> *bytes, size_t partition,
                const char *label) {
    const size_t super = partition + 1024;
    put32(bytes, super, 16);
    put32(bytes, super + 4, 16);
    put32(bytes, super + 20, 1);
    put32(bytes, super + 40, 16);
    put16(bytes, super + 56, 0xef53);
    put16(bytes, super + 88, 128);
    std::copy(label, label + std::min<size_t>(strlen(label), 16),
              bytes->begin() + super + 120);
    put32(bytes, partition + 2 * 1024 + 8, 5);
}

void rootFilesystem(std::vector<std::uint8_t> *bytes, size_t partition) {
    superblock(bytes, partition, "rootfs");
    makeInode(bytes, partition, 2, 0040755, 1024, 7);
    makeInode(bytes, partition, 12, 0040755, 1024, 8);
    makeInode(bytes, partition, 13, 0040755, 1024, 9);
    size_t root = partition + 7 * 1024;
    dirent(bytes, root, 2, 12, 2, ".");
    dirent(bytes, root + 12, 2, 12, 2, "..");
    dirent(bytes, root + 24, 12, 1000, 2, "etc");
    size_t etc = partition + 8 * 1024;
    dirent(bytes, etc, 12, 12, 2, ".");
    dirent(bytes, etc + 12, 2, 12, 2, "..");
    dirent(bytes, etc + 24, 13, 1000, 2, "init.d");
    size_t init = partition + 9 * 1024;
    dirent(bytes, init, 13, 12, 2, ".");
    dirent(bytes, init + 12, 12, 1012, 2, "..");
}

namespace {

// The smallest package index parseSidx accepts: the 48-byte fixed header
// naming a venom_le 0.85.0 GAME package with zero records, closed by an
// empty FEND chunk (layout documented by SidxParsing.cpp).
std::vector<std::uint8_t> gameSidx() {
    std::vector<std::uint8_t> bytes(64, 0);
    std::copy_n("SIDX", 4, bytes.begin());
    put32(&bytes, 4, 56);
    std::copy_n("venom_le", 8, bytes.begin() + 8);
    bytes[8 + 33] = 85;  // version 0.85.0
    bytes[8 + 35] = 2;   // packageType GAME
    std::copy_n("FEND", 4, bytes.begin() + 56);
    return bytes;
}

}  // namespace

void gameFilesystem(std::vector<std::uint8_t> *bytes, size_t partition) {
    superblock(bytes, partition, "game-data");
    makeInode(bytes, partition, 2, 0040755, 1024, 7);
    makeInode(bytes, partition, 12, 0040755, 1024, 8);
    makeInode(bytes, partition, 13, 0100755, 13, 9);
    makeInode(bytes, partition, 14, 0040755, 1024, 10);
    makeInode(bytes, partition, 15, 0040755, 1024, 11);
    size_t root = partition + 7 * 1024;
    dirent(bytes, root, 2, 12, 2, ".");
    dirent(bytes, root + 12, 2, 12, 2, "..");
    dirent(bytes, root + 24, 12, 20, 2, "venom_le");
    dirent(bytes, root + 44, 14, 980, 2, "spk");
    size_t game = partition + 8 * 1024;
    dirent(bytes, game, 12, 12, 2, ".");
    dirent(bytes, game + 12, 2, 12, 2, "..");
    dirent(bytes, game + 24, 13, 1000, 1, "game");
    std::copy_n("synthetic elf", 13, bytes->begin() + partition + 9 * 1024);
    size_t spk = partition + 10 * 1024;
    dirent(bytes, spk, 14, 12, 2, ".");
    dirent(bytes, spk + 12, 2, 12, 2, "..");
    dirent(bytes, spk + 24, 15, 1000, 2, "index");
    size_t index = partition + 11 * 1024;
    dirent(bytes, index, 15, 12, 2, ".");
    dirent(bytes, index + 12, 14, 12, 2, "..");
    dirent(bytes, index + 24, 16, 1000, 1, "venom_le-0_85_0.sidx");
    const std::vector<std::uint8_t> sidx = gameSidx();
    makeInode(bytes, partition, 16, 0100644,
              static_cast<std::uint32_t>(sidx.size()), 12);
    std::copy(sidx.begin(), sidx.end(),
              bytes->begin() + partition + 12 * 1024);
}

void setFat12(std::vector<std::uint8_t> *bytes, size_t fat,
              std::uint16_t cluster, std::uint16_t value) {
    const size_t offset = fat + cluster + cluster / 2;
    if (cluster & 1) {
        (*bytes)[offset] = static_cast<std::uint8_t>(
            ((*bytes)[offset] & 0x0f) | (value << 4));
        (*bytes)[offset + 1] = static_cast<std::uint8_t>(value >> 4);
    } else {
        (*bytes)[offset] = static_cast<std::uint8_t>(value);
        (*bytes)[offset + 1] = static_cast<std::uint8_t>(
            ((*bytes)[offset + 1] & 0xf0) | ((value >> 8) & 0x0f));
    }
}

void bootFilesystem(std::vector<std::uint8_t> *bytes, size_t partition) {
    constexpr std::uint16_t sectors = 10;
    put16(bytes, partition + 11, 512);
    (*bytes)[partition + 13] = 1;
    put16(bytes, partition + 14, 1);
    (*bytes)[partition + 16] = 1;
    put16(bytes, partition + 17, 16);
    put16(bytes, partition + 19, sectors);
    (*bytes)[partition + 21] = 0xf8;
    put16(bytes, partition + 22, 1);
    (*bytes)[partition + 510] = 0x55;
    (*bytes)[partition + 511] = 0xaa;
    const size_t fat = partition + 512;
    (*bytes)[fat] = 0xf8;
    (*bytes)[fat + 1] = 0xff;
    (*bytes)[fat + 2] = 0xff;
    setFat12(bytes, fat, 2, 0xfff);
    const size_t root = partition + 2 * 512;
    const char name[11] = {'Z','I','M','A','G','E',' ',' ',' ',' ',' '};
    std::copy(std::begin(name), std::end(name), bytes->begin() + root);
    (*bytes)[root + 11] = 0x20;
    put16(bytes, root + 26, 2);
    put32(bytes, root + 28, 6);
    std::copy_n("kernel", 6, bytes->begin() + partition + 3 * 512);
}

std::string read(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}

std::uint32_t crc32(const std::vector<std::uint8_t> &input) {
    std::uint32_t crc = 0xffffffffU;
    for (std::uint8_t byte : input) {
        crc ^= byte;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = crc & 1 ? 0xedb88320U ^ (crc >> 1) : crc >> 1;
    }
    return crc ^ 0xffffffffU;
}

std::vector<std::uint8_t> storedZip(const std::vector<std::uint8_t> &payload) {
    const std::string name = "release/image.raw";
    const std::uint32_t checksum = crc32(payload);
    std::vector<std::uint8_t> bytes;
    auto append16 = [&](std::uint16_t value) {
        bytes.push_back(static_cast<std::uint8_t>(value));
        bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    };
    auto append32 = [&](std::uint32_t value) {
        for (unsigned index = 0; index < 4; ++index)
            bytes.push_back(static_cast<std::uint8_t>(value >> (index * 8)));
    };
    append32(0x04034b50); append16(20); append16(0); append16(0);
    append16(0); append16(0); append32(checksum);
    append32(static_cast<std::uint32_t>(payload.size()));
    append32(static_cast<std::uint32_t>(payload.size()));
    append16(static_cast<std::uint16_t>(name.size())); append16(0);
    bytes.insert(bytes.end(), name.begin(), name.end());
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    const std::uint32_t centralOffset = static_cast<std::uint32_t>(bytes.size());
    append32(0x02014b50); append16(20); append16(20); append16(0);
    append16(0); append16(0); append16(0); append32(checksum);
    append32(static_cast<std::uint32_t>(payload.size()));
    append32(static_cast<std::uint32_t>(payload.size()));
    append16(static_cast<std::uint16_t>(name.size()));
    append16(0); append16(0); append16(0); append16(0);
    append32(0); append32(0);
    bytes.insert(bytes.end(), name.begin(), name.end());
    const std::uint32_t centralBytes =
        static_cast<std::uint32_t>(bytes.size()) - centralOffset;
    append32(0x06054b50); append16(0); append16(0); append16(1); append16(1);
    append32(centralBytes); append32(centralOffset); append16(0);
    return bytes;
}

}  // namespace kiki::native::extract::test_support
