# autoschema: Priority Strategy

How to maximize impact by focusing on what only autoschema can do, and connecting to the ecosystem for everything else.

---

## The Core Principle

**If an existing, readily available open-source tool does something well, don't reimplement it. Make autoschema's output feed into that tool seamlessly.**

autoschema's unique contribution is the analysis — variant detection, discriminator discovery, recursive nested profiling, and rich per-field statistics. The output of that analysis is JSON. Every downstream task (code generation, validation, documentation, data contracts) has existing tools that accept JSON Schema as input. The strategic move is to make autoschema the best possible *producer* of schemas and metadata, and let the existing ecosystem *consume* it.

---

## Tier 1: High Impact, Low Effort — Do First

These changes strengthen autoschema's core output and make it more useful to both humans and downstream tools, with minimal implementation cost.

### 1.1 Expose already-computed metadata in the output

Several valuable signals are computed internally but never serialized. Exposing them costs almost nothing.

- **String cardinality label** (`"cardinality": "categorical"`). Already computed by `CardinalityClassifier`, used to decide whether to emit `value_distribution`, but never written to the output. Every string field should include it. Consumers can use this to decide whether to generate an enum type, a free-form string, or a constant.

- **Null count** (`"null_count": 3`). The information exists (it's `present_count - count`), but forcing consumers to reverse-engineer it from `presence` and `count` is unfriendly. Explicit null counts are the first thing anyone asks about when evaluating data quality.

- **Numeric cardinality classification**. The string cardinality classifier already exists. Apply the same logic to numbers: constant (single value), binary (exactly 2 values — common for 0/1 flags stored as integers), categorical (small set), or continuous. This tells consumers whether a numeric field is an enum, a flag, or a measurement — critical for code generation and database design.

- **Absolute count per root type**. The root section emits `"frequency": 0.7` but not `"count": 2100`. Adding count alongside frequency saves every consumer from doing the multiplication and makes the output self-contained.

### 1.2 Standard deviation for number fields

Adding `"stddev"` to numeric statistics requires only a running sum-of-squares accumulator in the existing single-pass loop — no new data structures, no stored values. Standard deviation is the single most useful statistic missing from numeric fields. It answers "is the max an outlier or representative?" and is needed by every data quality system that consumes the output.

### 1.3 `--output FILE` / `-o FILE`

Trivial to implement (redirect `printf` to a file handle). Eliminates shell redirection in scripts, makes `--timing` output cleaner (no interleaving concerns), and is a basic ergonomic expectation of any CLI tool that produces structured output.

### 1.4 Multi-file input

Accept multiple positional arguments: `autoschema a.json b.ndjson c.json`. Each file gets its own format detection and parsing pass; records are unified into a single collector. This is a natural extension of the existing architecture (the collector doesn't care where records come from) and is essential for real-world use where datasets are split across files. No need for `--dir` or glob patterns in the first pass — just multiple arguments.

---

## Tier 2: High Impact, Medium Effort — The Composability Layer

These features make autoschema the best possible upstream producer for the existing tool ecosystem. The strategy here is: **don't build TypeScript/Zod/Pydantic/SQL generators — make the JSON Schema output good enough that existing best-in-class tools can consume it directly.**

### 2.1 Improve JSON Schema output to be a first-class pipeline input

The current `--output-format json-schema` output is valid Draft 2020-12, but it can be improved to work better with downstream tools:

**Add OpenAPI `discriminator` to the schema (not just `x-autoschema`).** The current output uses `oneOf` with `x-autoschema-discriminator`, which is a custom extension. OpenAPI 3.1 (which is a superset of JSON Schema 2020-12) defines a standard `discriminator` object with `propertyName` and `mapping`. Adding this to the schema means tools like quicktype, datamodel-code-generator, and openapi-generator will automatically produce proper discriminated union types instead of awkward `oneOf` handling. This is the single highest-value improvement to the JSON Schema output — it's the difference between quicktype generating a clean `type User | Org` vs a messy `User | Org | undefined`.

**Generate `title` for each `$defs` entry.** Currently type names come from discriminator values or context paths (e.g., `"user"`, `"org"`, `"root"`). Adding `"title": "User"` (capitalized, cleaned up) to each type definition improves the output of every downstream code generator — quicktype, datamodel-code-generator, and typify all use `title` for class/interface names.

**Generate `description` from autoschema metadata.** Synthesize a `"description"` for each type from its statistics: `"2 records, discriminated by type=user, fields: age, email, name, type"`. This flows through to documentation generators, OpenAPI viewers, and IDE tooltips automatically.

**Emit `enum` arrays for categorical string fields.** Already done for `const` and `categorical` via `value_distribution`, but could be more aggressive: when a string field has cardinality `categorical`, always emit `"enum"` in the JSON Schema output even if the value count is moderate. Downstream tools turn enums into string literal unions (TypeScript), Literal types (Python), or CHECK constraints (SQL) automatically.

### 2.2 The pipeline unlocked by good JSON Schema

With the improvements above, autoschema's JSON Schema output becomes directly consumable by these existing tools — no custom code generation needed:

| Downstream tool | What it does | Command |
|---|---|---|
| **quicktype** | TypeScript, Python, Go, Java, C#, C++, Swift, Kotlin, Rust, Ruby, and 10+ more | `autoschema data.json --output-format json-schema -q \| quicktype -s schema -l typescript` |
| **datamodel-code-generator** | Pydantic v2, dataclasses, TypedDict, msgspec | `autoschema data.json --output-format json-schema -q -o schema.json && datamodel-codegen --input schema.json --output model.py` |
| **json-schema-to-zod** | Zod validation schemas | `autoschema data.json --output-format json-schema -q \| npx json-schema-to-zod` |
| **typify** | Idiomatic Rust types | Feed schema to typify crate |
| **jtd-codegen** (via conversion) | JTD-based code gen | Convert JSON Schema to JTD, then codegen |
| **Great Expectations** | Data quality expectation suites | `JsonSchemaProfiler().profile(schema)` |
| **datacontract CLI** | Data contracts | `datacontract import --format jsonschema --source schema.json` |
| **Ajv** | Runtime JSON validation | Load schema, validate data |
| **json-schema-to-typescript** | TypeScript interfaces | `npx json-schema-to-typescript schema.json` |

This is enormously more valuable than building a TypeScript serializer or Pydantic serializer inside autoschema. Each of these tools is actively maintained by specialists. quicktype alone supports 20+ languages and handles edge cases that would take months to replicate. By producing excellent JSON Schema, autoschema gets all of them for free.

**The one thing these tools can't do is discover the schema in the first place.** That's autoschema's job. Once the schema is discovered, code generation is a solved problem.

### 2.3 Schema diff

This is the one major feature in the roadmap that *no existing tool does well for autoschema's use case.* JSON diff tools (jsondiff.com, json-schema-diff npm) compare schemas structurally but don't understand autoschema's semantics — they can't match types across two runs by discriminator value, or report that a field's presence dropped from 99% to 3%, or flag that a numeric range shifted by 10x.

`autoschema diff` should operate on two autoschema-format outputs (not JSON Schema), because the native format contains the statistical information needed for meaningful comparison. The diff should:

- Match types between runs by discriminator value, then by field-set Jaccard similarity
- Report added/removed/modified types
- For modified types, report field-level changes: added, removed, type changed, presence shift (with configurable threshold), format change, cardinality change, numeric range shift
- Output structured JSON (machine-readable) with an optional human summary on stderr
- Support exit codes: 0 = identical, 1 = changes detected, 2 = error

**Use cases that nothing else serves:**
- CI pipeline: `autoschema today.ndjson -q | autoschema diff yesterday-schema.json - --exit-on-change` — fail the build if the data shape changed
- API monitoring: run autoschema on API responses weekly, diff to detect contract drift
- Data pipeline quality: verify that schema is stable across ETL runs

### 2.4 Epoch timestamp detection for numeric fields

Unix timestamps stored as integers or floats are one of the most common patterns in JSON data and one of the most valuable to detect. When autoschema identifies a numeric field as `"format": "epoch_seconds"` or `"format": "epoch_millis"`, every downstream consumer benefits:
- JSON Schema output gets `"format": "date-time"` annotation (with an extension noting the encoding)
- Code generators can use `Date`/`datetime`/`time.Time` types instead of raw numbers
- Schema diff can compare temporal ranges meaningfully

Detection is cheap: check if all integer values fall in `[1e9, 2e9]` (seconds) or `[1e12, 2e12]` (milliseconds). Cross-reference with field names containing `time`, `timestamp`, `_at`, `_date`, `created`, `updated` for higher confidence.

---

## Tier 3: Valuable but Larger — Build When Needed

### 3.1 Streaming NDJSON mode

For files over ~100 MB, loading everything into memory becomes the bottleneck. simdjson's `iterate_many` already supports streaming. The main work is restructuring the read -> parse -> collect pipeline to avoid materializing the full file as a string. This unlocks analysis of multi-GB log files and event streams.

### 3.2 Additional string format detectors

Prioritized by frequency in real-world data:

1. **Improved IPv6** (abbreviated forms) — fixes a known limitation
2. **Hex/hash strings** (MD5, SHA-1, SHA-256, MongoDB ObjectID) — extremely common in APIs
3. **Semantic versioning** — common in package/config data
4. **Phone numbers** (E.164 and common notations) — common in user data

Lower priority (niche): base64, CIDR, cron, file paths, ISO country codes. These can be added incrementally since the format detector architecture supports it trivially.

### 3.3 Recurse into JSON-in-strings

Valuable for log analysis and event pipeline data where payloads are double-serialized. Gated by `--recurse-json-strings`. The architecture supports this — the collector already handles recursive walking; the new piece is feeding parsed string contents back through the same path with a synthetic context like `field.$json`.

### 3.4 Data quality annotations

Lightweight annotations that ride on existing statistics:
- **Empty string rate** — already tracked (strings with length 0), just not reported separately
- **Outlier flagging** — stddev (from Tier 1) enables z-score outlier counting with no new data structures
- **Sparse field detection** — compare each field's presence to the median presence for its type

These should be opt-in (`--quality-annotations` or similar) to keep the default output clean.

---

## Tier 4: Don't Build — Use Existing Tools

These were in the original roadmap but should be explicitly deferred or dropped in favor of composability.

### TypeScript / Zod / Pydantic / SQL output formats

**Don't build these.** quicktype generates TypeScript (and 20 other languages) from JSON Schema. datamodel-code-generator generates Pydantic from JSON Schema. json-schema-to-zod generates Zod from JSON Schema. These tools are mature, actively maintained, and handle edge cases that would take weeks to replicate. autoschema's job is to produce the best possible JSON Schema; code generation is already solved.

The exception would be SQL DDL, which no existing tool generates well from JSON Schema with autoschema's statistical metadata (presence -> NOT NULL, max_length -> VARCHAR sizing, numeric range -> column type selection). Even here, a simple post-processor script (`autoschema-to-sql`) that reads the native autoschema format would be cleaner than embedding it in the C++ binary.

### PII / sensitive data detection

Capital One's DataProfiler does this with pre-trained ML models. Replicating it would be a massive effort for an inferior result. If PII detection is needed, pipe the data through DataProfiler first or process autoschema's output with a separate tool.

### Visualization / HTML reports

ydata-profiling generates beautiful HTML reports. JSON Hero is a polished JSON explorer. JSON Crack visualizes structure as graphs. Building a visualizer would duplicate existing tools. Instead, ensure autoschema's output is clean enough to feed into these tools. A lightweight approach: a companion HTML template that renders autoschema output (static HTML + JS, no server) could be built separately.

### Data validation

Great Expectations, Soda Core, and Ajv all validate data against schemas. autoschema discovers schemas; it should not validate against them. The `--output-format json-schema` output can already be fed to any JSON Schema validator.

### Database / API integration

MongoDB Compass, Spark Auto Loader, Snowflake INFER_SCHEMA, and AWS Glue Crawlers all do schema inference from their respective data stores. autoschema's niche is file-based analysis. Adding database connectors would dilute focus. Users who need to analyze database exports can `mongoexport | autoschema` or similar.

---

## Revised Priority Order

Combining all tiers, here's the recommended implementation order:

| # | Feature | Rationale |
|---|---------|-----------|
| 1 | Expose cardinality label, null_count, numeric cardinality, root type counts | Already computed, pure serialization change. Every downstream consumer benefits immediately. |
| 2 | Standard deviation for numbers | Single accumulator addition. Unlocks outlier detection and quality assessment. |
| 3 | `-o FILE` flag | Trivial. Basic CLI ergonomic. |
| 4 | Improve JSON Schema output (discriminator, title, description, enum) | Medium effort, massive impact. Unlocks the entire quicktype / datamodel-code-generator / json-schema-to-zod ecosystem as downstream consumers. This is the composability multiplier. |
| 5 | Multi-file input | Natural architecture extension. Essential for real-world use. |
| 6 | Schema diff (`autoschema diff`) | No existing tool does this for autoschema's output. Unique value for CI/CD and monitoring. |
| 7 | Epoch timestamp detection | High-value pattern detection. Cheap to implement. Improves both native and JSON Schema output. |
| 8 | Improved IPv6 detection | Fixes a known limitation. |
| 9 | Additional format detectors (hex, semver, phone) | Incremental additions to existing architecture. |
| 10 | Streaming NDJSON mode | Unlocks large-file analysis. Moderate architecture change. |
| 11 | Recurse into JSON-in-strings | Valuable for log/event data. Gated by flag. |
| 12 | Data quality annotations | Opt-in enrichment riding on existing statistics. |

---

## The Vision: autoschema as Pipeline Hub

The end state is autoschema as the discovery and profiling engine that feeds an ecosystem of specialized tools:

```
                         ┌─→ quicktype ──────→ TypeScript, Go, Python, Java, ...
                         │
                         ├─→ datamodel-codegen → Pydantic, dataclasses, TypedDict
                         │
  JSON/NDJSON ──→ autoschema ─→ json-schema-to-zod → Zod schemas
       files         │   │
                     │   ├─→ Great Expectations → Data quality expectation suites
                     │   │
                     │   ├─→ datacontract CLI ──→ Data contracts (ODCS)
                     │   │
                     │   ├─→ Ajv / any validator → Runtime validation
                     │   │
                     │   └─→ json-schema-diff ──→ Structural schema comparison
                     │
                     └─→ autoschema diff ──────→ Statistical schema comparison
                              (unique: uses autoschema's rich metadata)
```

autoschema's competitive moat is the analysis: variant detection, discriminator discovery, recursive nested profiling, and statistical metadata that no other tool produces. Everything downstream — code generation, validation, documentation, contracts — is already solved by existing tools. The strategy is to make the handoff seamless.
