# autoschema: Feature Roadmap Master Plan

> **For Claude:** This plan is executed by the orchestration state machine in `orchestration/`. Run `./orchestration/turn.sh` to advance one step, or `./orchestration/run.sh` to loop until done.

**Goal:** Make autoschema the best possible producer of schemas and metadata, and let the existing ecosystem consume it. Richer output, better JSON Schema for downstream tools, new analysis capabilities — without regressing sub-second performance.

**Core Principle:** If an existing, readily available open-source tool does something well, don't reimplement it. Make autoschema's output feed into that tool seamlessly. autoschema's unique contribution is the analysis — variant detection, discriminator discovery, recursive nested profiling, and rich per-field statistics. Everything downstream (code generation, validation, documentation, data contracts) has existing tools that accept JSON Schema as input.

**Starting Point:** 29 milestones complete, 509 tests passing, ~0.95s on the 21 MB benchmark. Four-pass pipeline (Collect → Cluster → Refine → Profile) is stable. Two output formats (autoschema native, JSON Schema Draft 2020-12). simdjson fast path with nlohmann/json lenient fallback.

**Language:** C++20

**Tech Stack:** nlohmann/json v3.11.3, simdjson v3.12.2, GoogleTest v1.14.0, CLI11 v2.4.1, CMake FetchContent.

**Reference Documents:**
- Feature analysis: `docs/project-analysis-and-roadmap.md`
- Priority strategy: `docs/priority-strategy.md`
- Design document: `docs/plans/2026-02-11-autoschema-design.md`
- Status: `docs/status.md`

**Constraints:**
- All existing tests must continue passing after each milestone
- C++20, no exceptions — maintain existing conventions
- Existing CLI interface and output unchanged unless explicitly noted
- Performance must not regress: providers.json stays under 2s in Release
- Each milestone independently mergeable to master

---

## Milestones Overview

| # | Milestone | Summary | Depends On |
|---|-----------|---------|------------|
| 1 | Output Enrichment | Cardinality labels, null rate, numeric cardinality, type signatures, per-type counts, `--output` flag, standard deviation | — |
| 2 | JSON Schema Composability | OpenAPI discriminator, `title`, `description`, aggressive `enum` — make JSON Schema output a first-class pipeline input | 1 |
| 3 | Numeric Analysis | Distribution shape, range semantics (percentage, epoch, port), percentiles | 1 |
| 4 | String Format Detectors | Prioritized: improved IPv6, hex/hash, semver, phone; then base64, CIDR, cron, paths, ISO codes | — |
| 5 | Schema Diff | `autoschema diff` subcommand: type matching, change detection, structured diff output | 1 |
| 6 | Multi-File & Streaming | Multiple file arguments, streaming NDJSON, sampling mode | — |
| 7 | Data Quality | Opt-in annotations: field roles (id/timestamp), outliers, sparse fields, empty strings | 1 |
| 8 | Advanced Analysis | JSON-in-string recursion, output filtering/projection | 4 |

---

## Milestone 1: Output Enrichment

**Goal:** Ship 7 high-value, low-effort improvements to the output schema. Each is either already computed internally or trivially derivable. Collectively they address the most common first questions users have when reading autoschema output, and lay the foundation for JSON Schema composability (Milestone 2).

### Deliverables

#### 1a. Expose cardinality label for strings

The cardinality classifier already computes `constant`, `categorical`, `unique`, or `freeform` for every string field. The label is used internally to decide whether to emit `value_distribution` vs `sample_values` but is not itself serialized.

Add `"cardinality": "categorical"` (or the other labels) to every string field descriptor in both output formats.

**Files:** `src/serializer/autoschema_serializer.cpp`, `src/serializer/json_schema_serializer.cpp` (add cardinality to output), `src/analysis/statistics.cpp` (store the label on `FieldDescriptor` if not already stored).

#### 1b. Add null_count / null_rate to field descriptors

Currently, null rate is only inferable by math from `presence` and `count`. Add explicit `"null_count"` and `"null_rate"` fields when a field's values include nulls.

**Files:** `src/analysis/statistics.cpp` (track null count per field during stats computation), `src/analysis/type_registry.h` (add `null_count` to `FieldDescriptor`), serializers (emit when > 0).

