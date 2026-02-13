# autoschema: Pipeline Quality & Performance Master Plan

**Goal:** Address 7 known limitations in the autoschema pipeline — fixing the biggest output quality gap (array element type references), improving algorithmic correctness (confidence scores, order-independent merging), and optimizing performance (hand-rolled format matchers, single-pass statistics). Also implement the deferred context-based type splitting from design doc Section 4.

**Architecture:** Same four-pass pipeline (Collect, Cluster, Refine, Profile). Changes are surgical — each milestone modifies 1-4 files with clear before/after behavior. No new dependencies.

**Language:** C++20

**Tech Stack:** Same as original (nlohmann/json, GoogleTest, CLI11, CMake FetchContent).

**Reference Documents:**
- Design document: `docs/plans/2026-02-11-autoschema-design.md`
- Original master plan: `docs/plans/2026-02-11-master-project-plan.md`
- Status: `docs/status.md` (known limitations section)

---

## Milestones Overview

| # | Milestone | Summary | Depends On |
|---|-----------|---------|------------|
| 1 | Array Element Type References | Wire type-index refs for arrays-of-objects in Refiner, Statistics, and both serializers | — |
| 2 | Value-Refined Cluster Confidence | Set confidence=1.0 for discriminator-based sub-clusters instead of Jaccard distance | — |
| 3 | Order-Independent Type Merging | Replace greedy forward-pass with union-find in Refiner | — |
| 4 | Hand-Rolled Format Matchers | Replace `std::regex` with manual parsers for UUID, email, IPv4, date-time, date | — |
| 5 | Single-Pass Statistics & Context Splitting | Merge 6 stat passes into 1; implement context-based type splitting | 1 |

---

## Milestone 1: Array Element Type References

**Goal:** When an array contains objects of a known registered type, emit a type-index reference (native: `"element_type": 2`) or `$ref` (JSON Schema: `"items": {"$ref": "#/$defs/items"}`) instead of the generic `"object"`.

### Deliverables

- **`src/analysis/type_registry.h`**: Add `std::map<std::string, std::vector<size_t>> array_element_type_refs` to `RegisteredType`. Uses `vector<size_t>` because arrays may contain multiple registered types (polymorphic).
- **`src/analysis/refiner.cpp`**: In `detect_structural_refs()`, after the existing field-children loop, add element-child handling: for each field child that has an `element_child()` with registered types, populate `array_element_type_refs[field_name]`.
- **`src/analysis/statistics.cpp`**: In `compute_field_stats()` array section, when element type is `"object"`, look up `array_element_type_refs` and set `uniform_element_type.is_primitive = false` with proper `type_index`. Handle polymorphic case via `mixed_element_types`.
- **`src/output/json_schema_serializer.cpp`**: In array items emission, check `uniform_element_type.is_primitive` and emit `$ref` for registered types. Handle mixed element types in `anyOf`.

### Key Data Flow

```
CollectionNode tree (Pass 1)
  └─ root has field_children["orders"] → child node
       └─ child has element_child() → element node at "root.orders[]"
            └─ element node has objects → registered as type in Pass 2/3

Refiner::detect_structural_refs() walks the tree:
  For root type: field_children["orders"].has_element_child()
    → element_child context = "root.orders[]"
    → lookup in context_to_types → found type index
    → root_type.array_element_type_refs["orders"] = {type_index}

StatisticsComputer: when computing array field stats
  → elem_type_counts["object"] > 0 && array_element_type_refs.count("orders")
  → fd.uniform_element_type.is_primitive = false
  → fd.uniform_element_type.type_index = ref

Serializers: uniform_element_type.is_primitive == false
  → native: "element_type": type_index
  → JSON Schema: "items": {"$ref": "#/$defs/name"}
```

### Testing

- Unit: `refiner_integration_test.cpp` — verify `array_element_type_refs` populated for nested_orders
- Unit: `json_schema_serializer_test.cpp` — array with object element type → `$ref` in items
- E2E: update `test_data/expected/nested_orders.expected.json` golden file
- Integration: full pipeline on nested_orders → JSON Schema `"items": {"$ref": "#/$defs/orders"}`

---

## Milestone 2: Value-Refined Cluster Confidence

**Goal:** When value-based refinement (in `refine_by_values()`) splits a Jaccard cluster into sub-clusters, preserve confidence=1.0 instead of overwriting with misleading Jaccard inter-cluster distance.

### Deliverables

- **`src/analysis/type_cluster.h`**: Add `bool confidence_is_set = false` to `TypeCluster`.
- **`src/analysis/value_refinement.cpp`**: After splitting (line 56), set `confidence = 1.0` and `confidence_is_set = true` on each sub-cluster.
- **`src/analysis/variant_detector.cpp`**: In confidence computation loop (lines 65-79), skip clusters where `confidence_is_set` is true.

### Why This Matters

Value-refined sub-clusters often have identical field unions (they were in the same Jaccard cluster). Jaccard distance between them ≈ 0, producing confidence ≈ 0. But value discrimination (like splitting by a `status` field) is a clean, high-confidence signal. The confidence score should reflect this.

