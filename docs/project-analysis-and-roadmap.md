# autoschema: Project Analysis and Feature Roadmap

## 1. How We Got Here

autoschema began as a design spec for a four-pass JSON analysis tool and was built across 29 milestones in five development phases over four days of intensive work. Each phase had clear goals, and the final product is a production-grade CLI tool that processes 21 MB / 43K records in under one second.

### Phase 1: Core Tool (Milestones 1-9)

The original nine milestones built the complete analysis pipeline from scratch:

1. **Project Foundation** — CMake build system, FetchContent dependencies, skeleton binary.
2. **JSON Parsing & Input Detection** — File/stdin reading, automatic NDJSON vs JSON array vs single-object detection, strict-then-lenient parsing with comment stripping and trailing comma removal, BOM handling.
3. **Pass 1: Recursive Data Collection** — ContextPath, ScalarAccumulator, CollectionNode, and Collector for recursive JSON tree walking. Each tree location accumulates observations independently.
4. **Pass 2: Variant Detection** — Jaccard clustering with hash-group deduplication, discriminator detection (field presence > 95%, string values, cardinality 2-50, partition distinctness), value-based cluster refinement. This is the tool's differentiator: most competitors merge all objects at a given location, while autoschema discovers distinct types.
5. **Pass 3: Contextual Refinement** — Cross-context type merging via Jaccard > 0.9, structural relationship detection (field-to-type references, array-element-to-type references). Union-find for order-independent transitive equivalence.
6. **Pass 4: Statistics & Format Detection** — Per-field statistics (presence, cardinality, distributions), 10 string format matchers (UUID, email, IPv4, IPv6, date-time, date, time, duration, URI, JSON-in-string), cardinality classification (constant/categorical/unique/freeform), integer refinement.
7. **Output Serialization** — JSON output with full pipeline wired end-to-end.
8. **CLI & E2E Testing** — CLI11 argument parsing, golden-file test infrastructure.
9. **Edge Cases & Polish** — Recursion depth limits, always-empty arrays, always-null fields, clustering confidence indicators, stress testing with 100K records.

At the end of Phase 1, the tool was functionally complete but slow (~116s on the benchmark file).

### Phase 2: Quality Improvements (QP-1 through QP-5)

Five milestones focused on correctness and algorithmic quality:

- **QP-1**: Array element type references (resolving `"object"` array elements to registered type indices).
- **QP-2**: Confidence scoring for value-refined clusters.
- **QP-3**: Order-independent type merging via union-find (replaced greedy forward-pass).
- **QP-4**: Hand-rolled format matchers for UUID, email, IPv4, date-time, date (eliminating `std::regex` from hot paths).
- **QP-5**: Single-pass statistics (6 passes collapsed into 1), context-based type splitting (splits merged types when value distributions diverge across source contexts).

### Phase 3: Developer Experience (DX-1 through DX-4)

Four milestones improved the development and runtime experience:

- **DX-1**: Progress indicator on stderr (phase-by-phase feedback).
- **DX-2**: Statistics memory optimization (counting map replaces double storage).
- **DX-3**: Hand-rolled remaining format matchers (ipv6, time, duration, uri) — `#include <regex>` fully removed.
- **DX-4**: Memory lifecycle cleanup, dead code removal, slow test labeling.

### Phase 4: Responsiveness & Performance (RP-1 through RP-5)

Five milestones addressing the ~116s runtime:

- **RP-1**: Instant feedback (progress phases, eager memory freeing).
- **RP-2**: Eliminate redundant copies (mutable reference for BOM stripping, pre-allocated file read).
- **RP-3**: Index-based clustering (replaced ObjectObservation copies with `vector<size_t>` indices).
- **RP-4**: Optimized agglomerative merge (max-heap replaced O(k^3) loop). Cluster phase: 37s -> 7-9s.
- **RP-5**: Index-based refinement (pointers into collector-owned data instead of copies). Total: 116s -> 24s.

### Phase 5: Performance Optimization (PO-1 through PO-6)

