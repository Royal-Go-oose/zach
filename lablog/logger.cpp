#include "file.hpp"
#include <cerrno>
#include <list>
#include <map>
#include <unistd.h>

namespace lablog {
namespace fs = std::filesystem;
using disk::file;
using disk::location;

struct logger::storage {
    fs::path dir;
    config cfg;
    file directory, journal, summary;
    std::map<label_t, location> index;
    recovery_report report;
    std::list<label_t> recent;
    struct slot {
        value_t value;
        std::list<label_t>::iterator it;
    };
    std::map<label_t, slot> cache;
    std::size_t used = 0;
    bool broken = false;

    storage(fs::path p, config options)
        : dir(std::move(p)), cfg(std::move(options)), directory(dir, O_RDONLY | O_DIRECTORY),
          journal(dir / "journal.bin", O_RDWR | O_CREAT) {
        if (!journal.size()) {
            journal.write(0, disk::header);
            journal.sync();
            directory.sync();
        }
        std::error_code ec;
        if (fs::exists(dir / "summary.bin", ec)) {
            summary = file(dir / "summary.bin", O_RDONLY);
            disk::scan(summary, true, [&](const disk::entry& item, location loc) {
                if (!item.value || (!index.empty() && index.rbegin()->first >= item.key))
                    throw corrupt_error(loc.at, "unordered summary");
                index.emplace(item.key, loc);
            });
        }
        if (ec)
            throw io_error("summary status", ec.value());
        report = disk::scan(journal, false, [&](const disk::entry& item, location loc) {
            if (item.value)
                index[item.key] = loc;
            else
                index.erase(item.key);
        });
    }
    void check() const {
        if (broken)
            throw io_error("reopen after failure", EIO);
    }
    void mark(phase p) {
        if (cfg.checkpoint)
            cfg.checkpoint(p);
    }
    value_t fetch(const label_t& key, location loc) const {
        const file& f = loc.summary ? summary : journal;
        auto item = disk::decode(f.read(loc.at, loc.length), loc.at);
        if (!item.value || item.key != key)
            throw corrupt_error(loc.at, "index mismatch");
        return std::move(*item.value);
    }
    void forget(const label_t& key) {
        auto it = cache.find(key);
        if (it == cache.end())
            return;
        used -= it->second.value.size() * 4;
        recent.erase(it->second.it);
        cache.erase(it);
    }
    void remember(const label_t& key, const value_t& value) {
        forget(key);
        auto n = value.size() * 4;
        if (n > cfg.ram_limit || !cfg.ram_limit)
            return;
        while (used > cfg.ram_limit - n)
            forget(recent.back());
        recent.push_front(key);
        try {
            cache.emplace(key, slot{value, recent.begin()});
        } catch (...) {
            recent.pop_front();
            throw;
        }
        used += n;
    }
    location append(std::string_view raw) {
        const auto start = journal.size();
        bool synced = false;
        try {
            if (cfg.cut_after && *cfg.cut_after < raw.size()) {
                journal.write(start, raw.substr(0, *cfg.cut_after));
                mark(phase::partial);
                throw io_error("injected partial write", EIO);
            }
            journal.write(start, raw);
            mark(phase::before_sync);
            journal.sync();
            synced = true;
            mark(phase::after_sync);
        } catch (...) {
            // A completed fsync is the commit point. Reopen after a simulated power cut.
            if (synced)
                broken = true;
            else {
                try {
                    journal.truncate(start);
                } catch (...) {
                    broken = true;
                    throw;
                }
            }
            throw;
        }
        return {false, start, raw.size()};
    }
    void checkpoint() {
        check();
        std::string tmp = (dir / "summary.tmp.XXXXXX").string();
        auto next = file::temporary(tmp);
        struct cleanup {
            std::string& path;
            ~cleanup() {
                if (!path.empty())
                    ::unlink(path.c_str());
            }
        } remove_unpublished{tmp};
        std::map<label_t, location> next_index;
        next.write(0, disk::header);
        std::uint64_t off = disk::header.size();
        for (const auto& [key, loc] : index) {
            auto value = fetch(key, loc);
            auto raw = disk::encode(key, &value);
            next.write(off, raw);
            next_index.emplace(key, location{true, off, raw.size()});
            off += raw.size();
        }
        next.sync();
        mark(phase::summary_synced);
        disk::rename_file(tmp, dir / "summary.bin");
        tmp.clear();
        try {
            directory.sync();
            summary = std::move(next);
            index.swap(next_index);
            journal.truncate(disk::header.size());
        } catch (...) {
            broken = true;
            throw;
        }
    }
};
logger::logger(fs::path dir, config cfg)
    : db(std::make_unique<storage>(std::move(dir), std::move(cfg))) {
}
logger::~logger() = default;
std::size_t logger::size() const {
    db->check();
    return db->index.size();
}
std::uint64_t logger::journal_size() const {
    return db->journal.size();
}
recovery_report logger::recovery() const {
    return db->report;
}
bool logger::cached(const label_t& key) const {
    return db->cache.contains(key);
}
result logger::read(const label_t& key) const {
    db->check();
    auto it = db->index.find(key);
    if (it == db->index.end())
        return {};
    auto slot = db->cache.find(key);
    if (slot != db->cache.end()) {
        db->recent.splice(db->recent.begin(), db->recent, slot->second.it);
        return slot->second.value;
    }
    auto v = db->fetch(key, it->second);
    db->remember(key, v);
    return v;
}
result logger::mutate(const label_t& key, const value_t* value) {
    db->check();
    auto raw = disk::encode(key, value);
    auto it = db->index.find(key);
    result previous;
    if (it != db->index.end())
        previous = db->fetch(key, it->second);
    else if (!value)
        return {};
    auto loc = db->append(raw);
    try {
        if (value) {
            db->index[key] = loc;
            db->remember(key, *value);
        } else {
            db->forget(key);
            db->index.erase(it);
        }
    } catch (...) {
        db->broken = true;
        throw;
    }
    if (journal_size() >= 65536)
        compact();
    return previous;
}
result logger::record(const label_t& key, const value_t& v) {
    return mutate(key, &v);
}
result logger::erase(const label_t& key) {
    return mutate(key, nullptr);
}
void logger::summary() {
    db->checkpoint();
}
void logger::compact() {
    summary();
}
logger::range logger::prefix(const std::string& start) const {
    db->check();
    auto names = std::make_shared<labels>();
    for (auto it = db->index.lower_bound(start);
         it != db->index.end() && it->first.starts_with(start); ++it)
        names->push_back(it->first);
    return {iterator(this, names)};
}
logger::iterator logger::begin() const {
    return prefix("").begin();
}
logger::iterator::value_type logger::iterator::operator*() const {
    if (at_end())
        throw error("past end");
    const auto& key = (*keys)[pos];
    return {key, owner->read(key)};
}
bool logger::iterator::operator==(const iterator& rhs) const {
    if (at_end() || rhs.at_end())
        return at_end() == rhs.at_end();
    return owner == rhs.owner && pos == rhs.pos && (keys == rhs.keys || *keys == *rhs.keys);
}
} // namespace lablog
