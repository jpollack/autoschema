# RP-4: Optimized Agglomerative Merge Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Replace the naive O(k³) agglomerative clustering loop in `jaccard_cluster()` with a max-heap approach that uses mark-based merging instead of vector erasure, reducing clustering time from ~37s to <15s on the 43K-record benchmark.

**Architecture:** The current implementation scans all O(k²) pairs each iteration to find the best merge, then uses `vector::erase` to remove the merged cluster (O(k) shift). The optimized approach pre-computes all above-threshold pairwise similarities into a max-heap, uses an `active` bitset instead of erasing, and pushes updated similarities after each merge. The heap naturally provides the best pair in O(1), and skipping inactive entries is O(1) per pop.

**Tech Stack:** C++20, no exceptions. `std::priority_queue` for the max-heap. No new dependencies.

---

### Task 1: Write failing test for heap-based clustering equivalence

**Files:**
- Modify: `tests/analysis/jaccard_cluster_test.cpp`

**Step 1: Write the failing test**

Add a test that exercises agglomerative merging with multiple merge steps and verifies the result is identical to what the current implementation produces. This test will keep passing through the refactor (it tests behavior, not implementation). The value is as a regression guard.

```cpp
TEST(JaccardClusterTest, MultiStepMergeChain) {
    // 4 groups that merge in sequence: A-B merge first (sim=0.83), then AB-C (sim=0.81)
    // D stays separate (sim < 0.8 to all).
    // A: {a,b,c,d,e}   B: {a,b,c,d,e,f}   Jaccard=5/6=0.83
    // AB union: {a,b,c,d,e,f}   C: {a,b,c,d,e,g}   Jaccard=5/7=0.71... no.
    // Need to design carefully so a chain merge happens.
    //
    // A: {a,b,c,d,e}       B: {a,b,c,d,f}       Jaccard(A,B)=4/6=0.67 < 0.8
    // But with threshold=0.6:
    // A-B merge first at 0.67, union={a,b,c,d,e,f}
    // C: {a,b,c,d,e,f,g}  Jaccard(AB,C)=6/7=0.857
    // D: {x,y,z}           Jaccard with anything < 0.6
    //
    // Merge order: A+B (0.67), then AB+C (0.857), D stays separate.
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),           // group A
        make_obs({"a", "b", "c", "d", "f"}),           // group B
        make_obs({"a", "b", "c", "d", "e", "f", "g"}), // group C
        make_obs({"x", "y", "z"}),                      // group D
    };
    auto clusters = jaccard_cluster(objects, 0.6);

    // Sort by size descending for deterministic assertions
    std::sort(clusters.begin(), clusters.end(),
              [](const IndexCluster& a, const IndexCluster& b) {
                  return a.object_indices.size() > b.object_indices.size();
              });

    ASSERT_EQ(clusters.size(), 2u);
    EXPECT_EQ(clusters[0].object_indices.size(), 3u); // A+B+C merged
    EXPECT_EQ(clusters[1].object_indices.size(), 1u); // D alone
    // Merged cluster's field union should be the union of A, B, C
    std::set<std::string> expected_union = {"a", "b", "c", "d", "e", "f", "g"};
    EXPECT_EQ(clusters[0].field_union, expected_union);
}
```

**Step 2: Run test to verify it passes (regression guard)**

Run: `cmake --build build && ctest --test-dir build -R MultiStepMergeChain --output-on-failure`
Expected: PASS (current implementation handles this correctly)

**Step 3: Commit**

```bash
git add tests/analysis/jaccard_cluster_test.cpp
git commit -m "test: add MultiStepMergeChain regression guard for RP-4 refactor"
```

---

### Task 2: Write failing test for early termination with empty heap

**Files:**
- Modify: `tests/analysis/jaccard_cluster_test.cpp`

**Step 1: Write the failing test**

This tests that when all pairwise similarities are below threshold, each group becomes its own cluster immediately (early termination). This already works but guards against regressions during the heap refactor.

```cpp
TEST(JaccardClusterTest, AllBelowThresholdEarlyTermination) {
    // 4 completely disjoint field sets — no pair exceeds any threshold
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b"}),
        make_obs({"c", "d"}),
        make_obs({"e", "f"}),
        make_obs({"g", "h"}),
    };
    auto clusters = jaccard_cluster(objects, 0.8);
    EXPECT_EQ(clusters.size(), 4u);
}
```

