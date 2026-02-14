#include <gtest/gtest.h>
#include "analysis/dynamic_bitset.h"

TEST(DynamicBitsetTest, DefaultConstruction) {
    autoschema::DynamicBitset bs(100);
    EXPECT_EQ(bs.num_bits(), 100u);
    EXPECT_EQ(bs.popcount(), 0u);
}

TEST(DynamicBitsetTest, SetAndTest) {
    autoschema::DynamicBitset bs(200);
    EXPECT_FALSE(bs.test(0));
    EXPECT_FALSE(bs.test(63));
    EXPECT_FALSE(bs.test(64));
    EXPECT_FALSE(bs.test(199));

    bs.set(0);
    bs.set(63);
    bs.set(64);
    bs.set(199);

    EXPECT_TRUE(bs.test(0));
    EXPECT_TRUE(bs.test(63));
    EXPECT_TRUE(bs.test(64));
    EXPECT_TRUE(bs.test(199));
    EXPECT_FALSE(bs.test(1));
    EXPECT_FALSE(bs.test(100));
}

TEST(DynamicBitsetTest, Popcount) {
    autoschema::DynamicBitset bs(256);
    EXPECT_EQ(bs.popcount(), 0u);
    bs.set(0);
    EXPECT_EQ(bs.popcount(), 1u);
    bs.set(127);
    EXPECT_EQ(bs.popcount(), 2u);
    bs.set(255);
    EXPECT_EQ(bs.popcount(), 3u);
    // Setting same bit again shouldn't change count
    bs.set(0);
    EXPECT_EQ(bs.popcount(), 3u);
}

TEST(DynamicBitsetTest, Equality) {
    autoschema::DynamicBitset a(100);
    autoschema::DynamicBitset b(100);
    EXPECT_EQ(a, b);

    a.set(5);
    EXPECT_NE(a, b);

    b.set(5);
    EXPECT_EQ(a, b);
}

TEST(DynamicBitsetTest, LessThan) {
    autoschema::DynamicBitset a(128);
    autoschema::DynamicBitset b(128);

    // Both empty — not less than
    EXPECT_FALSE(a < b);
    EXPECT_FALSE(b < a);

    // a has bit 0, b has bit 1 — lexicographic on words
    a.set(0);
    b.set(1);
    // word 0: a=1, b=2 → a < b
    EXPECT_TRUE(a < b);
    EXPECT_FALSE(b < a);
}

TEST(DynamicBitsetTest, ZeroBits) {
    autoschema::DynamicBitset bs(0);
    EXPECT_EQ(bs.num_bits(), 0u);
    EXPECT_EQ(bs.popcount(), 0u);
}

TEST(DynamicBitsetTest, SingleBit) {
    autoschema::DynamicBitset bs(1);
    EXPECT_EQ(bs.num_bits(), 1u);
    bs.set(0);
    EXPECT_TRUE(bs.test(0));
    EXPECT_EQ(bs.popcount(), 1u);
}
