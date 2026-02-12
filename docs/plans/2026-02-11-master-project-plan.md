# autoschema: Master Project Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan milestone-by-milestone.

**Goal:** Build a command-line tool that analyzes unknown JSON/NDJSON data and produces a comprehensive, machine-readable description of its structure, types, value characteristics, and object variants.

**Architecture:** A four-pass analysis pipeline (Collect, Cluster, Refine, Profile) that recursively analyzes JSON data at every depth. The output is a custom JSON format with a flat type array, discriminator metadata, and rich statistical profiles. Each pass uses the output of the previous one; every collection of objects anywhere in the tree gets the same full variant detection and profiling.

**Language:** C++20

**Tech Stack:**
- Build: CMake 3.20+
- JSON: nlohmann/json (header-only, lenient parsing support via its SAX API, NDJSON support)
- Testing: Google Test (via CMake FetchContent)
- CLI: CLI11 (header-only, modern C++)
- Regex: `<regex>` from the standard library (sufficient for format detection patterns; swap to RE2 later if profiling shows a bottleneck)

**Reference Documents:**
- Design document: `docs/plans/2026-02-11-autoschema-design.md`
- Research (data formats): `research/data-formats-research.md`
- Research (schema inference): `research/schema-inference-research.md`

---

## Milestones Overview

| # | Milestone | Summary | Depends On |
|---|-----------|---------|------------|
| 1 | Project Foundation | Build system, directory structure, dependencies, skeleton binary | — |
| 2 | JSON Parsing & Input Detection | Read files, detect format, parse to in-memory records, lenient fallback | 1 |
| 3 | Pass 1: Recursive Data Collection | Recursive walk, context paths, collection nodes, scalar accumulators | 2 |
| 4 | Pass 2: Variant Detection | Jaccard clustering, discriminator detection, value-based refinement | 3 |
| 5 | Pass 3: Contextual Refinement | Cross-context type merging, type splitting, structural relationships | 4 |
| 6 | Pass 4: Statistics & Format Detection | Per-field statistics, string format detection, cardinality classification | 5 |
| 7 | Output Serialization | Produce the specified custom JSON output format | 6 |
| 8 | CLI, Configuration & End-to-End Testing | Full command-line interface, configurable thresholds, E2E validation | 7 |
| 9 | Edge Cases, Robustness & Polish | All edge cases from design doc Section 8, performance, confidence | 8 |

---

## Milestone 1: Project Foundation

**Goal:** A compilable C++20 project with build system, dependencies fetched, directory structure established, and a trivial test that passes.

### Deliverables

- `CMakeLists.txt` at project root with C++20 standard, warnings enabled
- Dependencies fetched via CMake FetchContent:
  - nlohmann/json
  - Google Test
  - CLI11
- Directory structure:
  ```
  autoschema/
    CMakeLists.txt
    src/
      main.cpp
    include/
      autoschema/
    tests/
      CMakeLists.txt
    test_data/
  ```
- `src/main.cpp` that prints a version string and exits
- `tests/` with a single trivial test that compiles and passes
- The binary builds, runs, and all tests pass

### Key Decisions

- **C++20 without dogma**: Use modern features when they earn their place. `std::string_view` for non-owning string references, structured bindings where they clarify destructuring, `std::optional` or `std::variant` only when they genuinely simplify a specific situation (not as a style preference). Plain pointers, bools, and integers are fine.
- **No exceptions**: Functions signal errors via integer return codes (0 = success, non-zero = error) or bool (true = success). Output goes through reference/pointer parameters. At the boundary with nlohmann/json (which throws by default), use its no-throw APIs: `json::parse(input, nullptr, false)` returns null on failure; `json::accept(input)` checks validity without throwing.
- **nlohmann/json**: Use it for both parsing input and serializing output. Its `json` type serves as our in-memory representation of parsed records. For lenient parsing, we'll pre-process the input (strip comments/trailing commas) before handing it to the parser.
- **Static linking preferred**: Produce a single standalone binary with no runtime dependencies.

### Testing

- One smoke test: build the binary, run it, verify exit code 0.
- One unit test: trivial assertion to confirm the test framework works.

---

## Milestone 2: JSON Parsing & Input Detection

