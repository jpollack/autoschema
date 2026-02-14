# autoschema Performance Analysis Report

**Date:** 2026-02-14
**Benchmark system:** Intel Core i7-10750H (6C/12T, 2.6 GHz base, 5.0 GHz turbo), 64 GB RAM
**Methodology:** `perf stat`, `perf record` with DWARF call graphs, pinned to isolated core 5 (`taskset -c 5`), RelWithDebInfo build (`-O2 -march=native -g`)

---

## 1. Current Performance Baselines

### Per-Phase Timing

| File | Size | Records | Read | Parse | Collect | Cluster | Refine | Stats | Serialize | **Total** |
|------|------|---------|------|-------|---------|---------|--------|-------|-----------|---------:|
| providers.json | 21 MB | 43,230 | 0.11s | 4.37s | 6.58s | 6.43s | 0.04s | 3.27s | 0.00s | **24.91s** |
| alpaca_data.json | 22 MB | 52,002 | 0.11s | 2.39s | 0.99s | 1.65s | 0.00s | 1.38s | 0.00s | **7.08s** |
| all_scripts_raw.json | 22 MB | 1 | 0.11s | 2.38s | 0.30s | 0.02s | 0.00s | 0.15s | 0.11s | **5.30s** |
| someobjs.ndjson | 11 MB | 10,000 | 0.09s | 2.73s | — | **>5 min** | — | — | — | **>5 min** |

### Naive Roofline

Raw file read throughput: **0.032s for 21 MB** (~656 MB/s from warm cache).

For a 21 MB input, the theoretical minimum is dominated by:
- **I/O:** ~0.03s (file read, warm cache)
- **Parse:** nlohmann/json theoretical floor ~0.5-1.0s (see Section 6)
- **One-pass analysis:** ~0.1-0.3s (single linear scan with O(1) per-element ops)
- **Serialize output:** ~0.01s

**Theoretical roofline: ~0.5-1.5s** for a 21 MB NDJSON file with homogeneous records.

Current performance for providers.json: **24.91s** — approximately **17-50x off roofline**.

### Hardware Counter Summary

| Metric | providers.json | alpaca_data.json | all_scripts_raw.json |
|--------|---------------|-----------------|---------------------|
| Wall time | 25.4s | 7.1s | 2.8s |
| CPU time | 8.0s user | 2.2s user | 2.5s user |
| **CPU utilization** | **0.33** | **0.33** | **0.99** |
| Instructions | 10.4B | 3.3B | 3.1B |
| IPC | 1.56 | 1.75 | 1.42 |
| L1 cache miss rate | 4.56% | 3.39% | 2.38% |
| LLC miss rate | **79.4%** | **52.5%** | 37.1% |
| Branch miss rate | 0.87% | 1.05% | 1.06% |

**Key observation:** providers.json and alpaca_data.json show CPU utilization of only 0.33 — the program is stalled on memory 67% of the time. LLC miss rate of 79% on providers.json confirms the bottleneck is memory latency, not computation.

---

## 2. Profile: Where Cycles Are Spent

### providers.json — Top Functions (perf record, self time)

| % | Function | Category |
|---|----------|----------|
| 15.8% | `__memcmp_avx2_movbe` | String comparison in std::map/set operations |
| 7.9% | `StatisticsComputer::compute_field_stats` | Stats pass inner loop |
| 5.9% | `malloc_consolidate` | Heap fragmentation from tree node allocations |
| 5.6% | `std::map<string,json>::find` | Lookup in `ObjectObservation.field_values` |
| 5.3% | `std::set<string>::_M_get_insert_unique_pos` | Inserting into string sets |
| 5.1% | `_int_malloc` | Heap allocation |
| 3.9% | `unlink_chunk` | Heap free-list management |
| 3.5% | `nlohmann::lexer::get` | JSON parsing (char-by-char) |
| 2.9% | `find_discriminator` | Discriminator detection |
| 2.6% | `_int_free` | Heap deallocation |
| 2.3% | `malloc` | Heap allocation |
| 2.3% | `json_value::destroy` | JSON object destruction |
| 2.2% | `lexer::scan_string` | JSON string scanning |
| 1.8% | `CollectionNode::observe_object` | Collection pass object recording |
| 1.4% | `string::push_back` | JSON lexer string building |

