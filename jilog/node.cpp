#include "jilog.hpp"
#include <cmath>

namespace jilog {
syntax_error::syntax_error(position p, const std::string& why)
    : error("ЖИ-1: строка " + std::to_string(p.line) + ", столбец " + std::to_string(p.column) +
            ": " + why),
      where(p) {
}
node::node(double d) : data(d) {
    if (!std::isfinite(d))
        throw type_error("nonfinite number");
}
node::node(node&& o) noexcept : data(std::move(o.data)) {
    o.data.emplace<0>();
}
node& node::operator=(node other) noexcept {
    data = std::move(other.data);
    return *this;
}
node node::list() {
    node n;
    n.data.emplace<list_data>();
    return n;
}
node node::table() {
    node n;
    n.data.emplace<table_data>();
    return n;
}
void node::append(node value) {
    get<list_data>().push_back(std::move(value));
}
bool node::insert(std::string key, node value) {
    auto& t = get<table_data>();
    auto [it, ok] = t.index.try_emplace(key, t.keys.size());
    if (!ok)
        return false;
    try {
        t.keys.push_back(std::move(key));
        t.values.push_back(std::move(value));
    } catch (...) {
        if (t.keys.size() > t.values.size())
            t.keys.pop_back();
        t.index.erase(it);
        throw;
    }
    return true;
}
node::kind node::get_kind() const {
    static constexpr kind kinds[] = {kind::blank, kind::flag, kind::number, kind::number,
                                     kind::text,  kind::list, kind::table};
    return kinds[data.index()];
}
std::size_t node::size() const {
    if (get_kind() == kind::list)
        return get<list_data>().size();
    return keys().size();
}
const node& node::operator[](std::size_t i) const {
    auto& v = get<list_data>();
    if (i >= v.size())
        throw type_error("index out of range");
    return v[i];
}
const node& node::operator[](std::string_view key) const {
    auto& t = get<table_data>();
    auto it = t.index.find(key);
    if (it == t.index.end())
        throw type_error("missing key");
    return t.values[it->second];
}
bool node::table_data::operator==(const table_data& other) const {
    return keys == other.keys && values == other.values;
}
bool node::operator==(const node& other) const {
    return data == other.data;
}
} // namespace jilog