**Goal:** Read a file (or stdin), detect whether the input is NDJSON, a JSON array of records, or a single JSON object, parse it into a `std::vector<nlohmann::json>` of records, and handle lenient parsing fallback.

### Deliverables

- **Input reader** (`src/parser/input_reader.{h,cpp}`):
  - Read from file path or stdin into a string buffer
  - Strip UTF-8 BOM if present
- **Format detector** (`src/parser/format_detector.{h,cpp}`):
  - Enum: `InputFormat { ndjson, json_array, single_object }`
  - Peek at input to determine format (design doc Section 2.2 algorithm)
- **JSON parser** (`src/parser/json_parser.{h,cpp}`):
  - Strict parse attempt first
  - Lenient fallback: strip `//` and `/* */` comments, remove trailing commas, re-parse
  - Log warnings about non-standard features encountered
  - Return `std::vector<nlohmann::json>` of records
- **Result type**: A struct holding the parsed records + detected format + any warnings. Parse functions return `int` (0 on success). The struct is populated via output reference parameter.

### Testing

- **NDJSON detection and parsing**: multi-line input with one JSON object per line
- **JSON array detection and parsing**: `[{...}, {...}, {...}]`
- **Single object detection**: `{...}`
- **BOM stripping**: input prefixed with `EF BB BF`
- **Lenient parsing**: input with `//` comments, `/* */` comments, trailing commas
- **Empty input**: returns zero records
- **Whitespace-only input**: treated as empty
- **Error cases**: completely invalid JSON produces meaningful error messages

### Test Data Files

Create `test_data/` fixtures:
- `simple.ndjson` — 5-10 records, mixed types
- `simple_array.json` — same data as a JSON array
- `single_object.json` — one record
- `with_bom.json` — BOM-prefixed
- `with_comments.jsonc` — comments and trailing commas
- `empty.json` — empty file
- `design_doc_example.ndjson` — the 4-record example from design doc Section 5.6

---

## Milestone 3: Pass 1 — Recursive Data Collection

**Goal:** Walk all parsed records recursively, building collection nodes at each tree location that accumulate raw observations. No classification or clustering happens here — pure observation.

### Deliverables

- **Context path** (`src/analysis/context_path.{h,cpp}`):
  - Represents a location in the data tree: `root`, `root.orders[]`, `root.orders[].line_items[]`
  - Value type with string representation and equality/hashing
- **Scalar accumulator** (`src/analysis/scalar_accumulator.{h,cpp}`):
  - Accumulates statistics for scalar values at a tree location
  - Tracks: type counts (string/number/boolean/null), string value set, numeric min/max/sum/count, integer-only flag
  - For strings: collects values into a set (up to a configured limit), tracks whether each value parses as JSON
- **Collection node** (`src/analysis/collection_node.{h,cpp}`):
  - Represents all observations at one tree location
  - Stores: list of objects (as field-presence sets + raw field values), scalar accumulator, visit/null/absent counts
  - Child collection nodes for nested fields and array elements
- **Collector** (`src/analysis/collector.{h,cpp}`):
  - The Pass 1 driver
  - Takes `std::vector<nlohmann::json>` records, walks each one recursively
  - At each node: identifies scalar/object/array, dispatches to appropriate accumulator
  - Builds a tree of collection nodes keyed by context path
  - For arrays: collects all elements from all occurrences across all parent records into a single collection node (design doc Section 3.1)

### Key Data Structures

```
CollectionNode:
  context: ContextPath
  visit_count: size_t       // how many times this location was visited
  null_count: size_t        // how many times the value was null
  absent_count: size_t      // how many times the field was absent from parent

  // For objects at this location:
  objects: vector<ObjectObservation>  // field sets + raw values

  // For scalars at this location:
  scalars: ScalarAccumulator

  // For child fields (when objects are observed here):
  field_children: map<string, CollectionNode>

  // For array elements (when arrays are observed here):
  element_child: optional<CollectionNode>

ObjectObservation:
  field_names: set<string>           // field-presence vector
  field_values: map<string, json>    // raw values for clustering
```

### Testing