**Summary for providers.json:**
- **37% in heap operations** (malloc, free, consolidate, unlink) — a consequence of std::set/map node-based data structures
- **21% in string comparison** (memcmp) — dominated by map/set lookups using `std::string` keys
- **8% in statistics** — map lookups for `field_values` and `string_counts`
- **8% in JSON parsing** — nlohmann lexer character-by-character scanning
- **3% in discriminator** — redundant set operations

### all_scripts_raw.json — Top Functions

| % | Function | Category |
|---|----------|----------|
| 37.1% | `serializer::dump_escaped` | **Output serialization** |
| 18.7% | `lexer::get` | JSON parsing |
| 12.8% | `string::push_back` | JSON lexer string building |
| 8.9% | `lexer::scan_string` | JSON string scanning |
| 6.3% | `memmove` | String reallocations |

This file contains Star Trek episode scripts — enormous strings (30-60 KB each) stored in a flat object. The profile is dominated by **parsing the long strings** (40%) and **serializing them back** (37%) because the strings get stored as sample values in `field_values` and then re-serialized via `output.dump()`.

### alpaca_data.json — Top Functions

| % | Function | Category |
|---|----------|----------|
| 13.6% | `__memcmp_avx2_movbe` | String comparison (map/set) |
| 12.2% | `lexer::get` | JSON parsing |
| 6.9% | `compute_field_stats` | Stats pass |
| 6.8% | `string::push_back` | JSON lexer |
| 6.5% | `lexer::scan_string` | JSON string scanning |
| 6.4% | `set<string>::insert` | String set insertion |
| 5.1% | `malloc_consolidate` | Heap fragmentation |
| 4.3% | `unlink_chunk` | Heap free-list |
| 4.2% | `_int_malloc` | Allocation |

Mix of parsing overhead (~26%) and map/set overhead (~30%).

---

## 3. Critical Bottlenecks — Ranked by Impact

### 3.1. CRITICAL: ObjectObservation Data Structure (collection_node.h:17-21)

```cpp
struct ObjectObservation {
    std::set<std::string> field_names;                    // Red-black tree of strings
    std::map<std::string, nlohmann::json> field_values;   // Red-black tree of string→json
    std::string source_context;
};
```

This is the root cause of most performance problems. Every object observation stores:
- `field_names`: A `std::set<std::string>` — each insertion allocates a tree node + copies the string
- `field_values`: A `std::map<std::string, nlohmann::json>` — each insertion allocates a tree node + copies the key string + deep-copies the JSON value

For providers.json with 43K records × ~30 fields = **~1.3 million tree node allocations** just for `field_names`, plus another **~1.3 million** for `field_values`, each containing a heap-allocated string key and a JSON value.

**Impact:** This single data structure is responsible for:
- The 37% malloc/free overhead (tree nodes)
- The 21% memcmp overhead (tree comparisons use string comparison)
- The 79% LLC miss rate (tree nodes scattered across heap)
- The 0.33 CPU utilization (stalled on memory latency)

**Potential fix:** Replace with a flat representation:
- `field_names` → `std::vector<uint32_t>` of interned field IDs (sorted)
- `field_values` → `std::vector<std::pair<uint32_t, ValueRef>>` where `ValueRef` is a tagged union or index into a value store
- String interning: All field names stored once in a global string table; observations reference by integer ID

**Estimated improvement:** 3-5x for collect+cluster+stats phases.

### 3.2. CRITICAL: nlohmann/json Parsing (json_parser.cpp, 19-31% of wall time)

nlohmann/json processes input character by character (`lexer::get`), builds DOM objects with heap-allocated containers (`std::map` for objects, `std::vector` for arrays), and copies every string.

For providers.json (21 MB, 43K records): **4.37s** in parse phase alone.
For all_scripts_raw.json (22 MB, 1 record): **2.38s**.

**Observation:** The 22 MB all_scripts file parses in 2.38s → ~9.2 MB/s. State-of-the-art JSON parsers (simdjson) achieve **2-4 GB/s** on comparable hardware. We're **200-400x slower than possible**.

