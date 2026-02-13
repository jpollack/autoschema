# autoschema: Responsiveness & Performance Master Plan

**Goal:** Make autoschema feel responsive from the first instant to the last, eliminate post-output hang, and reduce total execution time — without losing any functionality. The user should see feedback the moment the program starts, and the program should exit the moment output is printed.

**Architecture:** Same four-pass pipeline (Collect, Cluster, Refine, Profile). Changes target three areas: (1) progress indicator gaps at program start and end, (2) unnecessary memory retention causing slow destruction, (3) redundant data copies and algorithmic inefficiencies in the hot path. No new dependencies.

**Language:** C++20

**Tech Stack:** Same as previous (nlohmann/json, GoogleTest, CLI11, CMake FetchContent).

**Reference Documents:**
- Design document: `docs/plans/2026-02-11-autoschema-design.md`
- Previous DX plan: `docs/plans/2026-02-12-dx-performance-plan.md`
- Status: `docs/status.md`

**Constraints:**
- Total execution time must not increase. Every change must be time-neutral or faster.
- No functionality changes. Output for any given input must remain identical.
- All existing 427 tests must continue passing.

---

## Problem Analysis

Profiling with `~/providers.json` (21MB, 43,230 records) reveals:

| Phase | Time | Notes |
|-------|------|-------|
| File read | untracked | No progress indicator; ~1-2s of silence |
| Parse | 19.13s | First progress output appears only AFTER this completes |
| Collect | 18.22s | |
| **Cluster** | **36.91s** | **Bottleneck — O(k²) agglomerative clustering** |
| Refine | 23.78s | O(c²) all-pairs equivalence + copies |
| Stats | 4.90s | |
| Serialize | 0.00s | |
| Dump + destructors | ~13s | **The "hang" after output** |
| **Total** | **~116s** | |

**User Issue 1: "No output for a long time."** File read + parse = ~20s with zero feedback.

**User Issue 2: "Hangs at the end."** After `printf`, destructors run for: `result.records` (43K json objects), `collector` (full CollectionNode tree with ObjectObservation copies), `node_variants` (more copies), and `content` (21MB string). None freed early.

**Root cause of slow destruction:** ObjectObservation data (field names + full JSON field values) is copied 3 times through the pipeline — once in collector, once in jaccard_cluster, once in refiner — and the earlier copies are never freed until program exit.

---

## Milestones Overview

| # | Milestone | Summary | Depends On | Est. Impact |
|---|-----------|---------|------------|-------------|
| 1 | Instant Feedback & Clean Exit | Add read phase progress, free data eagerly after each pass | — | Fixes both UX issues |
| 2 | Eliminate Redundant Copies | Remove unnecessary string copy in parser, faster file read | 1 | ~2-3s faster |
| 3 | Index-Based Clustering | Replace ObjectObservation copies with index vectors in jaccard_cluster | 2 | ~10-20s faster |
| 4 | Optimized Agglomerative Merge | Priority-queue clustering, avoid vector erase, early termination | 3 | ~5-15s faster |
| 5 | Index-Based Refinement | Refiner uses indices into collector data instead of copying | 4 | ~5-10s faster, peak memory halved |

---

## Milestone 1: Instant Feedback & Clean Exit

**Goal:** Print progress the instant the program starts (before file read). Free all large data structures as soon as they're no longer needed so destruction after output is near-instant.

### Deliverables

- **`src/main.cpp`**: Add a `progress.start_phase("read")` / `progress.end_phase()` around the file reading block (lines 86-97). Include file size in the detail string when reading from a file.

- **`src/main.cpp`**: After each pipeline phase completes and its data is no longer needed, explicitly clear and shrink:
  1. After `parse_json()` returns (line 107): clear `content` (the raw 21MB string).
  2. After `collector.collect()` returns (line 122): save `result.records.size()` to a local, then clear `result.records`.
  3. After `refiner.refine()` returns (line 135): clear `node_variants`, then move-and-destroy `collector`.

  This requires saving `result.records.size()` and `result.format` before clearing, since they're used later by the serializer.

- **`src/progress.h`**: Add a `total_elapsed()` method that returns wall-clock time since the Progress object was constructed. Print a final `[total]` line after output is written.

### Data Lifetime Analysis

After parse:
- `content` — never used again → **clear immediately**

After collect:
- `result.records` — only `.size()` and `.format` used later → **save size/format, clear records**

