# PO-5: Bit-Vector Jaccard & Clustering Fix — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Replace merge-scan Jaccard similarity in agglomerative clustering with popcount-based bit-vector computation, reducing per-comparison cost from O(F) to O(N/64) and fixing pathological scaling on data with many distinct field sets.

**Architecture:** New header-only `DynamicBitset` class in `src/analysis/dynamic_bitset.h`. Bitsets are built inside `jaccard_cluster()` from the existing sorted `vector<uint32_t>` field unions, used for all pairwise/merge Jaccard computations, then discarded when clustering returns. The existing `jaccard_similarity(vector<uint32_t>, vector<uint32_t>)` function stays for non-hot-path callers (type_equivalence, discriminator, variant_detector confidence). No API changes to `IndexCluster`, no changes outside `jaccard_cluster.cpp` and `dynamic_bitset.h`.

**Tech Stack:** C++20, `__builtin_popcountll` for popcount, GoogleTest v1.14.0.

---

## Task 1: Create DynamicBitset class with basic operations

**Files:**
- Create: `src/analysis/dynamic_bitset.h`
- Create: `tests/analysis/dynamic_bitset_test.cpp`
- Modify: `tests/CMakeLists.txt`

**Step 1: Write the failing test**

Create `tests/analysis/dynamic_bitset_test.cpp`:

```cpp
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
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build 2>&1 | tail -5`
Expected: FAIL — `dynamic_bitset.h` does not exist.

**Step 3: Create the header**

Create `src/analysis/dynamic_bitset.h`:

```cpp
// src/analysis/dynamic_bitset.h
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace autoschema {

class DynamicBitset {
public:
    explicit DynamicBitset(size_t num_bits)
        : words_((num_bits + 63) / 64, 0), num_bits_(num_bits) {}

    void set(size_t pos) {
        words_[pos / 64] |= (uint64_t{1} << (pos % 64));
    }

    bool test(size_t pos) const {
        return (words_[pos / 64] & (uint64_t{1} << (pos % 64))) != 0;
    }

    size_t popcount() const {
        size_t count = 0;
        for (uint64_t w : words_) {
            count += static_cast<size_t>(__builtin_popcountll(w));
        }
        return count;
    }

    size_t num_bits() const { return num_bits_; }
    size_t num_words() const { return words_.size(); }

    bool operator==(const DynamicBitset& other) const {
        return words_ == other.words_;
    }

    bool operator!=(const DynamicBitset& other) const {
        return words_ != other.words_;
    }

    bool operator<(const DynamicBitset& other) const {
        return words_ < other.words_;
    }

    DynamicBitset& operator|=(const DynamicBitset& other) {
        for (size_t i = 0; i < words_.size(); ++i) {
            words_[i] |= other.words_[i];
        }
        return *this;
    }

    // Compute Jaccard similarity: popcount(a & b) / popcount(a | b).
    static double jaccard(const DynamicBitset& a, const DynamicBitset& b) {
        size_t intersection = 0, union_size = 0;
        for (size_t i = 0; i < a.words_.size(); ++i) {
            intersection += static_cast<size_t>(__builtin_popcountll(a.words_[i] & b.words_[i]));
            union_size   += static_cast<size_t>(__builtin_popcountll(a.words_[i] | b.words_[i]));
        }
        return union_size == 0 ? 1.0 : static_cast<double>(intersection) / static_cast<double>(union_size);
    }

private:
    std::vector<uint64_t> words_;
    size_t num_bits_;
};

} // namespace autoschema
```

**Step 4: Register test file in CMake**

In `tests/CMakeLists.txt`, add `analysis/dynamic_bitset_test.cpp` after the `analysis/extracted_value_test.cpp` line:

```cmake
    analysis/dynamic_bitset_test.cpp
```

**Step 5: Build and run tests**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="DynamicBitsetTest.*"`
Expected: All DynamicBitsetTest tests PASS.

Run: `ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All 481+ tests pass.

**Step 6: Commit**