However, autoschema requires a DOM representation for its analysis passes. simdjson's on-demand API would require restructuring the analysis pipeline. A more practical approach:

**Potential fixes (in order of effort/reward):**
1. **Replace nlohmann parse with simdjson DOM parse** — simdjson builds a complete DOM, roughly 10-20x faster than nlohmann for the parse step. Estimated improvement: parse goes from 4.4s → 0.2-0.4s.
2. **Avoid double-storing field values** — Currently we parse into `nlohmann::json` DOM, then copy field values into `ObjectObservation.field_values`. If we could reference the parsed DOM directly (keeping it alive), we eliminate the copy.
3. **NDJSON-specific optimization** — For NDJSON input, `parse_ndjson()` currently copies the entire content into a `std::istringstream` (line 106), then copies each line via `std::getline` + `substr`. Could instead parse directly from the buffer using offsets.

### 3.3. CRITICAL: Jaccard Clustering O(G²) (jaccard_cluster.cpp:82-90)

```cpp
for (size_t i = 0; i < n; ++i) {
    for (size_t j = i + 1; j < n; ++j) {
        double sim = jaccard_similarity(cluster_field_unions[i], cluster_field_unions[j]);
        if (sim >= threshold) {
            heap.push({sim, i, j});
        }
    }
}
```

Where G = number of distinct field sets. For providers.json (G ~ small, ~4 types), this is fast (6.43s is mostly discriminator detection). But for pathological data like someobjs.ndjson (G = 10,000 distinct field sets), this becomes G² = 100 million comparisons × O(F) per comparison = **unbounded runtime**.

**Potential fixes:**
1. **MinHash/LSH approximation** — Compute MinHash signatures for each field set, use locality-sensitive hashing to find candidate pairs. Reduces to O(G × bands × rows) instead of O(G²).
2. **Early field-count filtering** — If `|a| / |b| > 1/(threshold)`, Jaccard can't reach threshold. Pre-sort by field count and only compare within plausible ranges.
3. **Bit-set representation** — Represent field sets as bit vectors (after interning field names to integers). Jaccard becomes a popcount operation — SIMD-friendly, ~100x faster than set intersection.

### 3.4. HIGH: Statistics Pass Map Lookups (statistics.cpp:62-109)

The inner loop of `compute_field_stats` does:
```cpp
for (const auto* obs_ptr : type.object_ptrs) {
    if (obs.field_names.count(field_name) == 0) continue;    // set lookup: O(log F)
    auto vit = obs.field_values.find(field_name);              // map lookup: O(log F)
    string_counts[s]++;                                        // map lookup: O(log U)
    unique_nums.insert(v);                                     // set insert: O(log N)
}
```

Four tree operations per observation. With 43K records × 30 fields, that's ~5.2 million iterations with 4 tree lookups each = **~20 million O(log n) tree operations** — terrible for cache locality.

**Potential fixes:**
1. **Replace `std::map<string, size_t> string_counts` with `std::unordered_map`** — O(1) amortized instead of O(log n). Immediate win.
2. **Replace `std::set<double> unique_nums` with `std::unordered_set<double>`** — Same.
3. **Columnar iteration** — Instead of iterating per-field over all observations (requiring field_values map lookup per obs), restructure so that field values are stored in a columnar layout: `vector<json>` per field. One pass to populate columns, then stats per column with no map lookups.
4. **Eliminate `field_names.count()` check** — If we have the field_values map, the find() already tells us if the field is present. The separate `field_names` check is redundant.

### 3.5. HIGH: NDJSON Double-Copy (json_parser.cpp:104-127)

```cpp
static int parse_ndjson(const std::string& content, ...) {
    std::istringstream stream(content);    // Copies entire content into stringstream
    std::string line;
    while (std::getline(stream, line)) {   // Copies each line
        std::string trimmed = line.substr(start, ...);  // Copies again
        auto parsed = nlohmann::json::parse(trimmed, ...);
    }
}
```

For a 21 MB file, this creates:
- One 21 MB copy (istringstream)
- 43K line copies (~21 MB total)
- 43K trimmed copies (~21 MB total)