**Step 2: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build -R AllBelowThresholdEarlyTermination --output-on-failure`
Expected: PASS

**Step 3: Commit**

```bash
git add tests/analysis/jaccard_cluster_test.cpp
git commit -m "test: add AllBelowThresholdEarlyTermination regression guard for RP-4"
```

---

### Task 3: Implement heap-based agglomerative merge

**Files:**
- Modify: `src/analysis/jaccard_cluster.cpp`

This is the core change. Replace the inner merge loop (lines 65-94) with the max-heap approach.

**Step 1: Replace the merge loop**

Replace the entire Step 2 section in `jaccard_cluster()` (lines 51-94) with:

```cpp
    // Step 2: Heap-based agglomerative clustering on the distinct groups.
    const size_t n = groups.size();

    // Track which clusters are still active (not merged into another).
    std::vector<bool> active(n, true);

    // Each cluster's current member group indices.
    std::vector<std::vector<size_t>> cluster_members(n);
    for (size_t i = 0; i < n; ++i) {
        cluster_members[i] = {i};
    }

    // Each cluster's current field-set union.
    std::vector<std::set<std::string>> cluster_field_unions(n);
    for (size_t i = 0; i < n; ++i) {
        cluster_field_unions[i] = groups[i].field_set;
    }

    // Max-heap of (similarity, i, j) where i < j.
    struct HeapEntry {
        double similarity;
        size_t i;
        size_t j;
        bool operator<(const HeapEntry& other) const {
            return similarity < other.similarity; // max-heap by similarity
        }
    };

    std::priority_queue<HeapEntry> heap;

    // Pre-compute all above-threshold pairwise similarities.
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            double sim = jaccard_similarity(cluster_field_unions[i], cluster_field_unions[j]);
            if (sim >= threshold) {
                heap.push({sim, i, j});
            }
        }
    }

    // Merge loop: pop best pair, skip stale entries, merge, push updates.
    while (!heap.empty()) {
        auto [sim, ci, cj] = heap.top();
        heap.pop();

        // Skip if either cluster was already merged away.
        if (!active[ci] || !active[cj]) continue;

        // Stale check: the similarity in the heap may be outdated because
        // ci's field union grew from a prior merge. Recompute and verify.
        double current_sim = jaccard_similarity(cluster_field_unions[ci], cluster_field_unions[cj]);
        if (current_sim < threshold) continue;

        // Merge cj into ci.
        for (size_t gi : cluster_members[cj]) {
            cluster_members[ci].push_back(gi);
        }
        cluster_field_unions[ci].insert(
            cluster_field_unions[cj].begin(),
            cluster_field_unions[cj].end());
        active[cj] = false;

        // Push updated similarities between merged ci and all other active clusters.
        for (size_t k = 0; k < n; ++k) {
            if (k == ci || !active[k]) continue;
            double new_sim = jaccard_similarity(cluster_field_unions[ci], cluster_field_unions[k]);
            if (new_sim >= threshold) {
                heap.push({new_sim, std::min(ci, k), std::max(ci, k)});
            }
        }
    }
```

And update Step 3 to iterate over active clusters:

```cpp
    // Step 3: Build IndexCluster results from active clusters.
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
```

**Step 2: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -LE slow`
Expected: All 435+ tests pass. Output is byte-for-byte identical for all E2E golden files.

**Step 3: Commit**

```bash
git add src/analysis/jaccard_cluster.cpp
git commit -m "perf: replace O(k³) merge loop with max-heap agglomerative clustering"
```

---

### Task 4: Verify E2E golden file equivalence

**Files:**
- No changes — verification only.

**Step 1: Run all E2E tests explicitly**

Run: `ctest --test-dir build -R "e2e_" --output-on-failure`
Expected: All E2E golden-file tests pass (output byte-for-byte identical).

**Step 2: Run the full test suite including the slow test**

Run: `ctest --test-dir build --output-on-failure`
Expected: All tests pass (including the 100K-record slow test if it exercises clustering).

---

### Task 5: Benchmark on providers.json

**Files:**
- No changes — benchmark only.

**Step 1: Run benchmark**

Run: `time ./build/autoschema ~/providers.json > /dev/null`
Expected: Total time should be noticeably faster than the ~116s baseline. The cluster phase specifically (visible in stderr progress) should be <15s (was ~37s). Record the exact timings.

**Step 2: Note benchmark results in status.md Progress**

Record the before/after cluster phase timing and total time.

---

## Completion Checklist

- [ ] All existing tests pass (434+ tests)
- [ ] New `MultiStepMergeChain` test passes
- [ ] New `AllBelowThresholdEarlyTermination` test passes
- [ ] All E2E golden-file tests produce byte-for-byte identical output
- [ ] Benchmark: cluster phase on `~/providers.json` is measurably faster than 37s
- [ ] No new dependencies introduced
- [ ] No functionality changes — pure performance optimization
- [ ] `vector::erase` no longer used in the merge loop
- [ ] Early termination works (empty heap = immediate stop)
