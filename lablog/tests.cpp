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

TEST(control_seq_1) {
    temp_dir d;
    logger l(d.path);
    l.record("t1", {42});
    CHECK(load(d.path / "journal.bin") == header_bytes + sample);
}
TEST(control_seq_2) {
    temp_dir d;
    {
        logger l(d.path);
        l.record("t1", {42});
        l.erase("t1");
    }
    CHECK(load(d.path / "journal.bin") == header_bytes + sample + removed);
    CHECK(!logger(d.path).read("t1"));
}
TEST(crud) {
    temp_dir d;
    logger l(d.path);
    CHECK(!l.read("a"));
    CHECK(!l.erase("a"));
    CHECK(!l.record("a", {1}));
    CHECK(l.record("a", {2}) == value_t{1});
    CHECK(l.read("a") == value_t{2});
    CHECK(l.erase("a") == value_t{2});
    CHECK(!l.erase("a"));
    CHECK(!l.size());
}
TEST(live_size) {
    temp_dir d;
    logger l(d.path);
    l.record("a", {});
    l.record("b", {});
    CHECK(l.size() == 2);
    l.erase("a");
    CHECK(l.size() == 1);
    l.record("b", {1});
    CHECK(l.size() == 1);
}
TEST(tombstone) {
    temp_dir d;
    {
        logger l(d.path);
        l.record("a", {1});
        l.record("b", {2});
        l.erase("b");
    }
    logger l(d.path);
    CHECK(l.read("a") == value_t{1});
    CHECK(!l.read("b"));
    CHECK(l.size() == 1);
}
template <class Range> static auto names(const Range& r) {
    std::vector<std::string> out;
    for (const auto& [key, v] : r) {
        CHECK(v.has_value());
        out.push_back(key);
    }
    return out;
}
TEST(sorted_walk) {
    temp_dir d;
    logger l(d.path);
    for (auto k : {"я", "x", "а", "b"})
        l.record(k, {});
    CHECK(names(l) == std::vector<std::string>{"b", "x", "а", "я"});
}
TEST(prefix) {
    temp_dir d;
    logger l(d.path);
    for (auto k : {"ab", "a", "aa", "b"})
        l.record(k, {1});
    CHECK(names(l.prefix("a")) == std::vector<std::string>{"a", "aa", "ab"});
    CHECK(names(l.prefix("aa")) == std::vector<std::string>{"aa"});
    CHECK(names(l.prefix("abs")).empty());
    CHECK(names(l.prefix("")) == names(l));
}
TEST(iterator_snapshot) {
    temp_dir d;
    logger l(d.path);
    l.record("a", {1});
    l.record("b", {2});
    auto it = l.begin();
    l.erase("a");
    l.record("c", {3});
    l.record("b", {4});
    CHECK((*it).first == "a" && !(*it).second);
    ++it;
    CHECK((*it).second == value_t{4});
    ++it;
    CHECK(it == l.end());
}
TEST(unknown_format) {
    temp_dir d;
    auto h = header_bytes;
    h[4] = 2;
    save(d.path / "journal.bin", h);
    auto e = THROWS(unknown_version, logger(d.path));
    CHECK(e.offset == 4);
}
TEST(empty_file) {
    temp_dir d;
    save(d.path / "journal.bin", "");
    logger l(d.path);
    CHECK(!l.size());
    CHECK(load(d.path / "journal.bin") == header_bytes);
}
TEST(torn_tail) {
    temp_dir d;
    auto path = d.path / "journal.bin";
    auto raw = header_bytes + sample + removed;
    for (auto cut : {1, 8, 17}) {
        save(path, raw.substr(0, raw.size() - cut));
        {
            logger l(d.path);
            CHECK(l.read("t1").has_value() == (cut < 17));
            CHECK(l.journal_size() == (cut < 17 ? 40 : 16));
            CHECK(l.recovery().problem == recovery_report::issue::short_tail);
            l.record("after", {7});
        }
        CHECK(logger(d.path).read("after") == value_t{7});
    }
}
TEST(damaged_middle) {
    temp_dir d;
    auto broken = removed;
    broken[9] ^= 1;
    save(d.path / "journal.bin", header_bytes + sample + broken + removed);
    logger l(d.path);
    CHECK(l.read("t1") == value_t{42});
    auto r = l.recovery();
    CHECK(r.problem == recovery_report::issue::bad_record);
    CHECK(r.offset == 40);
    CHECK(r.discarded == 32);
    CHECK(l.journal_size() == 40);
}
TEST(random_files) {
    temp_dir d;
    for (int seed = 0; seed < 100; ++seed) {
        std::mt19937 rng(seed);
        std::string s(100, 0);
        for (auto& c : s)
            c = char(rng());
        save(d.path / "journal.bin", s);
        THROWS(corrupt_error, logger(d.path));
        save(d.path / "journal.bin", header_bytes + s);
        logger l(d.path);
        CHECK(l.size() == 0);
    }
}
TEST(summary_roundtrip) {
    temp_dir d;
    {
        logger l(d.path);
        for (int i = 99; i >= 0; --i)
            l.record(std::to_string(i), {i});
        l.summary();
        CHECK(fs::exists(d.path / "summary.bin"));
        CHECK(l.journal_size() == 16);
    }
    logger l(d.path);
    CHECK(l.size() == 100);
    for (int i = 0; i < 100; ++i)
        CHECK(l.read(std::to_string(i)) == value_t{i});
}
TEST(layered_recovery) {
    temp_dir d;
    {
        logger l(d.path);
        l.record("a", {0});
        l.record("b", {1});
        l.summary();
        l.erase("a");
        l.record("b", {2});
    }
    {
        logger l(d.path);
        CHECK(!l.read("a"));
        CHECK(l.read("b") == value_t{2});
        l.compact();
    }
    CHECK(!logger(d.path).read("a"));
}
TEST(trigger_64k) {
    temp_dir d;
    {
        logger l(d.path);
        l.record("t1", value_t(16370, 5));
        CHECK(l.journal_size() == 65520);
        l.erase("t1");
        CHECK(l.journal_size() == 16);
        CHECK(load(d.path / "summary.bin") == header_bytes);
    }
    CHECK(!logger(d.path).size());
}
TEST(eviction_disk) {
    temp_dir d;
    config c;
    c.ram_limit = 4;
    logger l(d.path, c);
    l.record("a", {1});
    l.record("b", {2});
    CHECK(!l.cached("a"));
    CHECK(l.size() == 2);
    CHECK(l.read("a") == value_t{1});
    CHECK(l.cached("a"));
    l.record("x", {1, 2});
    CHECK(!l.cached("x"));
    CHECK(l.read("x") == value_t{1, 2});
}
TEST(lru) {
    temp_dir d;
    config c;
    c.ram_limit = 8;
    logger l(d.path, c);
    l.record("a", {1});
    l.record("b", {2});
    l.read("a");
    l.record("c", {3});
    CHECK(l.cached("a"));
    CHECK(!l.cached("b"));
    CHECK(l.cached("c"));
}
TEST(io_unavailable) {
    temp_dir d;
    auto e = THROWS(io_error, logger(d.path / "absent"));
    CHECK(e.code == ENOENT);
}
TEST(error_types) {
    CHECK(std::is_base_of_v<error, corrupt_error>);
    CHECK(std::is_base_of_v<error, io_error>);
    CHECK(std::is_base_of_v<corrupt_error, unknown_version>);
    CHECK(std::is_base_of_v<std::exception, error>);
}
TEST(sync_policy) {
    temp_dir d;
    int calls = 0;
    config c;
    c.checkpoint = [&](phase p) {
        if (p == phase::after_sync)
            ++calls;
    };
    logger l(d.path, c);
    l.record("a", {1});
    CHECK(calls == 1);
    l.erase("a");
    CHECK(calls == 2);
}
TEST(atomic_summary) {
    temp_dir d;
    {
        logger l(d.path);
        l.record("t1", {42});
        l.summary();
    }
    config c;
    c.checkpoint = [](phase p) {
        if (p == phase::summary_synced)
            throw io_error("stop", EIO);
    };
    {
        logger l(d.path, c);
        l.record("x", {3});
        THROWS(io_error, l.summary());
        CHECK(load(d.path / "summary.bin") == header_bytes + sample);
        CHECK(l.journal_size() > 16);
    }
    CHECK(logger(d.path).read("x") == value_t{3});
}
TEST(replay_order) {
    temp_dir d;
    save(d.path / "journal.bin", header_bytes + sample + removed + sample);
    logger l(d.path);
    CHECK(l.read("t1") == value_t{42});
    CHECK(l.size() == 1);
}
TEST(crash_injection) {
    for (auto stage : {phase::partial, phase::before_sync, phase::after_sync}) {
        temp_dir d;
        {
            logger l(d.path);
            l.record("t1", {17});
        }
        config c;
        if (stage == phase::partial)
            c.cut_after = sample.size() / 2;
        c.checkpoint = [&](phase p) {
            if (p == stage)
                throw io_error("power loss", EIO);
        };
        {
            logger l(d.path, c);
            THROWS(io_error, l.record("t1", {42}));
            if (stage != phase::after_sync) {
                CHECK(l.read("t1") == value_t{17});
                CHECK(l.journal_size() == 40);
            }
        }
        logger l(d.path);
        CHECK(l.size() == 1);
        CHECK(l.read("t1") == value_t{stage == phase::after_sync ? 42 : 17});
    }
}
TEST(summary_corruption) {
    temp_dir d;
    save(d.path / "summary.bin", header_bytes + sample.substr(0, 20));
    THROWS(corrupt_error, logger(d.path));
}
TEST(oracle_map) {
    for (unsigned seed : {3, 17, 101}) {
        temp_dir d;
        std::mt19937 rng(seed);
        std::map<label_t, value_t> ref;
        auto compare = [&](const logger& l) {
            CHECK(l.size() == ref.size());
            auto it = ref.begin();
            for (auto [k, v] : l) {
                CHECK(it != ref.end());
                CHECK(k == it->first);
                CHECK(v == it->second);
                ++it;
            }
            CHECK(it == ref.end());
        };
        {
            logger l(d.path);
            for (int i = 0; i < 2000; ++i) {
                auto key = std::to_string(rng() % 43);
                auto lookup = [&]() -> result {
                    if (ref.contains(key))
                        return ref.at(key);
                    return {};
                };
                auto old = lookup();
                switch (rng() % 3) {
                case 0: {
                    value_t v{i, -i};
                    CHECK(l.record(key, v) == old);
                    ref[key] = v;
                    break;
                }
                case 1:
                    CHECK(l.erase(key) == old);
                    ref.erase(key);
                    break;
                default:
                    CHECK(l.read(key) == old);
                }
                CHECK(l.read(key) == lookup());
                compare(l);
            }
        }
        compare(logger(d.path));
    }
}

TEST(summary_temp_ownership) {
    temp_dir d;
    save(d.path / "summary.tmp", "unrelated");
    logger log(d.path);
    log.record("a", {1});
    log.compact();
    CHECK(load(d.path / "summary.tmp") == "unrelated");
    CHECK(log.read("a") == value_t{1});
}
TEST(forged_lengths) {
    temp_dir d;
    auto path = d.path / "journal.bin";
    for (auto raw : {bytes("ff ff ff ff 00 00 00 00"), bytes("01 00 00 00 00 00 00 00")}) {
        save(path, header_bytes + sample + raw);
        logger l(d.path);
        CHECK(l.recovery().problem == recovery_report::issue::bad_record);
        CHECK(l.read("t1") == value_t{42});
    }
    auto r = sample;
    for (int i = 15; i <= 18; ++i)
        r[i] = char(255);
    auto checksum = fletcher32(std::string_view(r).substr(8, 15));
    for (unsigned i = 0; i < 4; ++i)
        r[4 + i] = char(checksum >> (8 * i));
    THROWS(corrupt_error, disk::decode(r, 16));
}