**Potential fix:** Parse directly from the content buffer using `string_view`:
```cpp
size_t pos = 0;
while (pos < content.size()) {
    size_t end = content.find('\n', pos);
    string_view line(content.data() + pos, end - pos);
    // trim and parse line directly — no copies
}
```

### 3.6. HIGH: observe_object Deep Copies (collection_node.cpp:8-16)

```cpp
void CollectionNode::observe_object(const nlohmann::json& obj, const std::string& src) {
    ObjectObservation obs;
    for (auto& [key, val] : obj.items()) {
        obs.field_names.insert(key);       // String copy into set
        obs.field_values[key] = val;       // String copy + JSON deep copy into map
    }
    obs.source_context = source_context;
    objects_.push_back(std::move(obs));
}
```

Every field name is copied (once into `field_names`, once as map key in `field_values`). Every field value undergoes a full JSON deep copy. For providers.json: 43K records × 30 fields = ~1.3M string copies + 1.3M JSON deep copies.

**Potential fix:** Keep the parsed `nlohmann::json` record alive through the analysis pipeline. Store a pointer to the original parsed record and the original JSON object node — no copies needed. `field_names` can be extracted on-the-fly from the JSON object's keys.

### 3.7. MEDIUM: Discriminator Detection Redundancy (discriminator.cpp:54-110)

`find_discriminator` iterates all objects multiple times:
- First loop (lines 62-64): Collect all field names — O(M × F)
- Per-field loop (lines 69-103): For each candidate field, scan all objects twice (presence check + value extraction), then partition and measure distinctness
- Total: O(F × M) minimum, potentially O(F × M × F) for distinctness measurement

For providers.json with 43K records and ~30 fields, this is ~1.3M iterations just for the presence check, repeated for each candidate field.

**Potential fix:** Pre-build a per-field value index during collection. When discriminator detection runs, it can look up precomputed presence counts and value distributions in O(1) instead of scanning all objects.

### 3.8. MEDIUM: Collector Absent-Field Tracking (collector.cpp:38-43)

```cpp
for (auto& [field_name, child_node] : node.field_children_mut()) {
    if (!present_fields.count(field_name)) {
        child_node.observe_absent();
    }
}
```

For every object, iterates ALL known field children — not just the ones in this object. If a type has 100 unique fields but each record has 30, this does 70 unnecessary iterations per record. Over 43K records: ~3 million wasted iterations.

**Potential fix:** Track absent count as `total_visits - present_count` (computed once at the end) instead of incrementing per-object.

### 3.9. MEDIUM: Output Serialization for Large Strings (all_scripts_raw.json profile)

`nlohmann::json::dump()` calls `dump_escaped()` for every string value, which processes each character individually to check for characters needing JSON escaping. For the Star Trek scripts file, this is **37% of total runtime** because sample values contain 30-60 KB strings that get escaped character by character.

**Potential fix:**
1. Don't store the actual enormous string values — store a truncated preview or hash for sample values
2. Use a streaming JSON writer instead of building then dumping
3. `max_string_values` config already exists; add a `max_string_length` config to cap stored string length

### 3.10. LOW: std::set for field_names in ObjectObservation

`std::set<std::string>` is used for `field_names` in `ObjectObservation`. This is queried via `.count()` in many places. A sorted `std::vector<std::string>` with binary search, or better, a sorted `std::vector<uint32_t>` of interned IDs, would have much better cache locality.

---

## 4. Architectural Improvements

### 4.1. String Interning

A global string intern table maps field names to integer IDs. All observation data stores integer IDs instead of strings. Benefits:
- Field set comparison becomes integer set comparison (fast)
- Jaccard similarity on bit vectors (SIMD popcount)
- Map lookups become array indexing
- Eliminates ~60% of string copies and comparisons

**Implementation:** A simple `std::unordered_map<std::string, uint32_t>` + `std::vector<std::string>` reverse mapping. Assign IDs during collection, use IDs everywhere downstream.

### 4.2. Columnar Storage for Field Values