#### 1c. Numeric cardinality classification

Mirror the string cardinality classifier for number fields: `constant` (one value), `binary` (exactly two values), `categorical` (few distinct values relative to total), `continuous` (many values).

**Files:** `src/analysis/statistics.cpp` (classify after computing number stats), `src/analysis/type_registry.h` (add `num_cardinality` to `FieldDescriptor`), serializers.

#### 1d. Type signature strings

Add a `"signature"` field to each type that compactly describes it: `"{id, name, email, age, type}"` or `"{timestamp, level, message, host, ...+5}"`. Show the first N fields (sorted by presence rate) and a `+K` suffix if truncated.

**Files:** `src/analysis/statistics.cpp` or new utility (generate signature from `field_union` and presence data), `src/analysis/type_registry.h` (add `signature` to `RegisteredType`), serializers.

#### 1e. Absolute count per type at root

The root descriptor includes type frequencies but not absolute counts. Add `"count"` alongside `"frequency"` in the root's type references.

**Files:** Serializers only — the data is already available from `RegisteredType.object_count` or similar.

#### 1f. `--output FILE` flag

Write schema output to a file instead of stdout. Progress and timing still go to stderr.

**Files:** `src/main.cpp` (add CLI11 flag, open file, redirect serializer output).

#### 1g. Standard deviation

Add `"stddev"` to number stats. Compute via single-pass Welford's algorithm (running mean and M2 accumulator). Population standard deviation: `sqrt(M2 / n)`.

This is the single most useful statistic missing from numeric fields. It answers "is the max an outlier or representative?" and is needed by every data quality system that consumes the output. It also enables z-score outlier detection in Milestone 7.

**Files:** `src/analysis/statistics.cpp` (add Welford accumulators to the number stats loop), `src/analysis/type_registry.h` (add `stddev` to `FieldDescriptor`), serializers.

### Testing

- Cardinality label: verify `"cardinality": "constant"` for single-value field, `"categorical"` for low-cardinality, etc.
- Null rate: field with 50% nulls shows `"null_rate": 0.5` and `"null_count": N`
- Numeric cardinality: integer field with values {0, 1} classified as `"binary"`, field with one value as `"constant"`
- Type signature: type with 8 fields produces correct signature string
- Root counts: verify absolute counts sum to total_records
- `--output`: verify file written, stdout empty, stderr still has progress
- Stddev: known dataset {1, 2, 3, 4, 5} → stddev = sqrt(2) ≈ 1.414
- Welford stability: dataset with large offset {1000001, 1000002, 1000003} → correct stddev
- All existing tests pass (output changes are additive — new fields only)

### E2E Golden File Impact

Adding new fields to output will break existing golden-file tests. Update all golden files as part of this milestone. Run the full suite before and after, diff golden files to verify only the new fields differ.

---

## Milestone 2: JSON Schema Composability

**Goal:** Make the `--output-format json-schema` output good enough that existing best-in-class tools can consume it directly. This is the composability multiplier — medium effort, massive downstream impact.

**Rationale:** Don't build TypeScript/Zod/Pydantic/SQL generators. quicktype generates TypeScript (and 20+ other languages) from JSON Schema. datamodel-code-generator generates Pydantic. json-schema-to-zod generates Zod. These tools are mature, actively maintained, and handle edge cases that would take weeks to replicate. By producing excellent JSON Schema, autoschema gets all of them for free.

The pipeline this unlocks:

```
autoschema data.json --output-format json-schema -q | quicktype -s schema -l typescript
autoschema data.json --output-format json-schema -q -o schema.json && datamodel-codegen --input schema.json --output model.py
autoschema data.json --output-format json-schema -q | npx json-schema-to-zod
```

### Deliverables

#### 2a. OpenAPI `discriminator` object

The current output uses `oneOf` with `x-autoschema-discriminator`, which is a custom extension. OpenAPI 3.1 (a superset of JSON Schema 2020-12) defines a standard `discriminator` object with `propertyName` and `mapping`. Adding this means tools like quicktype, datamodel-code-generator, and openapi-generator will automatically produce proper discriminated union types instead of awkward `oneOf` handling.