- Walk a flat list of uniform objects: all fields land in correct collection nodes
- Walk objects with optional fields: absent_count tracks correctly
- Walk nested objects: child collection nodes created at correct context paths
- Walk arrays of objects: elements accumulated into a single element collection node
- Walk deeply nested structure: context paths are correct (`root.a[].b.c[]`)
- Walk mixed types at same location: scalar accumulator records all types
- Null values: null_count incremented, not added to scalar values
- Numeric accumulator: min/max/sum/count correct across multiple values
- String accumulator: value set populated, JSON-in-string detected

---

## Milestone 4: Pass 2 — Variant Detection

**Goal:** At each collection node that contains objects, determine how many distinct types exist and which objects belong to which type. This is the most algorithmically important milestone.

### Deliverables

- **Discriminator detector** (`src/analysis/discriminator.{h,cpp}`):
  - Given a list of objects (field sets + values), find a field whose string values partition the objects into groups with distinct field sets
  - Candidate criteria: present in >=95% of objects, string type, low cardinality (2-50 unique values), partitions have meaningfully different field sets
  - Returns the best discriminator field (or none)
- **Jaccard clustering** (`src/analysis/jaccard_cluster.{h,cpp}`):
  - Compute Jaccard similarity between field-presence sets
  - Agglomerative clustering with configurable threshold (default 0.8)
  - Optimization: group objects with identical field sets first (O(n) via hashing), then cluster the distinct field-set groups
- **Value-based refinement** (`src/analysis/value_refinement.{h,cpp}`):
  - Within each cluster, check low-cardinality fields for sub-populations with different characteristics
  - Split clusters when partitions have meaningfully different field sets or value distributions
- **Variant detector** (`src/analysis/variant_detector.{h,cpp}`):
  - The Pass 2 driver — orchestrates the algorithm from design doc Section 6.1
  - First tries discriminator detection (the clean case)
  - Falls back to Jaccard clustering + value-based refinement
  - Runs at every collection node that contains objects
  - Returns a list of `TypeCluster` objects, each containing its member objects, optional discriminator info, and the union of field sets

### Key Data Structures

```
TypeCluster:
  objects: vector<ObjectObservation>
  field_union: set<string>             // union of all field names in cluster
  discriminator: optional<Discriminator>

Discriminator:
  field: string
  value: string
```

### Testing

- **Discriminator detection**: objects with `"type": "user"` and `"type": "org"` — clean split
- **Jaccard clustering**: objects with overlapping but distinct field sets (no discriminator) — cluster correctly
- **Mixed case**: some objects have discriminator, overlapping fields — discriminator takes priority
- **Single type**: all objects have similar fields — one cluster returned
- **Value-based refinement**: objects in one cluster that split on a status field with disjoint value sets
- **Identical field sets, different values**: relies on discriminator or value-based splitting
- **Edge case**: single object — one cluster with one member
- **Edge case**: empty collection — no clusters
- **Performance**: large collection (1000+ objects) with <100 distinct field-set shapes — completes quickly due to hash-grouping optimization
- **Design doc example**: the user/org example produces exactly 2 clusters with correct discriminators

---

## Milestone 5: Pass 3 — Contextual Refinement

**Goal:** Compare types across different parts of the tree. Merge equivalent types that appear at different context paths into a single type entry. Split types if context changes their meaning. Build the final type registry.

### Deliverables

- **Type equivalence checker** (`src/analysis/type_equivalence.{h,cpp}`):
  - Compare two TypeClusters from different context paths
  - Equivalent if: Jaccard similarity of field sets > 0.9, shared fields have similar type distributions, and if both have discriminators, the discriminator field name is the same
- **Type merger** (`src/analysis/type_merger.{h,cpp}`):
  - Unify equivalent types: merge context paths, combine member objects, merge statistics
- **Type registry** (`src/analysis/type_registry.{h,cpp}`):
  - Flat array of finalized types, each with an integer index
  - Each type tracks: contexts (where found), member objects, field union, discriminator, field-to-child-type mappings
  - Handles recursive/self-referential structures by tracking visited context-path patterns
- **Refinement driver** (`src/analysis/refiner.{h,cpp}`):
  - The Pass 3 driver
  - Collects all TypeClusters from all collection nodes (output of Pass 2)
  - Runs pairwise equivalence checks across different contexts
  - Merges equivalent types, splits context-dependent types
  - Records structural relationships (if Type A always contains a field whose value is Type B)
  - Assigns final integer indices and populates the type registry