Instead of per-object maps (`field_values: map<string, json>`), store per-field vectors:
```
FieldColumn {
    field_id: uint32_t
    values: vector<pair<object_index, json>>  // sparse: only present values
}
```

Benefits:
- Stats pass iterates one contiguous vector per field (cache-friendly)
- No per-object map lookup
- Natural parallelism: each field column independent

### 4.3. Avoid Storing Full JSON Values

The current design stores full `nlohmann::json` values for every field of every object. Most of this data is only needed for:
- String value counting (statistics)
- Discriminator detection (string value checking)
- Sample value extraction

**Alternative:** During collection, extract only what's needed:
- For strings: store the string value (or a hash + truncated preview)
- For numbers: store the numeric value
- For booleans: store the boolean
- For arrays: store length + element type counts
- For objects: store a type reference

This avoids storing the full JSON tree for nested values.

### 4.4. Parallel Per-Type Statistics

The stats pass iterates types independently:
```cpp
for (size_t i = 0; i < registry.size(); ++i) {
    for (const auto& field_name : type.field_union) {
        compute_field_stats(type, field_name);
    }
}
```

Types are independent — this is embarrassingly parallel. Even a simple `#pragma omp parallel for` or `std::for_each(std::execution::par, ...)` would utilize all 6 cores.

### 4.5. Replace nlohmann/json with simdjson