This is the single highest-value improvement to the JSON Schema output — it's the difference between quicktype generating a clean `type User | Org` vs a messy `User | Org | undefined`.

**Files:** `src/serializer/json_schema_serializer.cpp` (add `discriminator` alongside existing `oneOf`).

#### 2b. `title` for each `$defs` entry

Currently type names come from discriminator values or context paths (e.g., `"user"`, `"org"`, `"root"`). Adding `"title": "User"` (capitalized, cleaned up) to each type definition improves the output of every downstream code generator — quicktype, datamodel-code-generator, and typify all use `title` for class/interface names.

**Files:** `src/serializer/json_schema_serializer.cpp` (generate title from discriminator value or context path).

#### 2c. `description` from autoschema metadata

Synthesize a `"description"` for each type from its statistics: `"2100 records, discriminated by type=user, fields: age, email, name, type"`. This flows through to documentation generators, OpenAPI viewers, and IDE tooltips automatically.

**Files:** `src/serializer/json_schema_serializer.cpp` (build description string from type metadata).

#### 2d. Aggressive `enum` for categorical strings

Already done for `const` and `categorical` via `value_distribution`, but should be more aggressive: when a string field has cardinality `categorical` (from Milestone 1a), always emit `"enum"` in the JSON Schema output. Downstream tools turn enums into string literal unions (TypeScript), Literal types (Python), or CHECK constraints (SQL) automatically.

**Files:** `src/serializer/json_schema_serializer.cpp` (check cardinality label, emit enum array).

### Testing

- Discriminator: schema with discriminated types includes `"discriminator": {"propertyName": "type", "mapping": {...}}`
- Title: each `$defs` entry has `"title"` derived from discriminator value or context
- Description: types have synthesized description strings with record counts and field lists
- Enum: categorical string field produces `"enum": ["value1", "value2", ...]` in JSON Schema
- Backward compatibility: existing `x-autoschema-*` extensions preserved alongside standard properties
- Round-trip: output consumed successfully by quicktype (`quicktype -s schema -l typescript`)
- Round-trip: output consumed successfully by json-schema-to-zod

---

## Milestone 3: Numeric Analysis Enhancements

**Goal:** Elevate numeric field analysis from basic min/max/mean/stddev to include distribution characterization, semantic range detection, and approximate percentiles.

### Deliverables

#### 3a. Numeric distribution shape

Add `"distribution"` to number stats with values: `constant`, `binary`, `categorical`, `continuous`. This is the output-facing label for the classifier from Milestone 1c. If 1c already fully implements this, 3a refines thresholds and output format after seeing real data.

#### 3b. Numeric range semantics

Detect and label common numeric patterns:
- **Percentage (fraction):** all values in [0.0, 1.0] → `"range": "percentage_fraction"`
- **Percentage (whole):** all values in [0, 100], integer → `"range": "percentage_whole"`
- **Epoch seconds:** integer values in [1e9, 2e9] → `"format": "epoch_seconds"`
- **Epoch milliseconds:** integer values in [1e12, 2e12] → `"format": "epoch_millis"`
- **Port number:** integer values in [0, 65535] → `"format": "port"` (optional: name-based hinting)

Epoch detection is high value: when autoschema identifies `"format": "epoch_seconds"`, the JSON Schema output can annotate `"format": "date-time"` with an extension noting the encoding. Code generators then use `Date`/`datetime`/`time.Time` types instead of raw numbers. Cross-reference with field names containing `time`, `timestamp`, `_at`, `_date`, `created`, `updated` for higher confidence.

Range detection runs after basic stats are computed (needs min/max/is_integer).

**Files:** New `src/analysis/numeric_format_detector.{h,cpp}` (or add to statistics.cpp), `src/analysis/type_registry.h` (add numeric `format` and `range` to `FieldDescriptor`), serializers.

#### 3c. Percentile statistics (optional / deferred)

Add `"p50"`, `"p95"`, `"p99"` to number stats. Implement via reservoir sampling (size 1000): store a fixed-size sample, sort at the end. Approximate but bounded memory.