The final six milestones achieved a 26x speedup (24.9s -> 0.95s):

- **PO-1**: Profiling infrastructure, `--timing` flag, zero-copy NDJSON line splitting, container optimizations. ~20% improvement.
- **PO-2**: String interning (all field names as `uint32_t` IDs). 46 files changed. 24s -> 6.4s (3.8x).
- **PO-3**: Flat ObjectObservation with typed ExtractedValue variant, eliminating 1.3M JSON deep copies. 6.4s -> 1.85s (3.5x).
- **PO-4**: simdjson integration with fused parse+collect (no intermediate `vector<json>`). 1.85s -> ~1.0s (40-45%).
- **PO-5**: Bit-vector Jaccard with popcount-based similarity (fixes pathological clustering on data with many distinct field sets).
- **PO-6**: Parallel per-type statistics via `std::async`, `--max-string-length` truncation.

The project now has 509 tests, 290 commits, and zero known bugs.

---

## 2. Current Capabilities

### What autoschema does today

**Input handling:**
- Reads JSON/NDJSON from files or stdin
- Auto-detects format (NDJSON, JSON array, single object, empty)
- Lenient parsing fallback (handles comments, trailing commas, BOM)
- simdjson at 2-4 GB/s with nlohmann/json fallback for JSONC

**Analysis:**
- Recursive tree walking to arbitrary depth
- Variant detection via Jaccard clustering + discriminator detection
- Cross-context type merging with union-find equivalence
- Context-based type splitting when value distributions diverge
- Structural relationship tracking (field -> type, array element -> type)

**Statistics (per field, per type):**
- Presence rate (fraction of parent objects containing the field)
- Type frequencies (uniform or mixed-type distributions)
- String stats: unique count, min/max length, format, cardinality, value distribution, sample values
- Number stats: min, max, mean, is_integer, unique count
- Boolean stats: true rate
- Array stats: length min/max/mean, element type(s)

**Format detection (10 formats):**
- UUID, email, IPv4, IPv6 (full-form only), date-time, date, time, duration, URI, JSON-in-string

**Output:**
- Native autoschema format (rich, machine-readable)
- JSON Schema Draft 2020-12 (with optional x-autoschema extensions)

---

## 3. What's Missing: Feature Roadmap

The features below are organized by theme. Each is designed to increase utility for real-world JSON analysis without sacrificing the tool's sub-second performance on realistic datasets.

### 3.1 Additional String Format Detectors

The current 10 format detectors cover the most common cases, but several widely-used formats go undetected.

**Phone numbers (`phone`):**
Detect international phone formats: E.164 (`+14155551234`), common notations with dashes/dots/spaces (`+1-415-555-1234`, `(415) 555-1234`). Phone numbers are ubiquitous in user and contact data but currently appear as plain strings with no format annotation. The detector should be structural (character pattern matching) rather than validating against a country database. This is a string format only — not to be confused with numeric fields that happen to look like phone numbers.

**Hex strings (`hex`):**
Detect fixed-length hexadecimal strings that aren't UUIDs: MD5 hashes (32 chars), SHA-1 (40), SHA-256 (64), MongoDB ObjectIDs (24), generic hex blobs. These appear frequently in API responses, cryptographic contexts, and database exports. The detector should require all characters are `[0-9a-fA-F]` and the length is even and >= 8 (to avoid false positives on short strings like `"cafe"`).

**Semantic versioning (`semver`):**
Detect version strings matching `MAJOR.MINOR.PATCH` with optional pre-release and build metadata (`1.2.3`, `2.0.0-beta.1`, `1.0.0+build.123`). Version strings appear in package metadata, API responses, and configuration files.

**Base64 (`base64`):**
Detect Base64-encoded strings: `[A-Za-z0-9+/]` with `=` padding, minimum length (e.g., 16 characters to avoid false positives). Appears in encoded images, tokens, certificates, and binary data embedded in JSON.