simdjson provides:
- **DOM parsing** at 2-4 GB/s (vs nlohmann's ~10 MB/s)
- **On-demand parsing** that avoids building a full DOM
- SIMD-accelerated string scanning, structural character detection

The DOM API is closest to a drop-in replacement. On-demand would require more restructuring but could eliminate the need to store parsed records entirely.

---

## 5. Quick Wins (Low Effort, Measurable Impact)

These changes require minimal code modification:

| # | Change | Location | Expected Impact |
|---|--------|----------|----------------|
| 1 | `std::map<string,size_t> string_counts` → `std::unordered_map` | statistics.cpp:40 | 1-3% total time |
| 2 | `std::set<double> unique_nums` → `std::unordered_set` | statistics.cpp:49 | <1% total time |
| 3 | Remove redundant `field_names.count()` before `field_values.find()` | statistics.cpp:64 | 1-2% total time |
| 4 | NDJSON zero-copy line splitting (string_view) | json_parser.cpp:104-127 | 5-10% for NDJSON inputs |
| 5 | `std::map<string,json> elem_type_counts` → small array | statistics.cpp:58 | <1% (6 fixed type names) |
| 6 | Add `--max-string-length` to cap stored string values | collection_node.cpp:12 | Large impact for text-heavy files |
| 7 | Compute absent count as `visits - present` instead of per-object | collector.cpp:38-43 | 2-5% for wide schemas |
| 8 | `std::map<string,vector<size_t>>` → `std::unordered_map` in discriminator | discriminator.cpp:12 | <1% |

---

## 6. Medium Effort, High Impact Changes

| # | Change | Expected Impact |
|---|--------|----------------|
| 1 | **String interning** — intern all field names to uint32_t IDs | 20-40% total improvement |
| 2 | **Keep parsed records alive** — reference original JSON DOM instead of copying into ObjectObservation | 30-50% reduction in collect phase |
| 3 | **Bit-vector field sets** — represent field sets as bit vectors for Jaccard | 10x faster clustering, fixes pathological cases |
| 4 | **Replace nlohmann parse with simdjson DOM** | 80-90% reduction in parse phase |
| 5 | **Columnar field value storage** | 50% reduction in stats phase |

---

## 7. Scaling Pathology: someobjs.ndjson

The 11 MB `someobjs.ndjson` file (10K records, each with random field names) causes the tool to hang for >5 minutes in the cluster phase. With 10K distinct field sets, the O(G²) pairwise comparison generates 50 million Jaccard computations, each O(F) for ~20 fields.

This is the most severe scaling issue. The bit-vector + MinHash/LSH approach (Section 3.3) is essential for production robustness. Alternatively, a hard cap on G (e.g., if distinct field sets > 1000, skip clustering and treat all objects as one type) would prevent hangs at the cost of analysis quality.

---

## 8. Profiling Infrastructure Recommendations

To support ongoing performance work, the codebase would benefit from:

1. **`--timing` flag** — Print per-phase wall time and CPU time to stderr (the Progress class already does wall time; add CPU time via `clock_gettime(CLOCK_PROCESS_CPUTIME_ID)`)

2. **Built-in phase instrumentation** — `std::chrono::steady_clock` timestamps at phase boundaries, reported in a machine-readable format (JSON to stderr with `--timing=json`)

3. **Allocation counting** — A custom allocator or `malloc` hook that counts allocations per phase (or simply track via `mallinfo2()` before/after each phase)

4. **Benchmark suite** — A script that runs the tool on a set of representative files and reports per-phase timing. Files should cover:
   - Homogeneous records (alpaca_data.json)
   - Polymorphic records (providers.json)
   - Wide/sparse schemas
   - Large strings (all_scripts_raw.json)
   - Pathological field diversity (synthetic)

5. **Regression gate** — CI check that ensures providers.json runtime stays below a threshold (e.g., 30s on reference hardware)

---

## 9. Estimated Impact of Combined Optimizations

Projecting providers.json (21 MB, 43K records, current 24.9s):

| Optimization | Phase Impact | Cumulative Total |
|-------------|-------------|-----------------|
| Baseline | — | 24.9s |
| simdjson DOM parsing | Parse: 4.4s → 0.4s | 20.9s |
| Zero-copy NDJSON line split | Parse: small additional | 20.5s |
| Keep parsed DOM alive (no field_values copy) | Collect: 6.6s → 2.0s | 15.9s |
| String interning (field names → IDs) | Collect+Cluster+Stats: -40% | 10.0s |
| unordered_map for string_counts | Stats: 3.3s → 2.5s | 9.2s |
| Columnar field storage | Stats: 2.5s → 1.0s | 7.7s |
| Bit-vector Jaccard | Cluster: 6.4s → 0.5s | 1.8s |
| Parallel stats (6 cores) | Stats: 1.0s → 0.2s | 1.0s |

**Projected optimized total: ~1.0-1.5s** — within 2-3x of the theoretical roofline.

---

## 10. Summary: The Three Big Wins

1. **Replace nlohmann/json parsing with simdjson** — eliminates the #1 time sink for text-heavy files and cuts parse phase by 80-90%

2. **Restructure ObjectObservation to avoid tree-based containers** — string interning + flat vectors instead of `std::set<string>` and `std::map<string,json>`. This is the single change with the largest impact across all phases, eliminating the heap allocation storm (37% of cycles) and cache miss epidemic (79% LLC miss rate)

3. **Bit-vector field sets for Jaccard clustering** — fixes the O(G²×F) pathological scaling and makes clustering SIMD-friendly

These three changes together would move the tool from **25s to ~1-2s** on the providers.json benchmark — a 12-25x improvement, approaching the theoretical roofline.

---

## Appendix A: all_scripts_raw.json Output Observations

This file contains a single JSON object with 6 keys (DS9, TOS, TAS, TNG, VOY, ENT), each containing a dict mapping "episode N" keys to enormous HTML strings (30-60 KB per episode). The tool detects 5 types:
- root: 6 fields (the show names)
- DS9: 176 fields (episode 0 through episode 175) — merged with TNG (176 eps) and VOY (160 eps) since field pattern overlaps
- ENT: 97 fields
- TOS: 80 fields
- TAS: 22 fields

The JSON Schema output produces a schema with each episode as a separate string property with minLength/maxLength constraints. This is technically correct (each episode key IS a distinct string-typed property) but likely not what a user would want — they'd expect the tool to recognize "episode N" as a pattern and represent it as a single `additionalProperties` schema. This is a **semantic limitation**: the tool treats each distinct key as a distinct field, which is the right default for structured data but produces poor results for "dictionary-pattern" objects where keys are data, not schema.

## Appendix B: Raw perf report files

- `/tmp/perf_providers.data` — providers.json profile
- `/tmp/perf_scripts.data` — all_scripts_raw.json profile
- `/tmp/perf_alpaca.data` — alpaca_data.json profile

View with: `perf report -i /tmp/perf_providers.data`