**Files:** `src/analysis/statistics.cpp` (reservoir sampler), serializers. The reservoir is per-field, per-type — memory is bounded by `num_types * num_fields * 1000 * sizeof(double)`.

### Testing

- Percentage detection: field with values in [0, 1] → `percentage_fraction`
- Epoch detection: field with values ~1700000000 → `epoch_seconds`; cross-referenced with field name `created_at` → higher confidence
- Port detection: field with values in [0, 65535] → `port`
- Percentiles: sorted input {1..100} → p50 = 50, p95 = 95, p99 = 99
- Reservoir: large input produces reasonable approximate percentiles

---

## Milestone 4: String Format Detectors

**Goal:** Expand from 10 to 19 string format detectors, covering the most common patterns seen in real-world JSON data. All detectors are hand-rolled (no regex) following the pattern established in QP-4 and DX-3. Prioritized by frequency in real-world data.

### Deliverables

All detectors follow the existing pattern: a function `bool is_FORMAT(std::string_view s)` in `src/analysis/format_detector.cpp`, added to the priority chain.

#### Tier 1 — High-frequency patterns (implement first)

##### 4a. Improved IPv6

Extend the existing IPv6 detector to handle abbreviated forms: `::` zero-group compression, `::1`, `fe80::1`, mixed IPv4 suffix `::ffff:192.168.1.1`. Replace the current 8-group-only detector. Fixes a known limitation.

**File:** Modify existing `is_ipv6()` in `src/analysis/format_detector.cpp`.

##### 4b. Hex strings (`hex`)

Detect fixed-length hexadecimal strings that aren't UUIDs: all chars `[0-9a-fA-F]`, even length, >= 8 characters. Covers MD5 (32), SHA-1 (40), SHA-256 (64), MongoDB ObjectID (24). Extremely common in APIs.

Priority: after UUID (UUIDs should still be detected as UUID, not hex).

##### 4c. Semantic versioning (`semver`)

Detect `MAJOR.MINOR.PATCH` with optional pre-release and build metadata. Pattern: `N.N.N[-prerelease][+build]` where N is a non-negative integer. Common in package/config data.

##### 4d. Phone numbers (`phone`)

Detect E.164 (`+14155551234`) and common notations (`+1-415-555-1234`, `(415) 555-1234`). Structural pattern matching only — no country database. Require: starts with `+` or `(`, contains 7-15 digits, allows `-`, `.`, ` `, `(`, `)` as separators. Common in user data.

#### Tier 2 — Lower-frequency patterns (implement after Tier 1)

##### 4e. Base64 (`base64`)

Detect Base64-encoded strings: chars in `[A-Za-z0-9+/]` with optional `=` padding, minimum length 16. Reject strings that are clearly not Base64 by requiring length >= 16 and checking character distribution.

Priority: low (after all other format detectors, since many formats are valid Base64 subsets).

##### 4f. CIDR notation (`cidr`)

Detect IPv4 CIDR ranges: valid IPv4 address followed by `/N` where N is 0-32. Extension of existing IPv4 detector.

Priority: before IPv4 (CIDR is more specific).

##### 4g. Cron expressions (`cron`)

Detect 5-field or 6-field cron expressions: space-separated fields, each containing digits, `*`, `,`, `-`, `/`.

##### 4h. File paths (`path`)

Detect Unix (`/usr/local/bin/tool`) and Windows (`C:\Users\name\file.txt`) paths. Structural: starts with `/` or drive letter, contains path separators, no spaces at start/end of components.

Priority: low (after URI, since URIs with `file://` scheme should be detected as URI).

##### 4i. ISO country/language codes (`iso-country-2`, `iso-language-2`)

Detect ISO 3166-1 alpha-2 country codes and ISO 639-1 language codes via small lookup sets. Country codes: uppercase 2-letter (`US`, `GB`). Language codes: lowercase 2-letter (`en`, `fr`).

These detectors are unique in requiring a lookup table rather than pure structural matching. Keep the tables small (249 country codes, ~180 language codes) as `constexpr` arrays.

**Decision point:** These may produce false positives on 2-character categorical strings. Gate detection on a high match rate threshold (e.g., 95%+ of values must be valid codes). This means format detection for these two formats runs on the full value set, not per-value.

