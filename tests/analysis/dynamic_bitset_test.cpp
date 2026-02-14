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

TEST(DynamicBitsetTest, OrOperator) {
    autoschema::DynamicBitset a(128);
    autoschema::DynamicBitset b(128);
    a.set(0);
    a.set(64);
    b.set(1);
    b.set(65);

    a |= b;

    EXPECT_TRUE(a.test(0));
    EXPECT_TRUE(a.test(1));
    EXPECT_TRUE(a.test(64));
    EXPECT_TRUE(a.test(65));
    EXPECT_EQ(a.popcount(), 4u);
}

TEST(DynamicBitsetTest, JaccardIdentical) {
    autoschema::DynamicBitset a(100);
    a.set(0);
    a.set(50);
    a.set(99);
    autoschema::DynamicBitset b = a;
    EXPECT_DOUBLE_EQ(autoschema::DynamicBitset::jaccard(a, b), 1.0);
}

TEST(DynamicBitsetTest, JaccardDisjoint) {
    autoschema::DynamicBitset a(100);
    autoschema::DynamicBitset b(100);
    a.set(0);
    a.set(1);
    b.set(50);
    b.set(51);
    EXPECT_DOUBLE_EQ(autoschema::DynamicBitset::jaccard(a, b), 0.0);
}

TEST(DynamicBitsetTest, JaccardOverlap) {
    // a = {0, 1, 2}, b = {0, 1, 3} => intersection=2, union=4 => 0.5
    autoschema::DynamicBitset a(100);
    autoschema::DynamicBitset b(100);
    a.set(0); a.set(1); a.set(2);
    b.set(0); b.set(1); b.set(3);
    EXPECT_DOUBLE_EQ(autoschema::DynamicBitset::jaccard(a, b), 0.5);
}

TEST(DynamicBitsetTest, JaccardBothEmpty) {
    autoschema::DynamicBitset a(100);
    autoschema::DynamicBitset b(100);
    EXPECT_DOUBLE_EQ(autoschema::DynamicBitset::jaccard(a, b), 1.0);
}

TEST(DynamicBitsetTest, JaccardOneEmpty) {
    autoschema::DynamicBitset a(100);
    autoschema::DynamicBitset b(100);
    a.set(0);
    EXPECT_DOUBLE_EQ(autoschema::DynamicBitset::jaccard(a, b), 0.0);
}

TEST(DynamicBitsetTest, JaccardMatchesMergeScan) {
    // Build bitsets from interned field IDs and verify the bitset Jaccard
    // matches the merge-scan Jaccard on sorted vectors.
    // a = {0, 1, 2, 3, 4}, b = {0, 1, 2, 3, 5}
    // intersection = {0,1,2,3} = 4, union = {0,1,2,3,4,5} = 6 => 4/6 = 0.6667
    std::vector<uint32_t> va = {0, 1, 2, 3, 4};
    std::vector<uint32_t> vb = {0, 1, 2, 3, 5};

    autoschema::DynamicBitset ba(10);
    autoschema::DynamicBitset bb(10);
    for (uint32_t id : va) ba.set(id);
    for (uint32_t id : vb) bb.set(id);

    double bitset_jaccard = autoschema::DynamicBitset::jaccard(ba, bb);

    // Compute via merge scan for reference
    size_t intersection = 0, i = 0, j = 0;
    while (i < va.size() && j < vb.size()) {
        if (va[i] == vb[j]) { ++intersection; ++i; ++j; }
        else if (va[i] < vb[j]) ++i;
        else ++j;
    }
    size_t union_size = va.size() + vb.size() - intersection;
    double merge_jaccard = static_cast<double>(intersection) / static_cast<double>(union_size);

    EXPECT_NEAR(bitset_jaccard, merge_jaccard, 1e-12);
}

TEST(DynamicBitsetTest, JaccardLargeBitset) {
    // Test with bits spanning multiple words (>64 bits apart)
    autoschema::DynamicBitset a(1000);
    autoschema::DynamicBitset b(1000);
    // Set bits 0..99 in both, plus 100..199 in a only, 200..299 in b only
    for (size_t i = 0; i < 100; ++i) { a.set(i); b.set(i); }
    for (size_t i = 100; i < 200; ++i) a.set(i);
    for (size_t i = 200; i < 300; ++i) b.set(i);
    // intersection = 100, union = 300, Jaccard = 1/3
    EXPECT_NEAR(autoschema::DynamicBitset::jaccard(a, b), 1.0 / 3.0, 1e-12);
}