**ISO country/language codes (`iso-country-2`, `iso-language-2`):**
Detect ISO 3166-1 alpha-2 country codes (`US`, `GB`, `DE`) and ISO 639-1 language codes (`en`, `fr`, `de`) by maintaining a small lookup set. These are extremely common in internationalized APIs and are currently detected as either constant or categorical strings without semantic meaning.

**CIDR notation (`cidr`):**
Detect IPv4 CIDR ranges (`10.0.0.0/8`, `192.168.1.0/24`). Common in network configuration, security group rules, and cloud infrastructure data. A natural extension of the existing IPv4 detector.

**Cron expressions (`cron`):**
Detect cron schedule expressions (5 or 6 space-separated fields). Common in job scheduling configurations and infrastructure-as-code exports.

**File paths (`path`):**
Detect Unix-style (`/usr/local/bin/tool`) and Windows-style (`C:\Users\name\file.txt`) file paths. Common in build systems, deployment configs, and error logs. Structural detection based on separator patterns and path component rules.

**Improved IPv6:**
The current IPv6 detector only matches full 8-group addresses. Real-world data almost always uses abbreviated forms (`::1`, `fe80::1`, `2001:db8::1`). The detector should handle `::` zero-group compression and mixed IPv4 suffixes (`::ffff:192.168.1.1`).

### 3.2 Numeric Format and Pattern Detection

Currently, numbers get `min`, `max`, `mean`, `is_integer`, and `unique_values`. Several common numeric patterns go unidentified.

**Numeric range semantics:**
Detect and label common numeric patterns:
- **Percentage fields** — values consistently in `[0, 1]` or `[0, 100]`, labelled `"range": "percentage_fraction"` or `"range": "percentage_whole"`.
- **Unix timestamps** — integer or float values in the range of plausible epoch seconds (roughly 1e9 to 2e9) or epoch milliseconds (roughly 1e12 to 2e12), labelled `"format": "epoch_seconds"` or `"format": "epoch_millis"`. Extremely common in APIs that don't use ISO date strings.
- **Port numbers** — integers in [0, 65535] that appear in fields with suggestive names, labelled `"format": "port"`. Name-based hinting is secondary and optional.

**Numeric distribution shape:**
Add a `"distribution"` field to number stats that characterizes the shape of the data:
- `"constant"` — all values identical (analogous to string cardinality classification)
- `"binary"` — exactly two distinct values (common for 0/1 flag fields stored as numbers)
- `"categorical"` — small number of distinct values relative to total count
- `"continuous"` — many distinct values spread across the range
This mirrors the string cardinality classifier and helps consumers understand whether a numeric field acts as an enum, a flag, or a measurement.

**Standard deviation and percentiles:**
Add `"stddev"` (population standard deviation) and optionally `"p50"`, `"p95"`, `"p99"` percentiles to number stats. Standard deviation is cheap to compute in a single pass (running sum and sum-of-squares). Percentiles require storing values or using an approximation algorithm (e.g., t-digest or sorted reservoir sampling). These statistics are essential for understanding whether a field's range is meaningful (is the max an outlier or representative?) and for capacity planning, SLA monitoring, and anomaly detection use cases.

### 3.3 Richer Output Metadata

**Field-level null rate:**
Currently, the output shows `presence` (fraction of parent objects containing the field) and `count` (non-null values). But the null rate within present values is only inferable by math (`null_rate = 1 - count / (presence * parent_count)`). Add an explicit `"null_count"` or `"null_rate"` field when a field's values include nulls. This is a common first question when evaluating data quality.

**Field ordering / positional information:**
Add an `"ordinal"` or `"position"` field to each field descriptor indicating its median position within objects. JSON objects are technically unordered, but in practice most serializers emit fields in a consistent order. Knowing that `"id"` is typically the first field and `"metadata"` is the last helps humans and code generators produce natural-feeling schemas.

**Type summaries / signatures:**
Add a `"signature"` string to each type that compactly describes it for human consumption, e.g., `"{id, name, email, age, type}"` or `"{timestamp, level, message, host, ...+5}"`. When a dataset has many types, scrolling through full field descriptors to identify each one is tedious. Signatures appear in the type metadata alongside `contexts` and `discriminator`.