### Format Priority Chain (updated)

```
uuid > email > cidr > ipv4 > ipv6 > date-time > date > time > duration > uri
> semver > phone > cron > hex > path > base64 > json
```

ISO codes are detected post-hoc (set-level, not value-level) and don't participate in the priority chain.

### Testing

- One positive and one negative test per format detector
- Priority tests: UUID is not detected as hex; CIDR is not detected as IPv4
- IPv6 abbreviated forms: `::1`, `fe80::1`, `2001:db8::1`, `::ffff:192.168.1.1`
- ISO codes: field with all valid country codes → `iso-country-2`; field with mix of valid and invalid → no format
- Performance: format detection on providers.json stays under 50ms

---

## Milestone 5: Schema Diff

**Goal:** Implement `autoschema diff schema-v1.json schema-v2.json` to compare two autoschema outputs and report structural and statistical changes. No existing tool does this for autoschema's use case — JSON diff tools compare schemas structurally but don't understand variant semantics, discriminators, presence rates, or numeric range shifts.

**Use cases:**
- CI pipeline: `autoschema today.ndjson -q | autoschema diff yesterday-schema.json - --exit-on-change` — fail the build if the data shape changed
- API monitoring: run autoschema on API responses weekly, diff to detect contract drift
- Data pipeline quality: verify that schema is stable across ETL runs

### Deliverables

#### 5a. Diff subcommand

Add a `diff` subcommand to the CLI. When the first positional argument is `diff`, the next two arguments are schema files. This changes the CLI from single-mode to multi-mode.

Exit codes: 0 = identical, 1 = changes detected, 2 = error.

**Files:** `src/main.cpp` (detect subcommand, dispatch to diff mode), new `src/diff/` directory.

#### 5b. Schema loader

Load and validate two autoschema-format JSON files. Parse the type registry, field descriptors, and root information from each.

**Files:** `src/diff/schema_loader.{h,cpp}`.

#### 5c. Type matcher

Match types between the two schemas. Matching strategy:
1. **Exact discriminator match:** same discriminator field + value
2. **Context + field-set similarity:** same context paths and Jaccard > 0.8 on field sets
3. **Unmatched types:** types in schema A with no match in B are "removed"; types in B with no match in A are "added"

**Files:** `src/diff/type_matcher.{h,cpp}`.

#### 5d. Change detector

For each matched type pair, detect field-level changes:
- Added fields (in B, not in A)
- Removed fields (in A, not in B)
- Type changes (field type differs)
- Presence changes (significant shift in presence rate, threshold configurable)
- Format changes (detected format changed or disappeared)
- Cardinality changes (e.g., categorical → freeform)
- Range changes (numeric min/max shifted significantly)

For unmatched types: report as added or removed with full type summary.

Record count changes at root level.

**Files:** `src/diff/change_detector.{h,cpp}`.

#### 5e. Diff output

Structured JSON diff output:
```json
{
  "meta": {
    "schema_a": "schema-v1.json",
    "schema_b": "schema-v2.json",
    "record_count_a": 1000,
    "record_count_b": 1050
  },
  "types": {
    "added": [...],
    "removed": [...],
    "modified": [
      {
        "type_index_a": 0,
        "type_index_b": 0,
        "signature": "{id, name, email}",
        "fields": {
          "added": ["phone"],
          "removed": [],
          "modified": {
            "email": {
              "presence": {"a": 1.0, "b": 0.95},
              "format": {"a": "email", "b": "email"}
            }
          }
        }
      }
    ]
  }
}
```

Optional `--diff-summary` flag for human-readable summary on stderr.

**Files:** `src/diff/diff_serializer.{h,cpp}`.

### Testing

- Identical schemas → empty diff (no added/removed/modified)
- Added type → appears in `added`
- Removed type → appears in `removed`
- Added field to existing type → field in `modified[].fields.added`
- Type change on field → detected in `modified[].fields.modified`
- Presence drift → detected with configurable threshold
- Record count change → reported in meta
- Exit codes: 0 for identical, 1 for changes
- E2E: run autoschema on two slightly different inputs, diff the outputs, verify correctness

