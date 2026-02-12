// tests/analysis/context_path_test.cpp
#include <gtest/gtest.h>
#include "analysis/context_path.h"
#include <unordered_set>

using autoschema::ContextPath;

TEST(ContextPathTest, DefaultIsRoot) {
    ContextPath cp;
    EXPECT_EQ(cp.str(), "root");
}

TEST(ContextPathTest, ChildField) {
    ContextPath root;
    auto child = root.child_field("orders");
    EXPECT_EQ(child.str(), "root.orders");
}

TEST(ContextPathTest, ChildElement) {
    ContextPath root;
    auto orders = root.child_field("orders");
    auto elem = orders.child_element();
    EXPECT_EQ(elem.str(), "root.orders[]");
}

TEST(ContextPathTest, DeeplyNested) {
    ContextPath root;
    auto path = root.child_field("orders").child_element()
                    .child_field("line_items").child_element()
                    .child_field("product");
    EXPECT_EQ(path.str(), "root.orders[].line_items[].product");
}

TEST(ContextPathTest, Equality) {
    ContextPath a;
    ContextPath b;
    EXPECT_EQ(a, b);
    EXPECT_EQ(a.child_field("x"), b.child_field("x"));
    EXPECT_NE(a.child_field("x"), a.child_field("y"));
}

TEST(ContextPathTest, Hashable) {
    std::unordered_set<ContextPath, ContextPath::Hash> set;
    ContextPath root;
    set.insert(root);
    set.insert(root.child_field("x"));
    set.insert(root.child_field("x"));  // duplicate
    EXPECT_EQ(set.size(), 2u);
}

TEST(ContextPathTest, Orderable) {
    ContextPath a;
    auto b = a.child_field("z");
    auto c = a.child_field("a");
    EXPECT_TRUE(c < b);  // "root.a" < "root.z"
}