**Record count per type at root:**
The root already includes `count` and type frequencies. Add the absolute count for each type reference (`"count": 2100` alongside `"frequency": 0.7`). Saves consumers from multiplying frequency by total.

**Cardinality label for strings:**
Currently, cardinality classification (constant, categorical, unique, freeform) is used internally to decide whether to emit `value_distribution` but is not exposed as a named label in the output. Add `"cardinality": "categorical"` (or constant/unique/freeform) to every string field descriptor. This is trivial — the value is already computed but just not serialized.

### 3.4 Output to Additional Schema Formats

The design document explicitly listed multiple output formats as a future extension. The current JSON Schema output is solid but basic. Additional formats would make autoschema directly useful in more workflows.

**TypeScript interfaces (`--output-format typescript`):**
Generate TypeScript type definitions from the discovered schema. Each registered type becomes an `interface`, discriminated unions use `type` fields, nullable fields get `| null`, arrays get `ElementType[]`, and categorical strings get string literal unions. TypeScript is the most requested schema format in the JSON-to-types ecosystem, and autoschema's rich type information (discriminators, nullability, format annotations) maps naturally.

**Zod schemas (`--output-format zod`):**
Generate Zod validation schemas for TypeScript runtime validation. Each type becomes a `z.object({...})`, discriminated unions use `z.discriminatedUnion(...)`, string formats map to `z.string().email()` / `.uuid()` / `.url()`, numbers get `.min()` / `.max()`, and arrays get `z.array(...)`. Zod is the dominant runtime validation library in the TypeScript ecosystem.

**Python dataclasses or Pydantic models (`--output-format pydantic`):**
Generate Pydantic v2 model classes. Each type becomes a class inheriting `BaseModel`, fields get type annotations with `Optional[...]` for nullable fields, validators for formats, and `Literal[...]` for constant/categorical strings. Pydantic is the standard for Python API validation.

**SQL DDL (`--output-format sql`):**
Generate CREATE TABLE statements from flat (non-nested) types. Map `string` to `VARCHAR(max_length)`, `integer` to `INT` or `BIGINT` (based on range), `number` to `DECIMAL` or `FLOAT`, `boolean` to `BOOLEAN`, arrays and nested objects to `JSONB`. Include `NOT NULL` constraints based on presence thresholds. Useful for designing database schemas from JSON exports.

### 3.5 Schema Diff

Compare two autoschema outputs and report structural changes. This was explicitly listed in the design document as a future extension and is one of the most valuable features for production use.

**Usage:** `autoschema diff schema-v1.json schema-v2.json`

**Change detection categories:**
- **Added types** — new type indices that don't match any previous type
- **Removed types** — previous types with no equivalent in the new schema
- **Modified types** — matched types (by discriminator value, context, or field-set similarity) with field-level changes:
  - **Added fields** — new field names appearing in the type
  - **Removed fields** — field names no longer present
  - **Type changes** — field type changed (e.g., `string` -> `integer`, uniform -> mixed)
  - **Presence changes** — significant shift in presence rate (e.g., optional field became required or vice versa)
  - **Format changes** — detected format changed or disappeared
  - **Cardinality changes** — cardinality classification changed (e.g., categorical -> freeform)
  - **Range changes** — numeric min/max shifted significantly (useful for detecting data anomalies)
- **Record count changes** — total records, per-type counts

**Output format:** Structured JSON diff with `added`, `removed`, `modified` sections and per-field change descriptors. Optionally a human-readable summary on stderr.

**Use cases:**
- Detecting API contract drift between versions
- Monitoring data pipeline quality (schema should be stable across runs)
- Validating schema evolution in event-driven architectures
- Regression testing for data producers

### 3.6 Streaming / Bounded-Memory Mode

The current implementation loads the entire input into memory before processing. For very large files (100 MB+, millions of records), this becomes impractical.