---

## Milestone 6: Multi-File Input & Streaming

**Goal:** Accept multiple files, process NDJSON in streaming mode for bounded memory, and support sampling for enormous datasets.

### Deliverables

#### 6a. Multiple file arguments

`autoschema file1.json file2.json file3.ndjson` — each file's format is detected independently. Records are unified across all inputs. This is a natural extension of the existing architecture (the collector doesn't care where records come from).

**Files:** `src/main.cpp` (accept multiple positional args), `src/parser/` (loop over files).

#### 6b. Streaming NDJSON

For NDJSON input, use simdjson's `iterate_many` / `parse_many` to process records without loading the entire file into memory. The current pipeline reads the full file into a string before parsing. Replace with chunked reading for NDJSON inputs.

Key insight: the collector, clustering, and statistics already operate on accumulated state — streaming changes only the input path. Collection nodes accumulate incrementally; they don't need all records in memory. This unlocks analysis of multi-GB log files.

**Files:** `src/parser/simdjson_parser.cpp` (streaming path for NDJSON), `src/main.cpp` (detect when streaming is possible).

#### 6c. Sampling mode

- `--sample N` — analyze the first N records (fast, biased)
- `--sample-rate R` — analyze each record with probability R (unbiased, reads all data)

Report sampling metadata: `"meta": {"sampled": true, "sample_size": 10000, "estimated_total": 5000000}`.

**Files:** `src/main.cpp` (new flags), `src/parser/simdjson_parser.cpp` (sampling logic in the record loop).

### Testing

- Multi-file: two files with different formats produce unified output
- Streaming: large NDJSON file produces identical output to non-streaming (verify against existing pipeline for small files)
- Sampling: `--sample 10` on 100-record file produces output from 10 records
- `--sample-rate 1.0` produces same output as no sampling

---

## Milestone 7: Data Quality Annotations

**Goal:** Lightweight, opt-in annotations that ride on existing statistics. Gated by `--quality-annotations` to keep the default output clean.

### Deliverables

#### 7a. Field role detection

Detect common field roles by name pattern:
- **Identifier:** `*_id`, `*Id`, `id`, `*_key`, `pk` → `"role": "identifier"`
- **Timestamp:** `*_at`, `*_date`, `*_time`, `created*`, `updated*`, `timestamp` → `"role": "timestamp"` (cross-reference with format detection and numeric epoch detection from Milestone 3)

Role annotations are heuristic and clearly labelled as inferred.

**Files:** New `src/analysis/field_intelligence.{h,cpp}`, serializers (emit only when `--quality-annotations`).

#### 7b. Outlier detection for numeric fields

When a numeric field has >= 30 observations, flag extreme outliers using z-score (stddev from Milestone 1g). Report `"outlier_count"` and `"outlier_threshold"`.

No new data structures required — stddev is already computed.

**Files:** `src/analysis/statistics.cpp` (post-processing after stats computed), serializers.

#### 7c. Sparse field detection

Flag fields where presence drops sharply compared to sibling fields. If 9/10 fields have > 99% presence but one has 3%, annotate `"anomaly": "sparse"`. Compare each field's presence to the median presence for its type.

**Files:** `src/analysis/statistics.cpp` (cross-field analysis per type), serializers.

#### 7d. Empty string rate

Report `"empty_string_rate"` when significant. Already tracked (strings with length 0 in the length accumulator), just not reported separately.

**Files:** `src/analysis/statistics.cpp`, serializers.

### Testing

- Role detection: field named `user_id` → `"role": "identifier"`
- Role detection: field named `created_at` with epoch format → `"role": "timestamp"`
- Outlier: dataset {1,1,1,1,1,1,1,1,1,1000} → `"outlier_count": 1`
- Sparse field: type with 10 fields, one at 5% presence → `"anomaly": "sparse"`
- Empty strings: field with 50% empty → `"empty_string_rate": 0.5`
- Default output (no flag): none of these annotations present
- `--quality-annotations`: annotations appear

---

## Milestone 8: Advanced Analysis

**Goal:** Two independent features that deepen autoschema's analysis capabilities: recursion into JSON-in-strings and output filtering for large schemas.

