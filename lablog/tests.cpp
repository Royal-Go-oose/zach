#include "check.hpp"
#include "format.hpp"
#include <fstream>
#include <map>
#include <sstream>
using namespace lablog;
using testing::temp_dir;
namespace fs = std::filesystem;
static std::string bytes(const std::string& hex) {
    std::istringstream in(hex);
    unsigned x;
    std::string s;
    while (in >> std::hex >> x)
        s += char(x);
    return s;
}
static std::string load(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    CHECK(in.good());
    return {std::istreambuf_iterator<char>(in), {}};
}
static void save(const fs::path& path, const std::string& s) {
    std::ofstream out(path, std::ios::binary);
    out.write(s.data(), s.size());
    out.close();
    CHECK(out.good());
}
static const auto header_bytes = bytes("4C 41 42 4C 01 00 00 00 00 00 00 00 00 00 00 00");
static const auto sample =
    bytes("0F 00 00 00 32 A1 00 4C 01 02 00 00 00 74 31 01 00 00 00 2A 00 00 00 00");
static const auto removed = bytes("07 00 00 00 33 76 39 F0 02 02 00 00 00 74 31 00");
TEST(fletcher_odd) {
    CHECK(fletcher32("abcde") == 0xf04fc729);
}
TEST(fletcher_six) {
    // Words 6261, 6463, 6665. The published low word 2F2A differs by 0200.
    CHECK(fletcher32("abcdef") == 0x56502d2a);
    CHECK(fletcher32("abcdef") != 0x56502f2a);
}
TEST(fletcher_eight) {
    CHECK(fletcher32("abcdefgh") == 0xebe19591);
}
TEST(payload_only) {
    CHECK(fletcher32(std::string_view(sample).substr(8, 15)) == 0x4c00a132);
    CHECK(fletcher32(sample) != 0x4c00a132);
}
TEST(padding) {
    auto r = sample;
    CHECK(disk::u32(r, 0) == 15);
    CHECK(r.size() == 24);
    CHECK(r.back() == 0);
    r.back() = 1;
    CHECK(disk::decode(r, 16).value == value_t{42});
}
TEST(signed_vector) {
    value_t a{INT32_MIN, -1, 0, INT32_MAX};
    auto item = disk::decode(disk::encode("метка", &a), 16);
    CHECK(item.key == "метка");
    CHECK(item.value == a);
    THROWS(error, disk::encode("\xc0\x80", &a));
}
