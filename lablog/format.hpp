#pragma once
#include "lablog.hpp"

namespace lablog::disk {
constexpr std::string_view header{"LABL\x01\0\0\0\0\0\0\0\0\0\0\0", 16};
constexpr std::uint32_t max_payload = 64 * 1024 * 1024;
struct entry {
    label_t key;
    result value;
};
bool valid_utf8(std::string_view bytes);
std::uint32_t u32(std::string_view s, std::size_t at);
std::size_t span(std::size_t payload);
std::string encode(const label_t& key, const value_t* value);
entry decode(std::string_view bytes, std::uint64_t offset);
} // namespace lablog::disk
