# Order-Independent Type Merging Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Replace the greedy forward-pass pairwise merge in `Refiner::refine()` with a union-find algorithm that produces deterministic, order-independent equivalence classes.

**Architecture:** The greedy merge loop (lines 29–50 of `src/analysis/refiner.cpp`) compares each cluster only against the first member of each group. This misses transitive equivalence: if A≈C and B≈C but A≉B, the result depends on iteration order. A union-find data structure handles transitive closure correctly by uniting every equivalent cross-context pair, then collecting groups from union-find roots.

**Tech Stack:** C++20, GoogleTest, nlohmann/json. No new dependencies.

---

## Completion Checklist

- [ ] Union-find replaces greedy merge loop in `Refiner::refine()`
- [ ] New test: transitive equivalence (A≈C, B≈C, A≉B → all three merge)
- [ ] New test: order-independence (shuffled input → identical output)
- [ ] All 349 existing tests pass with zero behavior changes
- [ ] No new files created — all changes in existing files

---

### Task 1: Write failing test for transitive equivalence

**Files:**
- Modify: `tests/analysis/refiner_test.cpp`

**Step 1: Write the failing test**

Add this test at the end of refiner_test.cpp (before the closing of the file):

```cpp
TEST(RefinerTest, TransitiveEquivalence_UnionFind) {
    // Three clusters at three different contexts:
    //   A: {a, b, c, d, e}  at context "x"
    //   B: {a, b, c, d, f}  at context "y"
    //   C: {a, b, c, d, e, f} at context "z"
    //
    // Jaccard similarities (threshold = 0.9):
    //   A vs C: |{a,b,c,d,e}| / |{a,b,c,d,e,f}| = 5/6 ≈ 0.833 — NOT equivalent
    //   B vs C: |{a,b,c,d,f}| / |{a,b,c,d,e,f}| = 5/6 ≈ 0.833 — NOT equivalent
    //   A vs B: |{a,b,c,d}| / |{a,b,c,d,e,f}| = 4/6 ≈ 0.667 — NOT equivalent
    //
    // With threshold lowered to 0.8:
    //   A vs C: 5/6 ≈ 0.833 > 0.8 — equivalent
    //   B vs C: 5/6 ≈ 0.833 > 0.8 — equivalent
    //   A vs B: 4/6 ≈ 0.667 < 0.8 — NOT equivalent
    //
    // Greedy algorithm (forward-pass): processes A first, compares A to B (no match),
    // then A to C (match → merge). Now group {A, C}. B compares against A only
    // (the representative) → 0.667 < 0.8, NO merge. Result: {A, C}, {B} = 2 groups.
    //
    // Union-find: A≈C → unite(A, C). B≈C → unite(B, C).
    // All three share a root → 1 group: {A, B, C}.
    //
    // This test verifies union-find produces the correct transitive merge.
    NodeVariants nv1;
    nv1.context = ContextPath{}.child_field("x");
    nv1.clusters.push_back(make_cluster({
        make_obs({"a", "b", "c", "d", "e"})
    }));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("y");
    nv2.clusters.push_back(make_cluster({
        make_obs({"a", "b", "c", "d", "f"})
    }));

    NodeVariants nv3;
    nv3.context = ContextPath{}.child_field("z");
    nv3.clusters.push_back(make_cluster({
        make_obs({"a", "b", "c", "d", "e", "f"})
    }));

    Refiner refiner;
    refiner.set_equivalence_threshold(0.8);
    CollectionNode root(ContextPath{});

    int result = refiner.refine({nv1, nv2, nv3}, root);
    EXPECT_EQ(result, 0);

    // Union-find should merge all three into one group via transitive equivalence
    ASSERT_EQ(refiner.registry().size(), 1u);
    EXPECT_EQ(refiner.registry().at(0).count, 3u);
    EXPECT_EQ(refiner.registry().at(0).contexts.size(), 3u);
    // Field union should be the union of all three: {a, b, c, d, e, f}
    EXPECT_EQ(refiner.registry().at(0).field_union.size(), 6u);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R TransitiveEquivalence --output-on-failure`
Expected: FAIL — the greedy algorithm produces 2 groups instead of 1.

---

### Task 2: Write failing test for order-independence

**Files:**
- Modify: `tests/analysis/refiner_test.cpp`

**Step 1: Write the failing test**

Add this test after the previous one:

```cpp
TEST(RefinerTest, OrderIndependence_ShuffledInput) {
    // Same three clusters as TransitiveEquivalence test, but in all 6 permutations.
    // With union-find, every permutation produces the same result.
    auto make_nv = [](const std::string& ctx_name, std::set<std::string> fields) {
        NodeVariants nv;
        nv.context = ContextPath{}.child_field(ctx_name);
        nv.clusters.push_back(make_cluster({make_obs(std::move(fields))}));
        return nv;
    };

    auto a = make_nv("x", {"a", "b", "c", "d", "e"});
    auto b = make_nv("y", {"a", "b", "c", "d", "f"});
    auto c = make_nv("z", {"a", "b", "c", "d", "e", "f"});

    // All 6 permutations of {a, b, c}
    std::vector<std::vector<NodeVariants>> permutations = {
        {a, b, c},
        {a, c, b},
        {b, a, c},
        {b, c, a},
        {c, a, b},
        {c, b, a},
    };

    for (size_t p = 0; p < permutations.size(); ++p) {
        Refiner refiner;
        refiner.set_equivalence_threshold(0.8);
        CollectionNode root(ContextPath{});
        int result = refiner.refine(permutations[p], root);
        ASSERT_EQ(result, 0) << "permutation " << p;
        ASSERT_EQ(refiner.registry().size(), 1u)
            << "permutation " << p << " produced " << refiner.registry().size() << " types instead of 1";
        EXPECT_EQ(refiner.registry().at(0).count, 3u)
            << "permutation " << p;
    }
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R OrderIndependence --output-on-failure`
Expected: FAIL — at least some permutations produce 2 groups with the greedy algorithm.

**Step 3: Commit failing tests**

```bash
git add tests/analysis/refiner_test.cpp
git commit -m "test: add failing tests for transitive equivalence and order-independence in Refiner merge"
```

---

### Task 3: Implement union-find and replace greedy merge loop

**Files:**
- Modify: `src/analysis/refiner.cpp`

**Step 1: Replace the greedy merge loop (lines 24–50) with union-find**

Replace the section between `// Pairwise equivalence:` and the `// Build registered types from groups` comment (lines 24–50 inclusive) with:

```cpp
    // Union-find for order-independent transitive equivalence.
    // parent[i] == i means i is a root.
    std::vector<size_t> parent(all_clusters.size());
    std::iota(parent.begin(), parent.end(), size_t{0});

    // Find with path compression
    std::function<size_t(size_t)> find = [&](size_t x) -> size_t {
        if (parent[x] != x) parent[x] = find(parent[x]);
        return parent[x];
    };

    // Unite two elements
    auto unite = [&](size_t x, size_t y) {
        size_t rx = find(x), ry = find(y);
        if (rx != ry) parent[rx] = ry;
    };

    // All-pairs comparison: for every cross-context pair, if equivalent, unite
    for (size_t i = 0; i < all_clusters.size(); ++i) {
        for (size_t j = i + 1; j < all_clusters.size(); ++j) {
            // Only merge across different contexts
            if (all_clusters[i].context == all_clusters[j].context) continue;

            if (types_are_equivalent(all_clusters[i].cluster,
                                     all_clusters[j].cluster,
                                     equivalence_threshold_)) {
                unite(i, j);
            }
        }
    }

    // Collect groups from union-find roots
    std::map<size_t, std::vector<size_t>> root_to_group;
    for (size_t i = 0; i < all_clusters.size(); ++i) {
        root_to_group[find(i)].push_back(i);
    }

    std::vector<std::vector<size_t>> groups;
    groups.reserve(root_to_group.size());
    for (auto& [root, members] : root_to_group) {
        groups.push_back(std::move(members));
    }
```

**Step 2: Add required includes**

Add at the top of refiner.cpp, after existing includes:

```cpp
#include <numeric>
#include <functional>
#include <map>
```

**Step 3: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL 351 tests pass (349 existing + 2 new).

**Step 4: Commit**

```bash
git add src/analysis/refiner.cpp
git commit -m "feat: replace greedy merge with union-find for order-independent type merging"
```

---

### Task 4: Verify no E2E golden file changes needed

**Files:**
- Read: `tests/e2e/` test files and golden files

The union-find produces the same result as the greedy algorithm when there is no transitive equivalence chain — it only differs when transitive closure matters. All existing test data has direct equivalences (identical field sets), so the output should be bit-for-bit identical.

**Step 1: Run full test suite and verify all 351 tests pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: 351 tests pass, 0 failures.

**Step 2: Commit (no-op if nothing changed)**

No commit needed if all tests pass without changes.

---

### Task 5: Remove the stale "order-dependent" comment from refiner.cpp

**Files:**
- Modify: `src/analysis/refiner.cpp`

**Step 1: Verify the old comment is gone**

The greedy merge comment (lines 24–28) was replaced in Task 3. Verify the new code has appropriate comments.

**Step 2: Update the header comment on `Refiner::refine()` if it mentions greedy/order-dependent behavior**

Check `src/analysis/refiner.h` — the class docstring says "runs pairwise equivalence checks." This is still accurate. No change needed.

**Step 3: Run all tests one final time**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: 351 tests pass.

**Step 4: Commit if any cleanup was done**

```bash
git add src/analysis/refiner.cpp src/analysis/refiner.h
git commit -m "chore: clean up stale comments after union-find migration"
```

(Only commit if there were actual changes.)