### Testing

- **Same type at multiple paths**: an "address" object at `root.shipping_address` and `root.billing_address` with identical fields — merged into one type with both contexts listed
- **Different types at same path**: objects at `root.items[]` that were already split by Pass 2 — remain separate in registry
- **Structural relationships**: Type A has a field `"address"` whose values are always Type B — relationship recorded
- **Self-referential**: a tree node type with `"children": [array of same type]` — type references itself by index, no infinite loop
- **No merging needed**: all types at distinct paths are genuinely different — no merges, all remain separate
- **Design doc example**: the user/org types end up as index 0 and 1, both with context `["root"]`

---

## Milestone 6: Pass 4 — Statistics & Format Detection

**Goal:** With types finalized, compute per-type, per-field statistics. Detect string formats, classify cardinality, compute numeric/boolean/array statistics, detect JSON-in-strings.

### Deliverables

- **Format detector** (`src/analysis/format_detector.{h,cpp}`):
  - Priority-ordered format checking (design doc Section 6.2)
  - Formats: UUID, email, IPv4, IPv6, date-time, date, time, duration, URI, JSON-in-string
  - Early elimination: as soon as one value fails a format, eliminate it for the field
  - Returns the most specific matching format (or none)
- **Cardinality classifier** (`src/analysis/cardinality_classifier.{h,cpp}`):
  - Classify string fields: constant, categorical, unique, freeform (design doc Section 6.3)
  - Drives which statistics appear in output (value_distribution for categorical, sample_values for others)
- **Statistics computer** (`src/analysis/statistics.{h,cpp}`):
  - The Pass 4 driver
  - Iterates over each type in the registry, each field in each type
  - Computes per the type of data observed:
    - **All fields**: presence rate, count
    - **Strings**: unique_values, min_length, max_length, format, value_distribution (if categorical), sample_values
    - **Numbers**: min, max, mean, is_integer, unique_values
    - **Booleans**: true_rate
    - **Arrays**: length min/max/mean, element type(s)
  - Stores results in a `FieldDescriptor` structure on each type

### Key Data Structures

```
FieldDescriptor:
  presence: double                         // 0.0 to 1.0
  count: size_t
  is_uniform_type: bool                    // true = single type, false = union
  uniform_type: TypeRef                    // valid when is_uniform_type
  mixed_types: vector<TypeFrequency>       // valid when !is_uniform_type

  // String stats (populated when type includes string):
  unique_values: size_t                    // 0 if not applicable
  min_length: size_t
  max_length: size_t
  format: string                           // empty if no format detected
  value_distribution: map<string, double>  // empty if not categorical
  sample_values: vector<string>            // empty if no samples

  // Number stats (populated when type includes number):
  num_min: double
  num_max: double
  num_mean: double
  is_integer: bool

  // Boolean stats:
  true_rate: double                        // -1.0 if not applicable

  // Array stats:
  length_min: size_t
  length_max: size_t
  length_mean: double
  // element types follow same uniform/mixed pattern

  has_string_stats: bool    // flags for which stat groups are populated
  has_number_stats: bool
  has_boolean_stats: bool
  has_array_stats: bool

TypeRef:
  is_primitive: bool
  primitive_name: string    // "string", "number", "integer", "boolean", "null", "array"
  type_index: size_t        // index into types array (valid when !is_primitive)
```

### Testing

- **Format detection**: field with all UUIDs → `"format": "uuid"`; field with mix of UUIDs and non-UUIDs → no format
- **Format priority**: field with values that match both date and date-time → `"date-time"` (more specific)
- **JSON-in-string**: field with values that parse as JSON → `"format": "json"`
- **Cardinality classification**: 1 unique value → constant; 5 unique values in 1000 records → categorical; all unique → unique identifier
- **Value distribution**: categorical field with 3 values → distribution sums to 1.0
- **Sample values**: high-cardinality field → 10 representative samples
- **Number stats**: min/max/mean correct, is_integer true when all whole numbers
- **Boolean stats**: true_rate correct (e.g., 0.75 when 75% true)
- **Array stats**: length min/max/mean correct, element types detected
- **Presence rate**: field present in 80% of parent objects → presence 0.8
- **Null handling**: null values excluded from format/cardinality analysis but counted
- **Design doc example**: email field gets `"format": "email"`, age field gets correct min/max/mean