```bash
git add src/analysis/dynamic_bitset.h tests/analysis/dynamic_bitset_test.cpp tests/CMakeLists.txt
git commit -m "feat(PO-5): add DynamicBitset class with popcount-based operations"
```

---

## Task 2: Add Jaccard and bitwise operation tests

**Files:**
- Modify: `tests/analysis/dynamic_bitset_test.cpp`

**Step 1: Write the tests**

Add to `tests/analysis/dynamic_bitset_test.cpp`:

```cpp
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
```

**Step 2: Build and run tests**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="DynamicBitsetTest.*"`
Expected: All DynamicBitsetTest tests PASS.

**Step 3: Commit**

```bash
git add tests/analysis/dynamic_bitset_test.cpp
git commit -m "test(PO-5): add Jaccard, bitwise OR, and edge case tests for DynamicBitset"
```

---

## Task 3: Integrate bitset Jaccard into jaccard_cluster()

**Files:**
- Modify: `src/analysis/jaccard_cluster.cpp`
- Modify: `src/analysis/jaccard_cluster.h`

This is the core change. Inside `jaccard_cluster()`, we:
1. Build a `DynamicBitset` for each distinct field-set group.
2. Pre-compute popcount for each bitset.
3. Use `DynamicBitset::jaccard()` for all pairwise comparisons in the clustering loop.
4. Use `operator|=` for merges.
5. Add an early field-count filter before computing Jaccard.
6. Optionally use `DynamicBitset` as the `field_set_map` key.

The function needs to know the total number of interned field IDs (for bitset sizing). We pass `num_fields` as a new parameter.

**Step 1: Write the failing test**

Add to `tests/analysis/jaccard_cluster_test.cpp`:

```cpp
TEST(JaccardClusterTest, BitsetJaccardProducesSameResults) {
    // This test verifies that the bitset-based clustering produces
    // identical results to the merge-scan approach. We use a known
    // input where the expected cluster count and composition are fixed.
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),
        make_obs({"a", "b", "c", "d", "e", "f"}),
        make_obs({"x", "y", "z"}),
    };
    auto clusters = jaccard_cluster(objects, 0.8, g_intern.size());
    ASSERT_EQ(clusters.size(), 2u);

    // Sort by size descending
    std::sort(clusters.begin(), clusters.end(),
              [](const IndexCluster& a, const IndexCluster& b) {
                  return a.object_indices.size() > b.object_indices.size();
              });
    EXPECT_EQ(clusters[0].object_indices.size(), 2u); // a+b merged (J=5/6=0.83)
    EXPECT_EQ(clusters[1].object_indices.size(), 1u); // {x,y,z} alone
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build 2>&1 | tail -5`
Expected: FAIL — `jaccard_cluster` doesn't accept a third argument.

**Step 3: Update the function signature**

In `src/analysis/jaccard_cluster.h`, change the `jaccard_cluster` declaration to:

```cpp
// Cluster objects by field-set similarity using agglomerative clustering.
// Returns IndexClusters with indices into the objects vector.
// threshold: minimum Jaccard similarity for merging (default 0.8).
// num_fields: total number of interned field IDs (for bitset sizing).
//   If 0, falls back to merge-scan Jaccard (backwards compatible).
std::vector<IndexCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                           double threshold = 0.8,
                                           size_t num_fields = 0);
```

**Step 4: Implement bitset-based clustering**

In `src/analysis/jaccard_cluster.cpp`, add `#include "analysis/dynamic_bitset.h"` at the top. Then modify `jaccard_cluster()` to use bitsets when `num_fields > 0`:

Replace the entire function body with:

```cpp
std::vector<IndexCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                           double threshold,
                                           size_t num_fields) {
    if (objects.empty()) return {};

    // Step 1: Group objects with identical field sets (deduplication optimization).
    std::map<std::vector<uint32_t>, std::vector<size_t>> field_set_map;
    for (size_t i = 0; i < objects.size(); ++i) {
        field_set_map[objects[i].field_ids].push_back(i);
    }

    struct FieldSetGroup {
        std::vector<uint32_t> field_set;  // sorted
        std::vector<size_t> object_indices;
    };

    std::vector<FieldSetGroup> groups;
    groups.reserve(field_set_map.size());
    for (auto& [field_set, indices] : field_set_map) {
        groups.push_back({field_set, std::move(indices)});
    }

    // Step 2: Heap-based agglomerative clustering on the distinct groups.
    const size_t n = groups.size();

    std::vector<bool> active(n, true);

    std::vector<std::vector<size_t>> cluster_members(n);
    for (size_t i = 0; i < n; ++i) {
        cluster_members[i] = {i};
    }

    // Field-set unions (sorted vectors) — maintained for output.
    std::vector<std::vector<uint32_t>> cluster_field_unions(n);
    for (size_t i = 0; i < n; ++i) {
        cluster_field_unions[i] = groups[i].field_set;
    }

    // Build bitsets for fast Jaccard computation.
    const bool use_bitset = (num_fields > 0);
    std::vector<DynamicBitset> bitsets;
    std::vector<size_t> popcounts;
    if (use_bitset) {
        bitsets.reserve(n);
        popcounts.resize(n);
        for (size_t i = 0; i < n; ++i) {
            DynamicBitset bs(num_fields);
            for (uint32_t id : cluster_field_unions[i]) {
                bs.set(id);
            }
            popcounts[i] = bs.popcount();
            bitsets.push_back(std::move(bs));
        }
    }

    // Jaccard helper — dispatches to bitset or merge-scan.
    auto compute_jaccard = [&](size_t i, size_t j) -> double {
        if (use_bitset) {
            return DynamicBitset::jaccard(bitsets[i], bitsets[j]);
        }
        return jaccard_similarity(cluster_field_unions[i], cluster_field_unions[j]);
    };

    // Early filter: Jaccard(a,b) <= min(|a|,|b|)/max(|a|,|b|), so skip if that < threshold.
    auto passes_size_filter = [&](size_t i, size_t j) -> bool {
        if (!use_bitset) return true;  // no filter without bitsets
        size_t pi = popcounts[i], pj = popcounts[j];
        if (pi > pj) std::swap(pi, pj);
        if (pj == 0) return true;  // both empty
        return static_cast<double>(pi) / static_cast<double>(pj) >= threshold;
    };

    struct HeapEntry {
        double similarity;
        size_t i;
        size_t j;
        bool operator<(const HeapEntry& other) const {
            return similarity < other.similarity;
        }
    };

    std::priority_queue<HeapEntry> heap;

    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            if (!passes_size_filter(i, j)) continue;
            double sim = compute_jaccard(i, j);
            if (sim >= threshold) {
                heap.push({sim, i, j});
            }
        }
    }

    while (!heap.empty()) {
        auto [sim, ci, cj] = heap.top();
        heap.pop();

        if (!active[ci] || !active[cj]) continue;

        double current_sim = compute_jaccard(ci, cj);
        if (current_sim < threshold) continue;

        // Merge cj into ci.
        for (size_t gi : cluster_members[cj]) {
            cluster_members[ci].push_back(gi);
        }

        // Union of sorted vectors (for output).
        std::vector<uint32_t> merged;
        std::set_union(cluster_field_unions[ci].begin(), cluster_field_unions[ci].end(),
                       cluster_field_unions[cj].begin(), cluster_field_unions[cj].end(),
                       std::back_inserter(merged));
        cluster_field_unions[ci] = std::move(merged);

        // Merge bitsets.
        if (use_bitset) {
            bitsets[ci] |= bitsets[cj];
            popcounts[ci] = bitsets[ci].popcount();
        }

        active[cj] = false;

        for (size_t k = 0; k < n; ++k) {
            if (k == ci || !active[k]) continue;
            if (!passes_size_filter(ci, k)) continue;
            double new_sim = compute_jaccard(ci, k);
            if (new_sim >= threshold) {
                heap.push({new_sim, std::min(ci, k), std::max(ci, k)});
            }
        }
    }

    // Step 3: Build IndexCluster results.
    std::vector<IndexCluster> result;
    for (size_t ci = 0; ci < n; ++ci) {
        if (!active[ci]) continue;
        IndexCluster ic;
        for (size_t gi : cluster_members[ci]) {
            for (size_t oi : groups[gi].object_indices) {
                ic.object_indices.push_back(oi);
            }
        }
        ic.field_union = std::move(cluster_field_unions[ci]);
        result.push_back(std::move(ic));
    }

    return result;
}
```