### Testing

- Unit: objects with identical field sets but disjoint `status` values → value refinement splits → sub-clusters have confidence 1.0
- Regression: existing variant detector tests pass unchanged

---

## Milestone 3: Order-Independent Type Merging

**Goal:** Replace the greedy forward-pass pairwise merge in `Refiner::refine()` with a union-find algorithm that produces deterministic, order-independent equivalence classes.

### Deliverables

- **`src/analysis/refiner.cpp`**: Replace lines 29-50 (greedy merge loop) with:
  1. Union-find data structure (parent array, find with path compression, unite)
  2. All-pairs comparison: for every cross-context pair, if `types_are_equivalent()`, unite them
  3. Collect groups from union-find roots
- Add `#include <numeric>` for `std::iota`

### Why This Matters

Current algorithm compares each cluster only against the representative (first) member of each group. Transitive equivalence isn't guaranteed: if A≈C and B≈C but A≉B, the result depends on iteration order. Union-find handles transitive closure correctly.

### Testing

- New: construct 3 clusters where A≈C and B≈C but A≉B → verify all three merge into one group
- New: verify result is identical regardless of input order (shuffle and re-run)
- Regression: all existing refiner tests pass unchanged

---

## Milestone 4: Hand-Rolled Format Matchers

**Goal:** Replace `std::regex_match()` with hand-written character-by-character parsers for the 5 highest-frequency string formats. Keep `std::regex` for rare/complex formats.

### Deliverables

- **`src/analysis/string_format_detector.cpp`**: Add hand-rolled matchers in the anonymous namespace, update `test_format()` dispatch:
  - `is_uuid()` — length==36, hyphen at positions 8/13/18/23, hex elsewhere
  - `is_email()` — find `@`, validate local part (`[a-zA-Z0-9._%+-]`), domain with dot, TLD ≥ 2 alpha
  - `is_ipv4()` — parse 4 dot-separated integers, each 0-255
  - `is_datetime()` — YYYY-MM-DDThh:mm:ss with optional fractional seconds and timezone
  - `is_date()` — exactly 10 chars, `YYYY-MM-DD` pattern
- Keep `std::regex` for: IPv6, time, duration, URI

### Why This Matters

`std::regex` uses a backtracking NFA engine that's 10-100x slower than hand-rolled validation for simple patterns. With 100K+ string values and many string fields, format detection becomes the performance bottleneck. Hand-rolled matchers are O(n) with tiny constant factors.

### Testing

- All tests in `string_format_detector_test.cpp` must pass with zero behavior changes
- Behavior must be identical to regex versions for all edge cases

---

## Milestone 5: Single-Pass Statistics & Context Splitting

### 5a. Single-Pass Statistics

**Goal:** Merge the 6 separate passes over `type.objects` in `compute_field_stats()` into a single loop.

**Deliverables:**
- **`src/analysis/statistics.cpp`**: Rewrite `compute_field_stats()` with one loop that accumulates type counts, string values/lengths, number min/max/sum, boolean true counts, and array lengths/element types simultaneously. Post-loop logic (type determination, format detection, cardinality, etc.) reads from local accumulators.

### 5b. Context-Based Type Splitting

**Goal:** Implement the "Split" case from design doc Section 4: when objects at the same context path appear in fundamentally different parent contexts that change their meaning, split them into separate types.

**Deliverables:**
- **`src/analysis/collection_node.h`**: Add `ContextPath source_context` to `ObjectObservation`.
- **`src/analysis/collector.cpp`**: Set `source_context` on each observation during walk.
- **`src/analysis/refiner.h`**: Add `split_by_context()` private method.
- **`src/analysis/refiner.cpp`**: Implement split logic after `detect_structural_refs()`:
  1. For each type with multiple contexts and no discriminator
  2. Group objects by `source_context`
  3. Check if value distributions differ significantly across context groups
  4. If so, split into separate registered types (one per context group)

### Testing

**Single-pass:** All existing tests pass with identical output (behavioral equivalence).

**Context splitting:**
- New: two contexts with similar fields but different value distributions → split into separate types
- New: two contexts with discriminator → do NOT split
- New: two contexts with identical distributions → do NOT split

---

## Cross-Cutting Concerns

### Error Handling

Same as original project: no exceptions, return codes, no-throw nlohmann/json APIs.

### Testing Strategy

Each milestone includes tests written alongside implementation. Test files mirror source files. All existing 341 tests must continue passing.

### Commit Strategy

Each milestone produces one commit at minimum. Larger milestones (1, 5) may have intermediate commits.

---

## What This Plan Does NOT Cover

- Tuple detection (design doc Section 6.6) — low priority
- Abbreviated IPv6 detection — nice-to-have
- Streaming/sampling for large files — future
- Additional output formats (TypeScript, Zod, Avro, Protobuf) — future
- JSON-in-string recursion — future
- Schema diff — future
