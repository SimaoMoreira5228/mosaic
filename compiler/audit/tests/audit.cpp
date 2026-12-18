#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "audit.hpp"

namespace mosaic::audit {

namespace {

void put16(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint16_t value) {
    bytes[at] = static_cast<std::uint8_t>(value & 0xffU);
    bytes[at + 1] = static_cast<std::uint8_t>((value >> 8) & 0xffU);
}

void put32(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        bytes[at + static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>((value >> (i * 8)) & 0xffU);
    }
}

void put64(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) {
        bytes[at + static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>((value >> (i * 8)) & 0xffU);
    }
}

std::filesystem::path write_temp(const std::string& name, const std::vector<std::uint8_t>& bytes) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("mosaic_audit_" + name);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(
        reinterpret_cast<const char*>(bytes.data()),
        static_cast<std::streamsize>(bytes.size())
    );
    return path;
}

std::vector<std::uint8_t> minimal_elf64(std::uint16_t machine) {
    std::vector<std::uint8_t> bytes(64, 0);
    bytes[0] = 0x7f;
    bytes[1] = 'E';
    bytes[2] = 'L';
    bytes[3] = 'F';
    bytes[4] = 2;
    bytes[5] = 1;
    bytes[6] = 1;
    put16(bytes, 16, 2);
    put16(bytes, 18, machine);
    put16(bytes, 52, 64);
    put16(bytes, 54, 56);
    put16(bytes, 58, 64);
    return bytes;
}

}

TEST(Audit, ReadsElfArchitectureAndFormat) {
    const auto path = write_temp("elf", minimal_elf64(183));
    std::string error;
    const auto info = inspect_file(path.string(), error);
    ASSERT_TRUE(info.has_value()) << error;
    EXPECT_EQ(info->format, "elf-exec");
    EXPECT_EQ(info->arch, "aarch64");
    std::filesystem::remove(path);
}

TEST(Audit, ReadsPeArchitectureAndSubsystem) {
    std::vector<std::uint8_t> bytes(0x200, 0);
    bytes[0] = 'M';
    bytes[1] = 'Z';
    put32(bytes, 0x3c, 0x80);
    bytes[0x80] = 'P';
    bytes[0x81] = 'E';
    put16(bytes, 0x84, 0x8664);
    put16(bytes, 0x86, 1);
    put16(bytes, 0x94, 240);
    put16(bytes, 0x80 + 24, 0x20b);
    put16(bytes, 0x80 + 24 + 68, 3);
    const auto path = write_temp("pe", bytes);
    std::string error;
    const auto info = inspect_file(path.string(), error);
    ASSERT_TRUE(info.has_value()) << error;
    EXPECT_EQ(info->format, "pe");
    EXPECT_EQ(info->arch, "x86_64");
    EXPECT_EQ(info->subsystem, "console");
    std::filesystem::remove(path);
}

TEST(Audit, ReadsMachOArchitectureAndMinimumOs) {
    std::vector<std::uint8_t> bytes(64, 0);
    put32(bytes, 0, 0xfeedfacfU);
    put32(bytes, 4, 0x0100000cU);
    put32(bytes, 16, 1);
    put32(bytes, 32, 0x32);
    put32(bytes, 36, 24);
    put32(bytes, 40, 1);
    put32(bytes, 44, (13U << 16) | (2U << 8));
    const auto path = write_temp("macho", bytes);
    std::string error;
    const auto info = inspect_file(path.string(), error);
    ASSERT_TRUE(info.has_value()) << error;
    EXPECT_EQ(info->format, "macho");
    EXPECT_EQ(info->arch, "aarch64");
    ASSERT_TRUE(info->min_os.has_value());
    EXPECT_EQ(*info->min_os, "13.2.0");
    std::filesystem::remove(path);
}

TEST(Audit, ReadsElfNeededFromDynamicStringTable) {
    std::vector<std::uint8_t> bytes(0x400, 0);
    bytes[0] = 0x7f;
    bytes[1] = 'E';
    bytes[2] = 'L';
    bytes[3] = 'F';
    bytes[4] = 2;
    bytes[5] = 1;
    bytes[6] = 1;
    put16(bytes, 16, 2);
    put16(bytes, 18, 62);
    put64(bytes, 32, 64);
    put16(bytes, 54, 56);
    put16(bytes, 56, 2);
    put16(bytes, 58, 64);

    put32(bytes, 64, 1);
    put64(bytes, 64 + 8, 0);
    put64(bytes, 64 + 16, 0);
    put64(bytes, 64 + 32, bytes.size());
    put64(bytes, 64 + 40, bytes.size());

    put32(bytes, 120, 2);
    put64(bytes, 120 + 8, 0x200);
    put64(bytes, 120 + 32, 48);

    put64(bytes, 0x200, 1);
    put64(bytes, 0x208, 0);
    put64(bytes, 0x210, 5);
    put64(bytes, 0x218, 0x300);
    put64(bytes, 0x220, 0);

    const std::string name = "libc.so.6";
    std::copy(name.begin(), name.end(), bytes.begin() + 0x300);

    const auto path = write_temp("elf_needed", bytes);
    std::string error;
    const auto info = inspect_file(path.string(), error);
    ASSERT_TRUE(info.has_value()) << error;
    ASSERT_EQ(info->needed.size(), 1U);
    EXPECT_EQ(info->needed[0], "libc.so.6");
    std::filesystem::remove(path);
}

}