**Step 5: Build and run tests**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="JaccardClusterTest.*"`
Expected: All JaccardClusterTest tests PASS (including old tests that use `num_fields=0` default).

Run: `ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All tests pass.

**Step 6: Commit**

```bash
git add src/analysis/jaccard_cluster.h src/analysis/jaccard_cluster.cpp tests/analysis/jaccard_cluster_test.cpp
git commit -m "feat(PO-5): integrate bitset Jaccard into agglomerative clustering with size filter"
```

---

## Task 4: Pass num_fields from VariantDetector

**Files:**
- Modify: `src/analysis/variant_detector.cpp`

The `VariantDetector` calls `jaccard_cluster(objects, threshold_)`. It needs to pass `intern_.size()` as `num_fields` to enable the bitset path.

**Step 1: Update the call**

In `src/analysis/variant_detector.cpp:59`, change:

```cpp
    auto clusters = jaccard_cluster(objects, threshold_);
```

to:

```cpp
    auto clusters = jaccard_cluster(objects, threshold_, intern_.size());
```

**Step 2: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All tests pass. E2E golden-file output is byte-for-byte identical (bitset Jaccard produces identical similarity values).

**Step 3: Commit**

```bash
git add src/analysis/variant_detector.cpp
git commit -m "feat(PO-5): enable bitset Jaccard in VariantDetector by passing intern table size"
```

---

## Task 5: Add regression tests for bitset equivalence

**Files:**
- Modify: `tests/analysis/jaccard_cluster_test.cpp`

Add tests that explicitly verify old and new paths produce identical results.

**Step 1: Write the tests**

Add to `tests/analysis/jaccard_cluster_test.cpp`:

```cpp
TEST(JaccardClusterTest, BitsetPathMatchesMergeScanPath) {
    // Run the same clustering with num_fields=0 (merge-scan) and
    // num_fields=g_intern.size() (bitset), compare results.
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "email", "age"}),
        make_obs({"name", "email", "age"}),
        make_obs({"name", "tax_id", "employee_count"}),
        make_obs({"name", "tax_id", "employee_count"}),
        make_obs({"type", "timestamp", "level", "msg"}),
    };

    auto clusters_scan = jaccard_cluster(objects, 0.8, 0);
    auto clusters_bitset = jaccard_cluster(objects, 0.8, g_intern.size());

    ASSERT_EQ(clusters_scan.size(), clusters_bitset.size());

    // Sort both by first object index for stable comparison
    auto sort_fn = [](const IndexCluster& a, const IndexCluster& b) {
        return a.object_indices.front() < b.object_indices.front();
    };
    std::sort(clusters_scan.begin(), clusters_scan.end(), sort_fn);
    std::sort(clusters_bitset.begin(), clusters_bitset.end(), sort_fn);

    for (size_t c = 0; c < clusters_scan.size(); ++c) {
        auto a = clusters_scan[c].object_indices;
        auto b = clusters_bitset[c].object_indices;
        std::sort(a.begin(), a.end());
        std::sort(b.begin(), b.end());
        EXPECT_EQ(a, b) << "Cluster " << c << " object indices differ";

        auto fa = clusters_scan[c].field_union;
        auto fb = clusters_bitset[c].field_union;
        std::sort(fa.begin(), fa.end());
        std::sort(fb.begin(), fb.end());
        EXPECT_EQ(fa, fb) << "Cluster " << c << " field_union differs";
    }
}

TEST(JaccardClusterTest, BitsetPathMultiStepMerge) {
    // Same as MultiStepMergeChain but with bitset path
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),
        make_obs({"a", "b", "c", "d", "f"}),
        make_obs({"a", "b", "c", "d", "e", "f", "g"}),
        make_obs({"x", "y", "z"}),
    };
    auto clusters = jaccard_cluster(objects, 0.6, g_intern.size());

    std::sort(clusters.begin(), clusters.end(),
              [](const IndexCluster& a, const IndexCluster& b) {
                  return a.object_indices.size() > b.object_indices.size();
              });

    ASSERT_EQ(clusters.size(), 2u);
    EXPECT_EQ(clusters[0].object_indices.size(), 3u);
    EXPECT_EQ(clusters[1].object_indices.size(), 1u);
}

TEST(JaccardClusterTest, SizeFilterSkipsObviousMismatches) {
    // Two groups: {a,b} and {a,b,c,d,e,f,g,h,i,j} — Jaccard = 2/10 = 0.2
    // Size filter: min/max = 2/10 = 0.2 < 0.8 threshold, should skip entirely.
    // Verify both paths still produce 2 clusters.
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b"}),
        make_obs({"a", "b", "c", "d", "e", "f", "g", "h", "i", "j"}),
    };
    auto clusters = jaccard_cluster(objects, 0.8, g_intern.size());
    EXPECT_EQ(clusters.size(), 2u);
}
```