**Streaming NDJSON processing:**
For NDJSON input, process records one at a time without holding the full file in memory. simdjson's `parse_many` already supports this pattern. The collector, variant detector, and statistics computer can all operate incrementally on NDJSON — each record is independent during collection, and clustering operates on the accumulated CollectionNode state after all records are processed. The key change is eliminating the `read_file()` -> `string content` -> `simdjson_parse_and_collect()` pipeline in favor of a streaming reader that feeds records directly to the collector.

**Sampling mode (`--sample N` or `--sample-rate 0.01`):**
For enormous datasets where even streaming is too slow, sample a subset of records. Two strategies:
- `--sample N` — analyze the first N records (fast, biased toward early data)
- `--sample-rate R` — analyze each record with probability R (unbiased, requires reading all data but processing less)

Report sampling metadata in the output: `"meta": {"sampled": true, "sample_size": 10000, "estimated_total": 5000000}`. All statistics become estimates with the caveat that rare types or fields may be missed.

### 3.7 Multi-File and Directory Analysis

Currently, autoschema accepts a single file or stdin. Real-world datasets are often split across multiple files.

**Multiple file arguments:**
`autoschema file1.json file2.json file3.ndjson` — concatenate and analyze as a single dataset. Each file's format is detected independently (one might be NDJSON, another a JSON array). Record counts and types are unified across all inputs.

**Directory scanning (`--dir`):**
`autoschema --dir ./data/ --pattern "*.json"` — recursively find and analyze all matching files. Useful for analyzing a directory of API response captures or log files.

**Per-file metadata:**
When analyzing multiple files, optionally annotate each type with which files contributed records to it: `"sources": ["file1.json", "file3.ndjson"]`. Helps identify whether type variants are file-specific or cross-cutting.

### 3.8 Field Name Intelligence

**Common field name patterns:**
Detect and annotate fields that follow common naming conventions:
- **ID fields** — names matching `*_id`, `*Id`, `id`, `*_key`, `pk` -> annotate `"role": "identifier"`
- **Timestamp fields** — names matching `*_at`, `*_date`, `*_time`, `created*`, `updated*`, `timestamp` -> annotate `"role": "timestamp"` (cross-reference with format detection)
- **Foreign key relationships** — when field `user_id` exists on type A and field `id` exists on type B (a "user" type), suggest the relationship: `"references": {"type": 2, "field": "id"}`

This is heuristic and should be clearly labelled as inferred rather than definitive. It adds significant value for database schema design and ORM generation use cases.

**Field naming convention detection:**
Detect the dominant naming convention across all field names in the dataset:
- `camelCase`, `snake_case`, `PascalCase`, `kebab-case`, `SCREAMING_SNAKE_CASE`
- Report in `meta`: `"field_naming_convention": "camelCase"` with a conformance rate
- Flag fields that violate the dominant convention (often indicates generated vs hand-written fields)

### 3.9 Data Quality Annotations

Go beyond pure schema inference to flag potential data quality issues.

**Outlier detection for numeric fields:**
When a numeric field has enough observations (e.g., >= 30), flag values that are extreme outliers using a simple IQR or z-score heuristic. Report `"outlier_count"` and `"outlier_range"` without listing individual values. Helps distinguish between "max is 1000000 because one record is broken" vs "the range really is 0-1000000."

**Suspicious null patterns:**
Flag fields where presence drops sharply compared to sibling fields. For example, if 9 out of 10 fields on a type have > 99% presence but one field has 3% presence, annotate it as `"anomaly": "sparse"`. This often indicates a schema migration (field added later) or conditional field that should be on a separate type.

**Encoding issues:**
Detect strings that appear to contain encoding artifacts: UTF-8 replacement characters (U+FFFD), HTML entities (`&amp;`, `&lt;`), double-encoded UTF-8, or escaped Unicode (`\u0000`-style in raw strings). Report `"encoding_issues": true` with a count.

**Empty string prevalence:**
When a string field has many empty strings (`""`), report `"empty_string_rate"`. High empty-string rates often indicate that a field should be null rather than empty, or that upstream producers are inconsistent about absence vs emptiness.

### 3.10 Output Filtering and Projection

For large schemas with many types and fields, the full output can be overwhelming.

