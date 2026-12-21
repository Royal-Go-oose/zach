#include "check.hpp"
#include "jilog.hpp"
#include <sstream>
using namespace jilog;

TEST(deep_copy) {
    auto a = node::table();
    a.insert("k", node::list());
    a["k"].append(node(1));
    auto b = a;
    b["k"][0] = node(2);
    CHECK(a["k"][0].as_integer() == 1);
    CHECK(b != a);
}
TEST(move_leaves_blank) {
    auto a = node::list();
    a.append(node(17));
    auto b = std::move(a);
    CHECK(a == node{});
    a = std::move(b);
    CHECK(b == node{});
    CHECK(a[0] == node(17));
}
TEST(access_errors) {
    THROWS(type_error, node::table()["absent"]);
    THROWS(type_error, node::list()[0]);
    THROWS(type_error, node(1).as_flag());
}
TEST(ordered_equality) {
    auto a = node::table(), b = node::table();
    a.insert("a", node(1));
    a.insert("b", node(2));
    b.insert("b", node(2));
    b.insert("a", node(1));
    CHECK(a == node(a));
    CHECK(a != b);
    CHECK(node(1) != node(1.0));
}
TEST(index_100000) {
    auto t = node::table();
    for (int i = 0; i < 100000; ++i)
        CHECK(t.insert(std::to_string(i), node(i)));
    for (int i = 99999; i >= 0; --i)
        CHECK(t[std::to_string(i)].as_integer() == i);
}
