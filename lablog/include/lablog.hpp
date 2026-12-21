#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lablog {
using label_t = std::string;
using value_t = std::vector<std::int32_t>;
using result = std::optional<value_t>;
struct error : std::runtime_error {
    using runtime_error::runtime_error;
};
struct io_error : error {
    int code;
    io_error(std::string action, int number);
};
struct corrupt_error : error {
    std::uint64_t offset;
    corrupt_error(std::uint64_t offset, const std::string& reason);
};
struct unknown_version : corrupt_error {
    using corrupt_error::corrupt_error;
};
std::uint32_t fletcher32(std::string_view s);
enum class phase { partial, before_sync, after_sync, summary_synced };
struct config {
    std::size_t ram_limit = 1024 * 1024;
    std::function<void(phase)> checkpoint;
    std::optional<std::size_t> cut_after;
};
struct recovery_report {
    enum class issue { none, short_tail, bad_record };
    issue problem = issue::none;
    std::uint64_t offset = 0, discarded = 0;
};
class logger {
    struct storage;
    std::unique_ptr<storage> db;
    using labels = std::vector<label_t>;
    using snapshot = std::shared_ptr<const labels>;
    result mutate(const label_t&, const value_t*);

  public:
    explicit logger(std::filesystem::path dir, config cfg = {});
    ~logger();
    logger(const logger&) = delete;
    logger& operator=(const logger&) = delete;
    result record(const label_t& key, const value_t& value);
    result read(const label_t& key) const;
    result erase(const label_t& key);
    std::size_t size() const;
    std::uint64_t journal_size() const;
    recovery_report recovery() const;
    bool cached(const label_t& key) const;
    void summary();
    void compact();
    class iterator {
        const logger* owner = nullptr;
        snapshot keys;
        std::size_t pos = 0;
        bool at_end() const { return !keys || pos == keys->size(); }

      public:
        using iterator_category = std::input_iterator_tag;
        using difference_type = std::ptrdiff_t;
        using value_type = std::pair<label_t, result>;
        using reference = value_type;
        using pointer = void;
        iterator() = default;
        iterator(const logger* l, snapshot names) : owner(l), keys(std::move(names)) {}
        value_type operator*() const;
        iterator& operator++() {
            if (!at_end())
                ++pos;
            return *this;
        }
        iterator operator++(int) {
            auto old = *this;
            ++*this;
            return old;
        }
        bool operator==(const iterator& rhs) const;
    };
    struct range {
        iterator first;
        iterator begin() const { return first; }
        iterator end() const { return {}; }
    };
    iterator begin() const;
    iterator end() const { return {}; }
    range prefix(const std::string& start) const;
};
} // namespace lablog