**Step 2: Build and run tests**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="JaccardClusterTest.*"`
Expected: All PASS.

**Step 3: Commit**

```bash
git add tests/analysis/jaccard_cluster_test.cpp
git commit -m "test(PO-5): add bitset/merge-scan equivalence and size filter regression tests"
```

---

## Task 6: Run benchmark and verify E2E output identity

**Files:**
- None modified — measurement only.

**Step 1: Build Release**

Run: `cmake -B build-release -DCMAKE_BUILD_TYPE=Release && cmake --build build-release -j$(nproc)`

**Step 2: Run all tests on Release**

Run: `ctest --test-dir build-release --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All tests pass.

**Step 3: Benchmark**

Run: `for i in 1 2 3; do echo "=== Run $i ===" && taskset -c 5,11 ./build-release/autoschema ~/providers.json --timing 2>&1 >/dev/null && echo; done`

Record per-phase times. The cluster phase should show improvement. The analyze and stats phases should be unchanged.

**Step 4: No commit needed — measurement task.**

---

## Task 7: Update docs/status.md to REVIEW

**Files:**
- Modify: `docs/status.md`

**Step 1: Update status**

Update `docs/status.md`:
- Set Phase to REVIEW
- Under Progress, summarize: total test count, new test count (DynamicBitset unit + Jaccard cluster regression), benchmark comparison.

**Step 2: Commit**

```bash
git add docs/status.md
git commit -m "docs: complete PO-5 implementation, advance to REVIEW phase"
```

---

## Completion Checklist

- [ ] `DynamicBitset` class with set/test/popcount/operator|=/operator==/operator</jaccard
- [ ] `DynamicBitset::jaccard()` produces identical values to merge-scan `jaccard_similarity()` for same field sets
- [ ] `jaccard_cluster()` accepts `num_fields` parameter; uses bitset path when >0, merge-scan when 0
- [ ] Early field-count filter skips pairwise comparisons where `min(|a|,|b|)/max(|a|,|b|) < threshold`
- [ ] Bitset-based merge (operator|=) after agglomerative merge step
- [ ] `VariantDetector` passes `intern_.size()` to enable bitset path
- [ ] All existing tests pass (481+)
- [ ] New tests: DynamicBitset (15+), JaccardCluster bitset regression (3+)
- [ ] E2E golden-file output is byte-for-byte identical
- [ ] Benchmark shows improvement on cluster phase (Release build, CPU-isolated)
- [ ] Non-hot-path callers (type_equivalence, discriminator, variant_detector confidence) unchanged — still use `jaccard_similarity()` on sorted vectors