### Deliverables

#### 8a. Recurse into JSON-in-strings (`--recurse-json-strings`)

When a string field is detected as `"format": "json"`, parse and analyze its contents through the same pipeline. Types appear with context path `root.payload.$json`. Valuable for log analysis and event pipeline data where payloads are double-serialized.

- Gated by `--recurse-json-strings` flag (off by default)
- Respects `--max-depth` through the recursion boundary
- Handles nested JSON-in-strings (common in logging pipelines)

**Files:** `src/analysis/collector.cpp` (detect JSON strings during collection, recurse), `src/main.cpp` (flag).

#### 8b. Output filtering and projection

Three filters for managing large schemas:

- `--type-filter "root.users[]"` — only output types at the specified context path
- `--fields "name,email,age"` — only include statistics for named fields (others still participate in clustering)
- `--min-records 10` — omit types with fewer than N records

**Files:** `src/main.cpp` (flags), serializers (apply filters during output).

### Testing

- JSON-in-string: field with JSON string values → recursive analysis produces nested types
- Depth limit: JSON-in-string at max depth → not recursed
- Type filter: large schema with many types → only matching types in output
- Field filter: verify filtered fields absent from output, present fields unchanged
- Min records: type with 3 records filtered when `--min-records 10`

---

## Cross-Cutting Concerns

### Error Handling

Same as existing: no exceptions, return codes. New subcommands (diff) follow the same pattern. New detectors return bool.

### Testing Strategy

Every milestone includes unit tests written alongside implementation. Test files mirror source files. Golden-file E2E tests for output changes. Performance benchmarking after each milestone to catch regressions.

### Commit Strategy

Each milestone produces multiple commits at natural boundaries. Feature branches named `FR-N-short-name` (FR for Feature Roadmap). Merged to master individually after review. Each orchestration turn produces exactly one commit.

### Output Compatibility

Milestones 1 and 3 add new fields to the existing output format. These are additive — no existing fields are removed or renamed. Consumers that ignore unknown fields are unaffected. Golden-file tests must be updated.

Milestone 2 enhances `--output-format json-schema` with standard properties alongside existing extensions.

### Performance Budget

New format detectors (Milestone 4) must not add more than 50ms to the providers.json benchmark. Numeric analysis (Milestone 3) must not add more than 20ms. If a feature threatens the <2s budget, it must be gated by a flag or optimized.

### Interface Design

- **Milestone 1 → 2:** Cardinality labels enable aggressive enum emission in JSON Schema
- **Milestone 1 → 3:** FieldDescriptor gains numeric analysis fields; stddev already computed
- **Milestone 1 → 5:** Type signatures help diff matching and human-readable output
- **Milestone 1 → 7:** Stddev enables z-score outlier detection
- **Milestone 3 → 7:** Epoch detection cross-references with timestamp role detection
- **Milestone 4 → 8:** JSON-in-string format detection enables recursion feature

### Ecosystem Integration

Milestone 2 is designed to make autoschema's JSON Schema output consumable by these existing tools — no custom code generation needed:

| Downstream tool | What it does | Example |
|---|---|---|
| **quicktype** | TypeScript, Python, Go, Java, C#, Rust, and 20+ more | `autoschema data.json --output-format json-schema -q \| quicktype -s schema -l typescript` |
| **datamodel-code-generator** | Pydantic v2, dataclasses, TypedDict, msgspec | `datamodel-codegen --input schema.json --output model.py` |
| **json-schema-to-zod** | Zod validation schemas | `npx json-schema-to-zod < schema.json` |
| **typify** | Idiomatic Rust types | Feed schema to typify crate |
| **Great Expectations** | Data quality expectation suites | `JsonSchemaProfiler().profile(schema)` |
| **datacontract CLI** | Data contracts (ODCS) | `datacontract import --format jsonschema --source schema.json` |
| **Ajv** | Runtime JSON validation | Load schema, validate data |

### Orchestration Infrastructure

Development is driven by a state machine in `orchestration/`:

```
PLAN ──> IMPLEMENT ──> REVIEW ──> PLAN (next milestone)
                         │
                         ↓ (failures found)
                        FIX ──> REVIEW (loop, max 4)
```