**Type filtering (`--type-filter`):**
`autoschema data.json --type-filter "root.users[]"` — only output types at the specified context path. Useful when a large dataset has many nested types but you only care about one.

**Field filtering (`--fields`):**
`autoschema data.json --fields "name,email,age"` — only include statistics for the named fields. Other fields still participate in type detection and clustering but are omitted from the output.

**Minimum record count (`--min-records`):**
`autoschema data.json --min-records 10` — omit types with fewer than N records. Filters out noise from rare one-off objects in messy data.

### 3.11 Recurse into JSON-in-Strings

The format detector already identifies `"json"` format (strings that parse as JSON objects or arrays). The design document listed recursive analysis as a future extension.

**Automatic recursion:**
When a string field is detected as `"format": "json"`, optionally parse and analyze its contents through the same pipeline. The resulting types appear in the type registry with a context path like `root.payload.$json` (using `$json` to indicate the string boundary crossing).

**Gated by flag:**
`--recurse-json-strings` enables this behavior. It is off by default because it changes output semantics and has performance implications (parsing string contents adds work proportional to the total size of embedded JSON). The existing `"format": "json"` annotation remains available without the flag.

**Depth limit:**
Respect `--max-depth` through the recursion boundary. If JSON-in-strings contain further JSON-in-strings (common in logging pipelines), recursion terminates at the configured depth.

### 3.12 Output to File (`--output`)

Currently, output goes exclusively to stdout. This is idiomatic for Unix tools but inconvenient when combined with `--timing` (which goes to stderr) or when processing large schemas.

**`--output FILE` / `-o FILE`:**
Write the schema output to the specified file instead of stdout. Progress and timing still go to stderr. Simple quality-of-life improvement that avoids shell redirection and makes scripts cleaner.

### 3.13 Input from URL

**`--url URL`:**
Fetch JSON from an HTTP(S) URL and analyze it. Supports common API patterns:
- Direct JSON response
- NDJSON streaming endpoints
- Follows redirects

This eliminates the `curl URL | autoschema` pattern and allows autoschema to be used as a standalone exploration tool. No authentication support in the initial version — complex auth is better handled by piping through curl.

---

## 4. What Not to Build

Some ideas were considered and deliberately excluded.

**Interactive / TUI mode:** The design doc mentioned interactive clustering guidance, but the tool's value is in automation and pipeline integration. A TUI would add significant complexity for a niche use case. The output is better consumed by other tools (jq, editors, web viewers).

**Type naming via LLM:** Listed in the design doc but couples the tool to an external service, adds latency, and produces non-deterministic output. Type naming is better done by consumers of the schema who understand their domain.

**GraphQL schema output:** Too opinionated about query patterns. The type information in autoschema's output is sufficient to generate GraphQL schemas externally.

**Validation mode:** autoschema is an analysis tool, not a validator. JSON Schema output can be fed to any JSON Schema validator. Building validation into autoschema would duplicate existing tools.

**GUI / web interface:** Out of scope for a CLI tool. The output is JSON — any web viewer can consume it.

---

## 5. Priority Assessment

Roughly ordered by value-to-effort ratio:

**Quick wins (high value, low effort):**
1. Expose cardinality label in string output (already computed, just not serialized)
2. Add `null_count` / `null_rate` to field descriptors
3. Numeric cardinality classification (mirror string cardinality)
4. Type signature strings in output
5. `--output FILE` flag
6. Absolute count per type at root

**Medium effort, high value:**
7. Additional string format detectors (phone, hex, semver, base64)
8. Standard deviation for number fields
9. Improved IPv6 detection
10. Schema diff (`autoschema diff`)
11. TypeScript interface output
12. Multi-file input
13. Epoch timestamp detection for numeric fields

**Larger features:**
14. Zod / Pydantic / SQL output formats
15. Streaming NDJSON mode
16. Recurse into JSON-in-strings
17. Field name intelligence (roles, relationships)
18. Sampling mode
19. Data quality annotations
20. Percentile statistics (requires sorted storage or approximation)