After refine:
- `collector` — never used again → **move-destroy**
- `node_variants` — never used again → **clear**

After stats:
- `clear_objects()` already called (DX-4) → good

### Key Behavior

Before:
```
(20 seconds of silence)
[parse     ] 43230 records (19.13s)
...
[serialize ] done (0.00s)
(13 seconds of hanging)
```

After:
```
[read      ] 21.3 MB (0.08s)         ← instant
[parse     ] 43230 records (19.13s)
...
[serialize ] done (0.00s)
[total     ] 102.94s                  ← exits immediately
```

### Testing

- All 427 existing tests pass unchanged (output is identical; progress goes to stderr)
- New unit test: `Progress::total_elapsed()` returns a positive duration
- New E2E test: default mode output includes `[read` and `[total` phase lines
- New E2E test: `--quiet` still suppresses all progress including read and total
- Benchmark: run on `~/providers.json` and verify post-output delay is <0.5s (was ~13s)

---

## Milestone 2: Eliminate Redundant Copies

**Goal:** Remove the unnecessary 21MB string copy in `parse_json()` and replace the slow `ostringstream`-based file reading with direct `fread`.

### Deliverables

- **`src/parser/json_parser.cpp`**: Change `parse_json()` to take `std::string&` (mutable reference) instead of `const std::string&`. Remove the copy on line 169 (`std::string content = raw_content;`). Operate on the passed string directly. BOM stripping already modifies in-place. The lenient fallback creates its own copies (strip_comments, remove_trailing_commas) so those are fine.

- **`src/parser/json_parser.h`**: Update `parse_json` signature to take `std::string&`.

- **`src/parser/input_reader.cpp`**: Replace `ostringstream << file.rdbuf()` with a direct size-and-read approach:
  1. Open with `fopen` (or `ifstream`), seek to end to get file size.
  2. Pre-allocate `out_content` to the exact size.
  3. Read the entire file in one `fread` call.
  This avoids the intermediate `ostringstream` buffer and the copy from `ss.str()`.

### Testing

- All 427 existing tests pass unchanged
- Output is byte-for-byte identical for all inputs
- Benchmark: parse phase on `~/providers.json` is same or faster (not slower)

---

## Milestone 3: Index-Based Clustering

**Goal:** Replace `ObjectObservation` copies in `jaccard_cluster()` with index-based references. The clustering phase currently copies every ObjectObservation into TypeCluster results (line 95: `tc.objects.push_back(objects[oi])`). For 43K objects each with a `map<string, json>` of field values, this is the single largest unnecessary copy in the pipeline.

### Deliverables

- **`src/analysis/jaccard_cluster.h`** and **`src/analysis/jaccard_cluster.cpp`**: Change `jaccard_cluster()` return type. Instead of returning `vector<TypeCluster>` with copied objects, return `vector<IndexCluster>`:

  ```cpp
  struct IndexCluster {
      std::vector<size_t> object_indices;  // indices into the original objects vector
      std::set<std::string> field_union;
      std::optional<Discriminator> discriminator;
      double confidence = 1.0;
      bool confidence_is_set = false;
  };
  ```

  The clustering algorithm already works with indices internally (`field_set_map` maps to `vector<size_t>`). The change is simply to NOT dereference indices into copies at the end (remove lines 91-100, return index groups directly).

- **`src/analysis/variant_detector.h`** and **`src/analysis/variant_detector.cpp`**: Update `detect_variants()` to return `vector<IndexCluster>` instead of `vector<TypeCluster>`. The discriminator path and value-refinement path also need updating to work with indices.

- **`src/analysis/value_refinement.h`** and **`src/analysis/value_refinement.cpp`**: Update `refine_by_values()` to accept and return index-based clusters.

- **`src/analysis/discriminator.h`** and **`src/analysis/discriminator.cpp`**: Update `partition_by_field()` to return index-based partitions.

- **`src/analysis/variant_detector.h`**: Update `NodeVariants` to store `vector<IndexCluster>` instead of `vector<TypeCluster>`.

### Key Insight

The objects vector passed to `detect_variants()` is `const std::vector<ObjectObservation>&` — it's a reference to the collector's data. By storing indices instead of copies, clustering becomes a lightweight operation that just shuffles integers. The actual ObjectObservation data lives in the collector's CollectionNode tree and is read when needed.

### Testing

- All 427 existing tests pass unchanged (output is byte-for-byte identical)
- New unit tests for `IndexCluster` data structure
- Benchmark: cluster phase on `~/providers.json` is measurably faster

