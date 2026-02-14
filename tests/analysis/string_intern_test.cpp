// tests/analysis/string_intern_test.cpp
#include <gtest/gtest.h>
#include "analysis/string_intern.h"

using autoschema::StringInternTable;

TEST(StringInternTableTest, InternAndResolve) {
    StringInternTable table;
    uint32_t id = table.intern("hello");
    EXPECT_EQ(table.resolve(id), "hello");
}

TEST(StringInternTableTest, SequentialIds) {
    StringInternTable table;
    uint32_t a = table.intern("alpha");
    uint32_t b = table.intern("beta");
    uint32_t c = table.intern("gamma");
    EXPECT_EQ(a, 0u);
    EXPECT_EQ(b, 1u);
    EXPECT_EQ(c, 2u);
}

TEST(StringInternTableTest, DuplicateReturnsSameId) {
    StringInternTable table;
    uint32_t id1 = table.intern("hello");
    uint32_t id2 = table.intern("hello");
    EXPECT_EQ(id1, id2);
    EXPECT_EQ(table.size(), 1u);
}

TEST(StringInternTableTest, FindExisting) {
    StringInternTable table;
    table.intern("hello");
    uint32_t id = table.find("hello");
    EXPECT_NE(id, UINT32_MAX);
    EXPECT_EQ(table.resolve(id), "hello");
}

TEST(StringInternTableTest, FindNotFound) {
    StringInternTable table;
    uint32_t id = table.find("missing");
    EXPECT_EQ(id, UINT32_MAX);
}

TEST(StringInternTableTest, Size) {
    StringInternTable table;
    EXPECT_EQ(table.size(), 0u);
    table.intern("a");
    EXPECT_EQ(table.size(), 1u);
    table.intern("b");
    EXPECT_EQ(table.size(), 2u);
    table.intern("a");  // duplicate
    EXPECT_EQ(table.size(), 2u);
}

TEST(StringInternTableTest, InternStringVariable) {
    StringInternTable table;
    std::string s = "hello";
    uint32_t id = table.intern(s);
    EXPECT_EQ(table.resolve(id), "hello");
}

TEST(StringInternTableTest, InternStringView) {
    StringInternTable table;
    uint32_t id1 = table.intern(std::string("hello"));
    std::string_view sv = "hello";
    uint32_t id2 = table.intern(sv);
    EXPECT_EQ(id1, id2);
    EXPECT_EQ(table.size(), 1u);
}

TEST(StringInternTableTest, InternNewStringView) {
    StringInternTable table;
    std::string_view sv = "world";
    uint32_t id = table.intern(sv);
    EXPECT_EQ(id, 0u);
    EXPECT_EQ(table.resolve(id), "world");
    EXPECT_EQ(table.size(), 1u);
}

TEST(StringInternTableTest, ManyStrings) {
    StringInternTable table;
    for (int i = 0; i < 1000; ++i) {
        std::string s = "field_" + std::to_string(i);
        uint32_t id = table.intern(s);
        EXPECT_EQ(id, static_cast<uint32_t>(i));
        EXPECT_EQ(table.resolve(id), s);
    }
    EXPECT_EQ(table.size(), 1000u);
}
