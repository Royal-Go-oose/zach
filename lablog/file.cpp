#include "file.hpp"
#include <cerrno>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

namespace lablog::disk {
namespace {
[[noreturn]] void fail(const char* name) {
    int n = errno;
    throw io_error(name, n);
}
} // namespace
file::file(const std::filesystem::path& path, int flags) {
    fd = ::open(path.c_str(), flags | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd < 0)
        fail("open");
    struct stat st{};
    if (::fstat(fd, &st) < 0 || (!(flags & O_DIRECTORY) && !S_ISREG(st.st_mode))) {
        ::close(fd);
        throw io_error("invalid file", EINVAL);
    }
}
file file::temporary(std::string& path_template) {
    file result;
    result.fd = ::mkostemp(path_template.data(), O_CLOEXEC);
    if (result.fd < 0)
        fail("mkostemp");
    return result;
}
file::~file() {
    if (fd >= 0)
        ::close(fd);
}
file::file(file&& other) noexcept : fd(std::exchange(other.fd, -1)) {
}
file& file::operator=(file&& other) noexcept {
    std::swap(fd, other.fd);
    return *this;
}
std::uint64_t file::size() const {
    struct stat st{};
    if (::fstat(fd, &st) < 0)
        fail("stat");
    return st.st_size;
}
std::string file::read(std::uint64_t at, std::size_t n) const {
    std::string out(n, 0);
    std::size_t pos = 0;
    while (pos < n) {
        auto count = ::pread(fd, out.data() + pos, n - pos, at + pos);
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0)
            fail("pread");
        if (!count)
            throw corrupt_error(at + pos, "unexpected EOF");
        pos += count;
    }
    return out;
}
void file::write(std::uint64_t at, std::string_view s) {
    while (!s.empty()) {
        auto count = ::pwrite(fd, s.data(), s.size(), at);
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0)
            fail("pwrite");
        if (!count)
            throw io_error("empty write", EIO);
        s.remove_prefix(count);
        at += count;
    }
}
void file::sync() const {
    while (::fsync(fd) < 0)
        if (errno != EINTR)
            fail("fsync");
}
void file::truncate(std::uint64_t n) {
    if (::ftruncate(fd, n) < 0)
        fail("truncate");
    sync();
}
void file::check_header() const {
    if (size() < header.size())
        throw corrupt_error(0, "short header");
    auto h = read(0, header.size());
    if (!h.starts_with("LABL"))
        throw corrupt_error(0, "magic");
    if (u32(h, 4) != 1)
        throw unknown_version(4, "version");
    if (h != header)
        throw corrupt_error(8, "reserved bytes");
}
void rename_file(const std::filesystem::path& a, const std::filesystem::path& b) {
    if (::rename(a.c_str(), b.c_str()) < 0)
        fail("rename");
}
recovery_report scan(file& f, bool summary, const visitor& apply) {
    f.check_header();
    auto end = f.size();
    std::uint64_t at = header.size();
    using issue = recovery_report::issue;
    issue problem = issue::none;
    while (at < end) {
        if (end - at < 8) {
            problem = issue::short_tail;
            break;
        }
        auto len = u32(f.read(at, 4), 0);
        if (len < 5 || len > max_payload) {
            problem = issue::bad_record;
            break;
        }
        auto n = span(len);
        if (n > end - at) {
            problem = issue::short_tail;
            break;
        }
        try {
            auto item = decode(f.read(at, n), at);
            apply(item, {summary, at, n});
        } catch (const corrupt_error&) {
            if (summary)
                throw;
            problem = issue::bad_record;
            break;
        }
        at += n;
    }
    if (at == end)
        return {};
    if (summary)
        throw corrupt_error(at, "invalid summary");
    f.truncate(at);
    return {problem, at, end - at};
}
} // namespace lablog::disk
