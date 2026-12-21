#include "format.hpp"
#include <bit>
#include <system_error>
namespace lablog {
io_error::io_error(std::string action, int number)
    : error(action + ": " + std::generic_category().message(number)), code(number) {
}
corrupt_error::corrupt_error(std::uint64_t at, const std::string& why)
    : error(why + " at " + std::to_string(at)), offset(at) {
}
std::uint32_t fletcher32(std::string_view s) {
    std::uint32_t a = 0, b = 0;
    for (std::size_t i = 0; i < s.size(); i += 2) {
        unsigned word = static_cast<unsigned char>(s[i]);
        if (i + 1 < s.size())
            word |= static_cast<unsigned char>(s[i + 1]) << 8;
        a = (a + word) % 65535;
        b = (b + a) % 65535;
    }
    return b << 16 | a;
}
namespace disk {
bool valid_utf8(std::string_view s) {
    for (std::size_t i = 0; i < s.size();) {
        auto first = static_cast<unsigned char>(s[i++]);
        if (first < 128)
            continue;
        if (first < 194 || first > 244)
            return false;
        int n = first < 224 ? 1 : first < 240 ? 2 : 3;
        unsigned cp = first & (0x3f >> n);
        for (int j = 0; j < n; ++j) {
            if (i == s.size() || (s[i] & 0xc0) != 0x80)
                return false;
            cp = (cp << 6) | (s[i++] & 0x3f);
        }
        if ((n == 2 && cp < 2048) || (n == 3 && cp < 65536) || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff))
            return false;
    }
    return true;
}
std::uint32_t u32(std::string_view s, std::size_t pos) {
    std::uint32_t x = 0;
    for (unsigned i = 0; i < 4; ++i)
        x |= std::uint32_t(static_cast<unsigned char>(s[pos + i])) << (8 * i);
    return x;
}
static void put(std::string& out, std::uint32_t v) {
    for (unsigned i = 0; i < 4; ++i)
        out += char((v >> (8 * i)) & 255);
}
std::size_t span(std::size_t n) {
    return 8 + ((n + 7) / 8) * 8;
}
std::string encode(const label_t& key, const value_t* value) {
    if (!valid_utf8(key))
        throw error("invalid UTF-8 label");
    if (key.size() > max_payload - 9 ||
        (value && value->size() > (max_payload - 9 - key.size()) / 4))
        throw error("record too large");
    std::string p(1, value ? 1 : 2);
    put(p, key.size());
    p += key;
    if (value) {
        put(p, value->size());
        for (auto v : *value)
            put(p, std::bit_cast<std::uint32_t>(v));
    }
    std::string out;
    put(out, p.size());
    put(out, fletcher32(p));
    out += p;
    out.resize(span(p.size()), 0);
    return out;
}
entry decode(std::string_view raw, std::uint64_t off) {
    if (raw.size() < 8)
        throw corrupt_error(off, "short record");
    auto n = u32(raw, 0);
    if (n < 5 || n > max_payload || raw.size() != span(n))
        throw corrupt_error(off, "length");
    auto p = raw.substr(8, n);
    if (fletcher32(p) != u32(raw, 4))
        throw corrupt_error(off, "checksum");
    auto len = u32(p, 1);
    if (len > p.size() - 5 || !valid_utf8(p.substr(5, len)))
        throw corrupt_error(off, "label");
    entry item{std::string(p.substr(5, len)), {}};
    auto data = p.substr(5 + len);
    if (p[0] == 2 && data.empty())
        return item;
    if (p[0] != 1 || data.size() < 4 || (data.size() - 4) % 4 ||
        u32(data, 0) != (data.size() - 4) / 4)
        throw corrupt_error(off, "operation or vector");
    item.value.emplace();
    item.value->reserve((data.size() - 4) / 4);
    for (std::size_t j = 4; j < data.size(); j += 4)
        item.value->push_back(std::bit_cast<std::int32_t>(u32(data, j)));
    return item;
}
} // namespace disk
} // namespace lablog