---

## Milestone 7: Output Serialization

**Goal:** Serialize the analysis results into the exact custom JSON format specified in the design document (Sections 5.1–5.5).

### Deliverables

- **Output serializer** (`src/output/serializer.{h,cpp}`):
  - Converts the type registry + field descriptors into a `nlohmann::json` object matching the output spec
  - **Top-level structure**: `meta`, `types`, `root`
  - **Meta**: `total_records`, `input_format`
  - **Types array**: each entry with `contexts`, `count`, `discriminator`, `fields`
  - **Field descriptors**: singular `type` vs plural `types` convention
  - **Type references**: primitive keywords as strings, type indices as integers
  - **Root descriptor**: single type (`type` + `count`) or multiple types (`types` array with frequencies)
  - Outputs as a JSON string (pretty-printed by default, compact as option)

### Testing

- **Design doc complete example** (Section 5.6): run the full pipeline on the 4-record user/org NDJSON input, compare output JSON against the expected output from the design doc
- **Single type root**: all records same type → root has singular `type` key
- **Multiple type root**: mixed records → root has plural `types` key with frequencies
- **Nested types**: types discovered in nested arrays appear in the flat types array with correct context paths
- **Field descriptor format**: uniform type → `"type"` key; mixed types → `"types"` key
- **Type references**: primitive fields use string keywords; object fields use integer indices
- **Null discriminator**: type without discriminator → `discriminator` is `null`
- **Round-trip validity**: output is valid JSON (parse it back without error)

---

## Milestone 8: CLI, Configuration & End-to-End Testing

**Goal:** A complete, usable command-line tool with configurable thresholds and comprehensive end-to-end test coverage.

### Deliverables

- **CLI interface** (`src/main.cpp` rewritten):
  - Usage: `autoschema [options] [file]`
  - Read from file argument or stdin if no file given
  - Options:
    - `--jaccard-threshold <float>` (default 0.8)
    - `--cardinality-threshold <int>` (default 50, for value_distribution inclusion)
    - `--sample-count <int>` (default 10, max sample values to include)
    - `--compact` (compact JSON output instead of pretty-printed)
    - `--version` / `--help`
  - Warnings printed to stderr, output to stdout
  - Exit code 0 on success, 1 on error
- **End-to-end test suite** (`tests/e2e/`):
  - Golden-file tests: run the tool on known inputs, compare output against expected `.json` files
  - Tests covering: NDJSON, JSON array, single object, nested structures, mixed types, multiple variants, discriminators, format detection, all statistic types
- **Test data** (`test_data/`):
  - Expand with richer fixtures representing real-world patterns:
    - API response with envelope and mixed record types
    - Log data (NDJSON) with variable fields
    - Deeply nested structure with arrays of mixed objects
    - Data with all detectable string formats (UUID, email, dates, etc.)

### Testing

- **stdin piping**: `cat file.json | autoschema` produces same output as `autoschema file.json`
- **All CLI options**: each option affects output as expected
- **Error messages**: invalid file path, malformed JSON → clear error on stderr, exit code 1
- **Large input**: 10,000+ record NDJSON file processes without error (no correctness check needed at this scale, just no crash/timeout)

---

## Milestone 9: Edge Cases, Robustness & Polish

**Goal:** Handle all edge cases from design doc Section 8, add confidence indicators, optimize performance where needed, ensure the tool is production-quality.

### Deliverables

- **Edge case handling** (modifications across existing files):
  - Empty input → empty schema with `total_records: 0`
  - Always-empty arrays → `element_type: "unknown"`
  - Always-null fields → type is `"null"`
  - Empty objects → valid type with zero fields
  - Single record → analysis works, stats are minimal
  - Circular/self-referential structures → cycle detection via context-path pattern tracking, type self-references by index
  - Very high cardinality at a single node → hash-grouping optimization already in place (M4), verify it handles millions of objects gracefully
- **Ambiguous variant boundaries**:
  - When clustering quality is low (many objects fall near the threshold), include a confidence indicator in the type metadata