**Key files:**
- `orchestration/prompt.md` — thin dispatcher prompt (loads only the active phase)
- `orchestration/state.json` — machine-readable state (phase, iteration, loops, history)
- `orchestration/phases/*.md` — per-phase instructions (plan, implement, review, fix, execute_plan)
- `orchestration/turn.sh` / `run.sh` — shell runners for single-turn and looped execution

**Session continuity:**
- `orchestration/state.json` tracks all progress, loop counts, and an append-only history log
- `CLAUDE.md` accumulates crucial findings across all invocations
- Every invocation commits before exiting — git history is the audit trail
- Sub-plans (`orchestration/plans/`) handle multi-step work that doesn't fit normal phase flow

**Skills used per phase:**
- Plan: `writing-plans`, `brainstorming`
- Implement: `executing-plans`, `test-driven-development`, `dispatching-parallel-agents`
- Review: `verification-before-completion`
- Fix: `systematic-debugging`

**Loop safety:** Every phase transition is tracked in `state.loops`. Maximum 4 loops per transition type before forcing forward progress.

**Invocation:**
```bash
./orchestration/turn.sh           # one turn
./orchestration/run.sh            # loop until done
```

---

## Projected Feature Count After Each Milestone

| Milestone | New Output Fields | New Formats | New CLI Flags | New Subcommands |
|-----------|-------------------|-------------|---------------|-----------------|
| 1: Output Enrichment | 6 (cardinality, null_count, null_rate, num_cardinality, signature, stddev) | 0 | 1 (`--output`) | 0 |
| 2: JSON Schema Composability | 0 (enhances existing format) | 0 | 0 | 0 |
| 3: Numeric Analysis | 3 (distribution, range/format, percentiles) | 3 (epoch_s, epoch_ms, port) | 0 | 0 |
| 4: String Format Detectors | 0 | 9 | 0 | 0 |
| 5: Schema Diff | 0 | 0 | 1 (`--diff-summary`) | 1 (`diff`) |
| 6: Multi-File & Streaming | 0 | 0 | 2 (`--sample`, `--sample-rate`) | 0 |
| 7: Data Quality | 4 (role, outlier_count, anomaly, empty_string_rate) | 0 | 1 (`--quality-annotations`) | 0 |
| 8: Advanced Analysis | 0 | 0 | 4 (`--recurse-json-strings`, `--type-filter`, `--fields`, `--min-records`) | 0 |

---

## What This Plan Does NOT Cover

- **Code generation output formats (TypeScript, Zod, Pydantic, SQL DDL)** — quicktype, datamodel-code-generator, and json-schema-to-zod already do this; Milestone 2 makes autoschema's JSON Schema output feed into them seamlessly
- **Input from URL** — `curl URL | autoschema` already works
- **Directory scanning (`--dir`, `--pattern`)** — `autoschema $(find . -name "*.json")` or `find . -name "*.json" | xargs autoschema` already works; multiple positional arguments (Milestone 6) covers the common case
- **Per-file source tracking** — which file contributed which records; adds complexity for marginal value
- **Naming convention detection** — detecting camelCase vs snake_case across field names; interesting but not actionable
- **Encoding issue detection** — detecting U+FFFD, HTML entities, double-encoded UTF-8; niche
- **Foreign key inference** — inferring cross-type references; too heuristic, high false-positive risk
- **Field ordering / positional information** — assume JSON is canonicalized with sorted fields
- **Interactive / TUI mode** — tool's value is in automation
- **Type naming via LLM** — non-deterministic, external service dependency
- **GraphQL schema output** — too opinionated about query patterns
- **Validation mode** — autoschema analyzes, validators validate
- **GUI / web interface** — output is JSON, any viewer can consume it
- **PII / sensitive data detection** — Capital One's DataProfiler does this with pre-trained ML models; separate tool
- **Visualization / HTML reports** — ydata-profiling and JSON Hero already exist; separate tool
- **Database / API integration** — MongoDB Compass, Spark Auto Loader, Snowflake INFER_SCHEMA serve their ecosystems; autoschema's niche is file-based analysis