---

## Milestone 4: Optimized Agglomerative Merge

**Goal:** Replace the naive O(k³) agglomerative clustering loop with an optimized approach that uses a max-heap for pair selection and avoids vector erasure.

### Current Problem

`jaccard_cluster.cpp:57-86`:
- Inner loop scans all pairs O(k²) to find the best merge candidate
- `erase()` on lines 84-85 shifts all subsequent elements O(k) per merge
- Total worst case: O(k³) where k = distinct field-set groups
- For providers.json with many distinct field-set patterns, this is the 37s bottleneck

### Deliverables

- **`src/analysis/jaccard_cluster.cpp`**: Replace the merge loop with:
  1. **Pre-compute pairwise similarities** into a max-heap (priority queue) of `(similarity, i, j)` triples. Only pairs above threshold enter the heap.
  2. **Mark-based merging**: Instead of erasing from vectors, mark merged clusters as inactive. When popping from the heap, skip entries where either cluster is inactive.
  3. **Union update**: When merging cluster j into cluster i, compute new similarities between the merged cluster i and all remaining active clusters. Push new entries onto the heap.
  4. This reduces the merge loop from O(k³) to O(k² log k).

- **Early termination**: If the heap is empty (no pairs above threshold), stop immediately.

### Testing

- All 427 existing tests pass unchanged
- New unit test: clustering produces identical results to previous implementation on all existing test inputs
- Benchmark: cluster phase on `~/providers.json` is measurably faster (target: <15s, was 37s)

---

## Milestone 5: Index-Based Refinement

**Goal:** The refiner currently copies ObjectObservation data from TypeClusters into RegisteredTypes (lines 92-94). After Milestone 3, TypeClusters no longer exist (replaced by IndexClusters with indices). Propagate the index-based approach through the refiner so it references collector data directly.

### Deliverables

- **`src/analysis/type_registry.h`**: Change `RegisteredType::objects` from `vector<ObjectObservation>` to `vector<size_t>` (indices into a shared objects vector). Add a pointer/reference to the shared objects source.

- **`src/analysis/refiner.cpp`**: Update `refine()` to work with IndexClusters. Instead of copying objects into RegisteredType, store the merged index vectors. The refiner needs a reference to the collector's data to resolve indices during structural relationship detection.

- **`src/analysis/statistics.cpp`**: Update `compute_field_stats()` to dereference indices when iterating over objects. The statistics loop (line 62: `for (const auto& obs : type.objects)`) becomes an indexed lookup.

- **`src/analysis/type_registry.h`**: Update `clear_objects()` to clear the index vectors instead of ObjectObservation vectors.

- **`src/analysis/refiner.cpp`**: Update `split_by_context()` to work with indices.

### Impact

With indices throughout the pipeline:
- Collector owns the single copy of all ObjectObservation data
- Clustering, refinement, and statistics all reference it by index
- Peak memory drops from ~3x data size to ~1x data size
- Destruction is fast because only the collector's data needs freeing (freed eagerly in Milestone 1)

### Testing

- All 427 existing tests pass unchanged
- Output is byte-for-byte identical for all inputs
- Benchmark: total execution on `~/providers.json` target <60s (was 116s)

---

## Cross-Cutting Concerns

### Error Handling

Same as the rest of the project: no exceptions, return codes, no-throw nlohmann/json APIs.

### Testing Strategy

Each milestone includes tests written alongside implementation. Test files mirror source files. All existing 427 tests must continue passing. Output must be byte-for-byte identical for all inputs — these are pure performance/responsiveness improvements.

### Commit Strategy

Each milestone produces one commit at minimum. TDD order within milestones: failing test first, then implementation, then verify, then commit.

### Performance Verification

Every milestone includes a benchmark step: run `./build/autoschema ~/providers.json > /dev/null` and record stderr progress output. Total time must not increase. Milestones 3-5 should show measurable speedups.

---

## What This Plan Does NOT Cover

- Parallelization (threading statistics computation or variant detection) — requires careful design around shared state. Future plan.
- SAX-style streaming JSON parse+collect fusion — would eliminate intermediate `result.records` entirely but is an architectural redesign. Future plan.
- Memory-mapped file I/O — marginal benefit over direct fread for files under 1GB. Future if needed.
- Streaming/bounded-memory mode — architectural change, future plan.
- Additional output formats — feature work, separate plan.