- **Performance verification**:
  - Profile on a 100,000+ record dataset
  - Identify any bottlenecks (likely in Jaccard clustering or format detection)
  - Optimize if needed (e.g., switch format detection to compiled regexes or RE2)
- **Lenient parsing hardening**:
  - Test with real-world messy JSON: single-quoted strings (best-effort), Infinity/NaN replacement, duplicate keys
  - Ensure warnings are clear and actionable

### Testing

- One test per edge case listed above
- Performance benchmark: record wall-clock time for 100K records, ensure it completes in reasonable time (target: under 30 seconds for 100K simple flat records)
- Fuzz testing (optional): feed random/malformed input, verify no crashes or undefined behavior

---

## Cross-Cutting Concerns

### Error Handling Convention

No exceptions. Every function that can fail returns `int` (0 = success) or `bool` (true = success). Complex return data goes through output reference parameters. Error messages go to stderr. This applies throughout the codebase, including at the nlohmann/json boundary where we use its no-throw parse APIs.

Pattern:
```cpp
int parse_json_file(const std::string& path, std::vector<nlohmann::json>& out_records,
                    std::string& out_error);
// Returns 0 on success, non-zero on failure. out_error describes the problem.
```

### Testing Strategy

Every milestone includes unit tests written before or alongside the implementation (TDD within each milestone's detailed plan). Tests use Google Test and follow these conventions:

- Test files mirror source files: `src/parser/format_detector.cpp` → `tests/parser/format_detector_test.cpp`
- Test data fixtures live in `test_data/`
- Golden-file tests (E2E) compare serialized output against expected `.json` files
- Tests are runnable via `ctest` or `./build/tests/autoschema_tests`

### Commit Strategy

Each milestone should produce multiple commits at natural boundaries:
- After project skeleton compiles
- After each component's tests pass
- After each pass is integrated and working
- After CLI is functional

### Interface Design

Components communicate through well-defined interfaces:
- **Milestone 2 → 3**: `ParseResult { vector<json> records, InputFormat format, vector<string> warnings }`
- **Milestone 3 → 4**: `CollectionTree` (tree of `CollectionNode`s rooted at the top-level context)
- **Milestone 4 → 5**: `vector<pair<ContextPath, vector<TypeCluster>>>` (clusters per collection node)
- **Milestone 5 → 6**: `TypeRegistry` (flat array of finalized types with context paths and field mappings)
- **Milestone 6 → 7**: `TypeRegistry` enriched with `FieldDescriptor`s on each type
- **Milestone 7 → 8**: `nlohmann::json` output object (or serialized string)

This means each pass can be tested independently with mock inputs, and the pipeline can be validated incrementally.

### LLM Development Infrastructure

The project includes files specifically designed for continuity across Claude Code sessions:

- **`CLAUDE.md`** (project root): Build commands, code conventions, architecture overview, current state. Claude Code reads this automatically at the start of every session.
- **`docs/status.md`**: Living progress tracker — current milestone, completed milestones, known bugs, decisions made, learnings that affect future work. Updated at the end of every implementation session.
- **`docs/plans/`**: Milestone plans. The master plan lives here, and each milestone gets its own detailed plan before implementation begins.

The orchestration document (`docs/orchestration.md`) describes the full session workflow.

### Development with Claude Code

Each milestone is designed to be:
1. **Independently plannable** — can be broken into detailed TDD tasks in a separate planning session
2. **Testable in isolation** — produces verifiable output without needing later milestones
3. **Small enough for one session** — milestones 1-3 and 7-8 are straightforward; milestones 4-6 are algorithmically dense but well-specified
4. **Clearly bounded** — explicit deliverables and test criteria make "done" unambiguous

When planning each milestone in detail, use the design document's pseudocode as a specification. The algorithms in Sections 6.1–6.6 are precise enough to translate directly to C++.

---

## What This Plan Does NOT Cover (Future Extensions)

Per design doc Section 9, these are explicitly out of scope:
- Recursing into JSON-in-strings
- Streaming mode / bounded memory
- Sampling for enormous datasets
- JSON Schema export
- Type naming via LLM
- Schema diff
- Interactive mode
- Multiple output formats (TypeScript, Zod, Avro, Protobuf)

These can each become their own milestone after the core tool is complete.
