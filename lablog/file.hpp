#pragma once
#include "format.hpp"
#include <fcntl.h>

namespace lablog::disk {
class file {
    int fd = -1;

  public:
    file() = default;
    static file temporary(std::string& path_template);
    file(const std::filesystem::path&, int flags);
    file(const file&) = delete;
    file& operator=(const file&) = delete;
    file(file&& other) noexcept;
    file& operator=(file&& other) noexcept;
    ~file();
    std::uint64_t size() const;
    std::string read(std::uint64_t at, std::size_t n) const;
    void write(std::uint64_t at, std::string_view bytes);
    void truncate(std::uint64_t n);
    void sync() const;
    void check_header() const;
};
struct location {
    bool summary;
    std::uint64_t at;
    std::size_t length;
};
using visitor = std::function<void(const entry&, location)>;
recovery_report scan(file&, bool summary, const visitor& apply);
void rename_file(const std::filesystem::path& from, const std::filesystem::path& to);
} // namespace lablog::disk
