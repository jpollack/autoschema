# Data Formats Research: JSON Ingestion & Schema Representation

Research notes for the autoschema project. Covers input parsing, schema output
formats, merging strategies, real-world data patterns, and value analysis
techniques.

---

## 1. Input Format Detection and Parsing

### 1.1 The Three JSON Streaming Variants

JSON data arrives in three main structural forms. A robust ingestion layer must
detect which variant it is dealing with before parsing begins.

#### Standard JSON (single document)

- A single top-level value: object `{}`, array `[]`, or a primitive.
- The most common form for API responses and config files.
- Detection heuristic: after stripping optional BOM and leading whitespace, the
  first meaningful character is `{` or `[` (or a primitive literal), and parsing
  the entire input yields exactly one value with no leftover non-whitespace
  bytes.

#### Newline-Delimited JSON (NDJSON / JSON Lines)

- Each line is a self-contained JSON value (usually an object), separated by
  `\n`.
- MIME type: `application/x-ndjson`. File extensions: `.jsonl`, `.ndjson`.
- Specification: each line MUST be a valid JSON value; newlines within a JSON
  value are forbidden (no pretty-printed objects); trailing newline is optional;
  blank lines are skipped.
- Detection heuristic: the file contains multiple lines, each of which parses
  independently as a JSON value. After parsing line 1, there is a `\n` followed
  by another JSON value on line 2. This distinguishes it from a single
  pretty-printed JSON document (where line 2 would NOT parse independently).
- Advantages: trivially streamable, easy to append, grep-friendly, each record
  can be parsed in isolation.
- Disadvantage: no way to represent a single multi-line JSON value; the format
  is informal and has no single RFC (though jsonlines.org and ndjson.org exist).

#### Concatenated JSON

- Multiple JSON values concatenated with optional whitespace between them (but
  NOT necessarily separated by newlines).
- Example: `{"a":1}{"a":2}{"a":3}` or `{"a":1} {"a":2}`.
- This is the most general streaming JSON form. NDJSON is a constrained subset.
- Detection heuristic: after parsing one complete JSON value, there are
  remaining non-whitespace bytes that begin another JSON value.
- Parsing requires a context-aware parser that can detect the boundary between
  successive JSON values. Simple `JSON.parse()` calls on the whole input will
  fail. You need either:
  - A SAX/event-based streaming parser that emits "end of value" events.
  - A parser that returns the byte offset where parsing stopped, so you can
    slice and re-parse the remainder.
- Real-world sources: some log pipelines emit concatenated JSON; MongoDB
  Extended JSON dumps; tools that `cat` multiple JSON files together.

### 1.2 Detection Strategy (Recommended Algorithm)

```
1. Strip optional UTF-8 BOM (EF BB BF) from start of input.
2. Skip leading whitespace.
3. If input is empty -> error or empty schema.
4. Parse the first JSON value. Record byte offset at end of parse.
5. Skip whitespace after first value.
6. If no more bytes -> Single JSON document. Done.
7. If next byte starts a new JSON value:
   a. Check: did the boundary between values occur at a newline?
   b. Try parsing remaining bytes line-by-line:
      - If every non-blank line is a valid JSON value -> NDJSON mode
      - Otherwise -> Concatenated JSON mode (use streaming parser)
8. Return detected mode + iterator over parsed values.
```

### 1.3 Edge Cases

#### BOM (Byte Order Mark)

- UTF-8 BOM: bytes `EF BB BF` at the start of the file. RFC 8259 (JSON)
  says implementations MUST NOT add a BOM, but many real files have one
  (especially files generated on Windows or exported from Excel).
- UTF-16 and UTF-32 BOMs also exist but RFC 8259 requires UTF-8 encoding for
  JSON exchanged outside closed ecosystems. In practice, UTF-16 JSON is rare
  but does appear in some Microsoft tooling.
- Strategy: detect and strip any BOM before parsing. Log a warning so the user
  knows.

#### Trailing Commas

- RFC 8259 explicitly forbids trailing commas in objects and arrays:
  `{"a": 1,}` and `[1, 2,]` are invalid.
- However, they are extremely common in hand-edited files (config files,
  package.json during development).
- JSON5, JSONC (JSON with Comments, used by VS Code), and HJSON all allow
  trailing commas.
- Strategy: attempt strict parse first. If it fails, retry with a lenient
  parser that strips trailing commas. Flag the file as "non-strict JSON" in
  metadata.

#### Comments

- Standard JSON has no comment syntax. This is a deliberate design decision by
  Douglas Crockford.
- JSONC allows `//` single-line and `/* */` multi-line comments (used by
  `tsconfig.json`, VS Code settings, etc.).
- JSON5 also supports comments, plus unquoted keys, trailing commas, and more.
- Strategy: if strict parse fails, attempt to strip comments (both styles)
  and re-parse. Alternatively, use a JSONC parser. Flag accordingly.

#### Single-Quoted Strings

- RFC 8259 requires double quotes for strings. `{'key': 'value'}` is invalid
  JSON but valid JavaScript.
- Seen in: log output from Python's `str()` on dicts, some ad-hoc tooling.
- Strategy: if parse fails, try replacing single quotes with double quotes as
  a last resort. This is fragile (strings containing apostrophes will break),
  so flag as "malformed JSON - single quotes detected."

#### Other Edge Cases

- **Numeric precision**: JSON numbers have arbitrary precision in the spec, but
  JavaScript `JSON.parse` loses precision for integers > 2^53. If the target
  schema needs to represent big integers, use a parser that supports BigInt or
  string-preserving numbers.
- **Duplicate keys**: RFC 8259 says keys SHOULD be unique but does not forbid
  duplicates. Behavior is undefined: some parsers take the last value, some
  take the first, some error. For schema inference, either strategy works as
  long as it is consistent.
- **Unicode escapes**: `\uXXXX` escapes, including surrogate pairs for
  characters outside the BMP. Most parsers handle this, but be aware of
  unpaired surrogates.
- **Infinity and NaN**: Not valid JSON but produced by some serializers (e.g.,
  Python's `json.dumps` with `allow_nan=True`). Strategy: detect and replace
  with null or a sentinel string.
- **Very deeply nested structures**: Some JSON files (especially generated
  ones) have nesting depths > 100. Recursive-descent parsers may overflow the
  stack. Use iterative or depth-limited parsing.
- **Empty files**: A zero-byte file is not valid JSON. Treat as a special case.
- **Whitespace-only files**: Also not valid JSON. Treat similarly to empty.

### 1.4 Streaming vs. Full-Load Parsing

#### Full-Load Parsing

- Read the entire input into memory, parse it into a native object tree.
- Simple to implement. The entire structure is available for traversal.
- Memory cost: roughly 3-10x the input file size (due to object overhead,
  string copies, hash maps for object keys).
- Practical limit: ~100 MB - 1 GB depending on available RAM.
- Appropriate for: config files, small API responses, most interactive use.

#### Streaming / SAX-Style Parsing

- Process the input as a stream of tokens or events (start_object, key,
  string_value, end_object, etc.) without building the full tree.
- Memory cost: O(depth) rather than O(size). Can process files of arbitrary
  size.
- Implementations:
  - **Node.js**: `stream-json` (SAX-inspired, composable stream pipelines),
    `clarinet` (SAX-style, event-based).
  - **Python**: `ijson` (iterative JSON parser backed by YAJL), `json-stream`.
  - **Rust**: `serde_json::StreamDeserializer`, `json-event-parser`.
  - **Go**: `encoding/json.Decoder.Token()`.
  - **C/C++**: RapidJSON SAX API, YAJL.
- For schema inference specifically, streaming is ideal because:
  - You only need to observe the structure and value types, not retain all data.
  - You can maintain a schema accumulator that merges as events arrive.
  - For NDJSON, you can process one record at a time and discard it.
- Downside: more complex code; random access to earlier parts of the document
  is not possible without buffering.

#### Hybrid Approach

- Use streaming to detect format and scan the first N records.
- If the file is small enough, fall back to full-load for simplicity.
- If the file is large or the format is NDJSON, stay in streaming mode.
- Report schema after scanning a configurable number of records (e.g., 1000)
  or after exhausting the input.

#### Chunk-Based Sampling

- For very large files (multi-GB), it may be impractical even to stream the
  entire file.
- Strategy: read the first N records, skip to random offsets and read M more
  records, read the last P records.
- This gives statistical coverage without full scans.
- Risk: rare fields or type variations may be missed. Document the sampling
  strategy in the schema metadata (e.g., "inferred from 5000 of ~2M records").

---

## 2. Schema Representation Formats

### 2.1 JSON Schema (Draft 2020-12)

JSON Schema is the dominant standard for describing the structure of JSON data.
Draft 2020-12 (released 2022) is the latest stable draft.

#### Key Features (2020-12)

- **Type system**: `null`, `boolean`, `integer`, `number`, `string`, `array`,
  `object`. Union types via `type: [...]` or `oneOf`/`anyOf`.
- **String formats**: `date-time`, `date`, `time`, `email`, `idn-email`, `uri`,
  `uri-reference`, `iri`, `hostname`, `ipv4`, `ipv6`, `uuid`, `regex`,
  `json-pointer`, `duration`, and more.
- **Numeric constraints**: `minimum`, `maximum`, `exclusiveMinimum`,
  `exclusiveMaximum`, `multipleOf`.
- **String constraints**: `minLength`, `maxLength`, `pattern`.
- **Array keywords**: `prefixItems` (replaces old `items` for tuples), `items`
  (replaces old `additionalItems`), `contains`, `minItems`, `maxItems`,
  `uniqueItems`.
- **Object keywords**: `properties`, `patternProperties`,
  `additionalProperties`, `required`, `propertyNames`, `minProperties`,
  `maxProperties`.
- **Composition**: `allOf`, `anyOf`, `oneOf`, `not`, `if`/`then`/`else`.
- **References**: `$ref`, `$defs` (local definitions). Dynamic references via
  `$dynamicRef` / `$dynamicAnchor`.
- **Annotations**: `title`, `description`, `default`, `examples`,
  `deprecated`, `readOnly`, `writeOnly`.
- **Content**: `contentEncoding`, `contentMediaType`, `contentSchema` for
  describing encoded content within strings.
- **Vocabulary system**: Schemas can declare which vocabularies they require
  processors to understand, enabling extensibility.

#### Pros as an Output Format

- **Industry standard**: widely supported by validators (Ajv, jsonschema,
  everit, etc.), code generators (quicktype, openapi-generator), documentation
  tools (Redoc, Swagger UI), and API frameworks (OpenAPI 3.1 uses JSON Schema
  2020-12 directly).
- **Rich expressiveness**: can describe complex union types, conditional
  schemas, patterns, and constraints.
- **Self-describing**: schemas are themselves JSON, so they can be
  programmatically processed, diffed, and versioned.
- **Format annotations**: the `format` keyword provides a place to store
  semantic type information (e.g., "this string is an email").
- **Extensibility**: custom keywords can be added via the vocabulary mechanism
  or simple convention (e.g., `x-cardinality`).

#### Cons as an Output Format

- **Verbose**: even a simple schema for a flat object with 5 fields is 30+
  lines. Deeply nested objects produce large schema files.
- **Complexity**: the composition keywords (`oneOf`, `anyOf`, `allOf`,
  `if`/`then`/`else`) can produce schemas that are hard for humans to read.
  Schema inference tools that try to be precise often produce `oneOf` with many
  branches.
- **No ordered fields**: JSON Schema does not capture the order of keys in an
  object (since JSON objects are unordered by spec). If key order matters
  (e.g., for display), it must be represented separately.
- **Limited "column statistics"**: JSON Schema has no built-in way to express
  cardinality, null rates, value distributions, or sample values beyond the
  `examples` annotation. You would need custom extension keywords.
- **No schema-level metadata about the dataset**: things like "total record
  count", "date range of data", "sampling strategy" are not part of the
  vocabulary. You would add these as custom annotations on the root schema.
- **Integer vs Number ambiguity**: JSON has no integer type at the syntax level
  (all numbers are IEEE 754). JSON Schema distinguishes `integer` from
  `number`, but inferring which one to use requires heuristics (is `1.0` an
  integer?).
- **Tooling inconsistencies**: Not all validators fully support 2020-12 yet.
  Ajv v8 does; many others lag behind on `prefixItems`, `$dynamicRef`, etc.

#### What Information Is Lost When Converting Observations to JSON Schema?

This is a critical question for autoschema. Here is a catalogue of information
that raw data contains but a JSON Schema typically does not preserve:

| Observation | JSON Schema Representation | What Is Lost |
|---|---|---|
| Exact set of observed values | `enum` (if small) or `type` | Distribution, frequencies, long-tail values |
| Value frequencies | Not represented | Which values are common vs. rare |
| Null rate (e.g., 30% null) | `type: ["string", "null"]` | The percentage; just "nullable or not" |
| Field presence rate (e.g., field appears in 60% of records) | Not in `required` means optional | The exact rate; just "required or not" |
| Numeric range [3.2, 98.7] | `minimum`, `maximum` | Histogram/distribution shape |
| String length range [1, 255] | `minLength`, `maxLength` | Distribution of lengths |
| Date formats seen ("2024-01-15", "Jan 15, 2024") | `format: "date"` or pattern | Which specific formats, how many variants |
| Key ordering | Not represented | The typical order fields appear in |
| Co-occurrence patterns (field A present iff field B present) | Partially via `if`/`then` | Complex correlations |
| Semantic meaning ("this is a country code") | `format` or `title`/`description` | Only if explicitly annotated |
| Record count used for inference | Not represented | How confident we are in the schema |
| Sampling strategy | Not represented | Bias in the inferred schema |
| Nesting depth statistics | Implicitly in structure | How consistent nesting is |
| Polymorphic shapes (tagged unions) | `oneOf` with discriminator | Which variant is most common |

Recommendation: define a set of custom annotation keywords (e.g.,
`x-observed-count`, `x-null-rate`, `x-unique-count`, `x-sample-values`,
`x-min-observed`, `x-max-observed`) that ride alongside the standard schema
keywords. This keeps the schema valid JSON Schema while preserving the
analytical metadata.

### 2.2 TypeScript Interfaces

```typescript
interface User {
  id: number;
  name: string;
  email: string | null;
  roles: string[];
  address?: {
    street: string;
    city: string;
    zip: string;
  };
}
```

- **Pros**: familiar to web developers; concise; naturally supports union
  types (`string | number`), optional fields (`?`), and generics.
- **Cons**: no runtime validation (types are erased at compile time); cannot
  express constraints like `minimum: 0` or `pattern: "^[A-Z]{2}$"`; no
  standard for annotations like descriptions or examples; not a standalone
  format (requires TypeScript toolchain context).
- **Use case**: excellent as a secondary output alongside JSON Schema for
  developer convenience.
- **Tools**: quicktype generates TS interfaces from JSON Schema or sample data.

### 2.3 Zod Schemas

```typescript
import { z } from "zod";

const UserSchema = z.object({
  id: z.number().int().nonnegative(),
  name: z.string().min(1).max(255),
  email: z.string().email().nullable(),
  roles: z.array(z.string()),
  address: z.object({
    street: z.string(),
    city: z.string(),
    zip: z.string().regex(/^\d{5}(-\d{4})?$/),
  }).optional(),
});

type User = z.infer<typeof UserSchema>;
```

- **Pros**: combines schema definition with runtime validation AND TypeScript
  type inference in one declaration. Very popular in the TypeScript/Node
  ecosystem. Expressive constraint system (`.min()`, `.max()`, `.email()`,
  `.regex()`, `.refine()` for custom logic). Composable (`.extend()`,
  `.merge()`, `.pick()`, `.omit()`).
- **Cons**: TypeScript-specific (not language-agnostic); schemas are code, not
  data (harder to serialize, diff, or store); the Zod API is a moving target
  across major versions (v3 vs v4); no standardized serialization format.
- **Use case**: output Zod schemas when the target audience is TypeScript
  developers who want copy-paste-ready validation code.

### 2.4 Apache Avro Schema

```json
{
  "type": "record",
  "name": "User",
  "namespace": "com.example",
  "fields": [
    {"name": "id", "type": "long"},
    {"name": "name", "type": "string"},
    {"name": "email", "type": ["null", "string"], "default": null},
    {"name": "roles", "type": {"type": "array", "items": "string"}},
    {"name": "address", "type": ["null", {
      "type": "record",
      "name": "Address",
      "fields": [
        {"name": "street", "type": "string"},
        {"name": "city", "type": "string"},
        {"name": "zip", "type": "string"}
      ]
    }], "default": null}
  ]
}
```

- **Pros**: first-class union types (nullable by convention: `["null", "T"]`);
  excellent schema evolution support (field addition/removal/renaming with
  rules); compact binary serialization; widely used in Kafka/data pipelines;
  schema is JSON, so easy to process.
- **Cons**: no constraints (no min/max, no patterns); limited to Avro's type
  system (no `integer` vs `float` -- just `int`, `long`, `float`, `double`);
  requires named records (every object needs a `name`); less familiar to web
  developers.
- **Schema evolution**: Avro has explicit compatibility rules (BACKWARD,
  FORWARD, FULL). Fields can be added with defaults, removed if they had
  defaults, types can be promoted (int -> long -> float -> double).

### 2.5 Protocol Buffers (protobuf)

```protobuf
syntax = "proto3";

message User {
  int64 id = 1;
  string name = 2;
  optional string email = 3;
  repeated string roles = 4;
  optional Address address = 5;
}

message Address {
  string street = 1;
  string city = 2;
  string zip = 3;
}
```

- **Pros**: very compact binary encoding; strong schema evolution via field
  numbers; excellent cross-language support (C++, Java, Python, Go, etc.);
  gRPC integration.
- **Cons**: proto3 has no null type (everything has a zero-value default);
  no union types without `oneof`; no constraints; field numbers are mandatory
  and must be managed; not JSON-native. Generating proto definitions from JSON
  is lossy because JSON's dynamic typing does not map cleanly to proto's
  static typing.
- **Use case**: output protobuf definitions when users need to define message
  schemas for data pipelines or gRPC services. Less relevant for JSON schema
  inference but potentially useful as a secondary output.

### 2.6 Format Comparison Summary

| Feature | JSON Schema | TypeScript | Zod | Avro | Protobuf |
|---|---|---|---|---|---|
| Language-agnostic | Yes | No (TS) | No (TS) | Yes | Yes |
| Runtime validation | Via validators | No | Built-in | Via Avro libs | Via protobuf libs |
| Constraints (min/max/pattern) | Yes | No | Yes | No | No |
| Nullable types | Yes | Yes | Yes | Yes (union) | Limited (proto3) |
| Schema evolution | Manual | N/A | Manual | Built-in rules | Via field numbers |
| Human readability | Medium | High | High | Medium | High |
| Ecosystem size | Large | Huge | Large (growing) | Large (data eng) | Huge |
| Serialization format | JSON | N/A | Code | JSON + binary | Binary + text |

---

## 3. Schema Merging Strategies

When inferring a schema from multiple JSON records, you observe one record at a
time and must merge its "shape" into an accumulating schema. This section
explores the strategies, tradeoffs, and edge cases.

### 3.1 The Core Algorithm

```
schema = empty
for each record in input:
    record_schema = infer_schema(record)
    schema = merge(schema, record_schema)
return schema
```

The `infer_schema` function converts a single JSON value into a schema
descriptor. The `merge` function combines two schema descriptors into one that
is compatible with both inputs.

### 3.2 Widening vs. Narrowing

#### Widening (Union / Generalization)

- When two schemas conflict, create a union that accepts both.
- Example: field `age` is `integer` in record 1 and `string` in record 2.
  Widened schema: `type: ["integer", "string"]` (or `oneOf`).
- This is the **safe default** for schema inference: the resulting schema will
  validate all observed data.
- Risk: over-widening. If you see `integer` 999 times and `string` once (due
  to a data error), the schema still says `integer | string`. You might want
  to flag the minority type as an anomaly rather than a legitimate variant.

#### Narrowing (Intersection / Specialization)

- When two schemas overlap, take the intersection (most restrictive).
- Example: field `score` has `minimum: 0` in batch A and `minimum: 10` in
  batch B. Narrowed: `minimum: 10`.
- This is used in schema VALIDATION (allOf), not typically in schema
  INFERENCE.
- For inference, narrowing is generally wrong: you would reject data you have
  already observed.
- Exception: when merging `required` fields. If field `x` is present in
  records 1-99 but absent in record 100, narrowing says `x` is optional.
  This is actually the correct inference behavior (you are narrowing the
  `required` set, which widens what the schema accepts).

#### Practical Widening Rules

| Schema A | Schema B | Merged Result |
|---|---|---|
| `integer` | `integer` | `integer` |
| `integer` | `number` | `number` (integer is a subset of number) |
| `integer` | `string` | `oneOf: [integer, string]` |
| `string` | `null` | `type: ["string", "null"]` |
| `{a: int, b: str}` | `{a: int, c: str}` | `{a: int (required), b: str (optional), c: str (optional)}` |
| `array<int>` | `array<string>` | `array<int \| string>` |
| `array<int>` | `int` | `oneOf: [array<int>, int]` |
| `{a: int}` | `{a: str}` | `{a: int \| str}` |

### 3.3 Merging Object Schemas

Objects are the most complex case. Key decisions:

1. **Property union**: The merged schema has all properties seen in ANY input.
2. **Required intersection**: A property is `required` only if it appears in
   ALL inputs. Otherwise it is optional.
3. **Per-property type merge**: For each property, recursively merge the types
   observed across inputs.
4. **Additional properties**: If some records have properties not seen in
   others, decide whether to allow `additionalProperties` or just list all
   observed properties with optionality.

#### Tracking Field Presence

Rather than a simple boolean (required vs. optional), track a counter:

```
field "name": seen 1000/1000 records -> required
field "email": seen 950/1000 records -> optional (but 95% present)
field "fax": seen 3/1000 records -> optional (0.3% present, likely rare)
```

This lets the user decide their threshold for `required` vs. optional, and
also informs data quality analysis.

### 3.4 Merging Array Schemas

Arrays need special handling:

- **Homogeneous arrays** (all elements same type): merge element schemas across
  all observed arrays. If record 1 has `[1, 2, 3]` and record 2 has
  `[4, 5, "six"]`, the merged element schema is `integer | string`.
- **Tuple arrays** (fixed length, positional types): if arrays consistently
  have the same length and each position has a distinct type, infer a tuple
  schema using `prefixItems`.
- **Mixed-length arrays**: default to homogeneous array schema. Tuple inference
  requires consistent lengths AND type variation by position.
- **Empty arrays**: an empty array `[]` contributes no element type information.
  Track how many empty arrays were seen. If ALL arrays are empty, element type
  is unknown.

#### Heuristic: Tuple vs. List

```
If all observed arrays have the same length L:
  If the types at each position are consistent but different across positions:
    -> Tuple schema (prefixItems)
  If the types at each position are all the same:
    -> Could be either. Default to list (items) for simplicity.
If array lengths vary:
  -> List schema (items), merge all element types.
```

### 3.5 Conflict Resolution Strategies

When a field has contradictory types across records, there are several
strategies:

#### Strategy 1: Union Type (Default)

Create `oneOf` or `anyOf` with all observed types. This is lossless but can
produce complex schemas.

#### Strategy 2: Majority Type with Anomaly Flagging

If 99% of values are integers and 1% are strings, infer `integer` and flag the
strings as anomalies. This produces cleaner schemas but requires a threshold
parameter.

#### Strategy 3: Type Promotion

Define a promotion hierarchy and always promote to the wider type:

```
null < boolean < integer < number < string
```

Under this strategy, `integer` + `string` = `string` (since all integers can
be represented as strings). This is aggressive and lossy but produces the
simplest possible schema.

#### Strategy 4: Tagged Union Detection

If records have a "discriminator" field (e.g., `"type": "person"` vs
`"type": "company"`), detect this and produce a proper discriminated union
schema:

```json
{
  "oneOf": [
    {
      "properties": {
        "type": {"const": "person"},
        "name": {"type": "string"},
        "age": {"type": "integer"}
      }
    },
    {
      "properties": {
        "type": {"const": "company"},
        "name": {"type": "string"},
        "employee_count": {"type": "integer"}
      }
    }
  ],
  "discriminator": {"propertyName": "type"}
}
```

Detection heuristic: look for a string field with low cardinality where
different values correlate with different sets of other fields.

### 3.6 Incremental vs. Batch Merging

#### Incremental (Online)

- Process records one at a time, merging into an accumulator.
- Memory: O(schema_size), independent of data size.
- Suitable for streaming.
- Disadvantage: once a field is marked optional (because it was absent in one
  record), it stays optional forever. You cannot "undo" observations.

#### Batch (Offline)

- Collect all records, then compute the schema.
- Allows statistical analysis: you know the exact field presence rates, type
  distributions, etc.
- Disadvantage: requires holding all data (or at least all unique shapes) in
  memory.

#### Two-Pass Approach

- Pass 1 (streaming): collect per-field type sets and counters. No full schema
  construction yet.
- Pass 2 (batch): use the collected statistics to make informed decisions about
  required vs. optional, union types vs. anomalies, tuple vs. list, etc.
- Best of both worlds but requires two passes over the data.

### 3.7 Existing Tools and Their Merging Behavior

#### GenSON (Python)

- Merges schemas by taking the union of properties and the intersection of
  required fields.
- Type conflicts produce `anyOf`.
- Supports incremental merging: `builder.add_object(obj1); builder.add_object(obj2)`.
- Compatible with JSON Schema Draft 6+.

#### genson-rs (Rust)

- 25-75x faster than Python GenSON.
- Same merging semantics.

#### quicktype

- Generates types (not schemas) from sample JSON.
- Uses heuristics to detect union types, optional fields, and enums.
- Can infer TypeScript, Go, Rust, C#, and many other language types.
- Does not produce JSON Schema directly but can consume it.

#### Databricks Auto Loader Schema Inference

- Designed for streaming data lakes.
- Uses "rescued data column" for values that do not match the inferred schema.
- Schema evolution: can add new columns, widen types (e.g., int -> long),
  but does not remove columns.

---

## 4. Real-World JSON Data Patterns

### 4.1 API Responses

#### Envelope Pattern

Most REST APIs wrap their payload in an envelope:

```json
{
  "status": "success",
  "data": { ... },
  "meta": {
    "request_id": "abc-123",
    "timestamp": "2024-01-15T10:30:00Z"
  }
}
```

The actual data of interest is inside `data`. Schema inference should detect
envelope patterns and optionally "unwrap" them to focus on the payload.

Common envelope fields:
- `status`, `success`, `ok`, `error`, `code` -- response status
- `data`, `result`, `results`, `payload`, `body` -- actual data
- `meta`, `metadata`, `_meta` -- request/response metadata
- `message`, `msg`, `error_message` -- human-readable status

#### Pagination

```json
{
  "data": [...],
  "pagination": {
    "page": 1,
    "per_page": 25,
    "total": 1234,
    "total_pages": 50
  }
}
```

Or cursor-based:

```json
{
  "items": [...],
  "next_cursor": "eyJpZCI6MTAwfQ==",
  "has_more": true
}
```

Schema inference should recognize that the interesting schema is the element
type of the `data`/`items`/`results` array, not the pagination wrapper.

#### Error Shapes

APIs often have different shapes for success vs. error responses:

```json
// Success
{"status": "ok", "data": {"id": 1, "name": "Alice"}}

// Error
{"status": "error", "error": {"code": 404, "message": "Not found"}}
```

If both shapes appear in the input, the schema should represent this as a
discriminated union on the `status` field.

#### Common API Conventions

- **JSON:API**: standardized envelope with `data`, `errors`, `meta`, `links`,
  `included`, `relationships`. Data items have `id`, `type`, `attributes`.
- **GraphQL responses**: `{"data": {...}, "errors": [...]}`.
- **HAL (Hypertext Application Language)**: `_links`, `_embedded`.
- **OData**: `@odata.context`, `@odata.nextLink`, `value` array.

### 4.2 Configuration Files

#### Characteristics

- Usually a single JSON object (not an array).
- Often hand-edited, so may contain:
  - Comments (JSONC format for tsconfig.json, VS Code settings, etc.)
  - Trailing commas
  - Deeply nested structures
- Key names are often descriptive and hierarchical:
  `"compilerOptions"`, `"include"`, `"exclude"`.
- Values are diverse: strings, numbers, booleans, arrays of strings, nested
  objects.
- Often has a well-known schema already (e.g., package.json, tsconfig.json),
  but the tool should still infer from the data for unknown config formats.

#### Common Config Patterns

- **Feature flags**: `{"features": {"darkMode": true, "betaSearch": false}}`.
- **Environment-specific overrides**: `{"database": {"host": "localhost", "port": 5432}}`.
- **Lists of rules or plugins**: `{"plugins": ["plugin-a", "plugin-b"]}` or
  `{"rules": {"no-console": "warn", "semi": ["error", "always"]}}`.
- **Path patterns**: values that are file paths or glob patterns.

### 4.3 Log Data (Structured Logging)

#### Characteristics

- Typically NDJSON (one JSON object per log line).
- High volume: millions of records.
- Semi-structured: a common set of base fields plus variable fields depending
  on the log event type.

#### Common Log Schemas

**Elastic Common Schema (ECS)**:
```json
{
  "@timestamp": "2024-01-15T10:30:00.123Z",
  "log.level": "info",
  "message": "User logged in",
  "ecs.version": "8.10.0",
  "process.pid": 12345,
  "host.hostname": "web-01"
}
```

**Bunyan format**:
```json
{
  "v": 0,
  "level": 30,
  "name": "myapp",
  "hostname": "web-01",
  "pid": 12345,
  "time": "2024-01-15T10:30:00.123Z",
  "msg": "User logged in"
}
```

**CloudWatch Logs / Application Insights**:
```json
{
  "timestamp": 1705312200123,
  "level": "INFO",
  "logger": "com.example.MyClass",
  "message": "Processing request",
  "context": {
    "requestId": "abc-123",
    "userId": "user-456"
  }
}
```

#### Schema Inference Challenges with Logs

- **Variable fields**: different event types have different fields. The schema
  will have many optional fields.
- **Dynamic keys**: some loggers add arbitrary key-value pairs as context.
  These show up as properties that appear in <1% of records.
- **Nested vs. flat**: some formats use dot-notation in keys
  (`"log.level"`, `"host.hostname"`) while others use nesting. The schema
  needs to handle both.
- **Timestamp formats**: integer (epoch millis), ISO 8601 string, or custom
  formats.
- **Level encoding**: string (`"info"`, `"INFO"`, `"Info"`), integer (30, 40),
  or mixed.

### 4.4 Data Exports (Tabular/Flat Records)

#### Characteristics

- Array of flat objects (no nesting), resembling CSV rows.
- All records typically have the same fields.
- Values are often strings (because the source was CSV and types were not
  parsed).
- Numeric and date values may be string-encoded: `"123"`, `"2024-01-15"`.

#### Schema Inference Opportunities

- Detect string-encoded numbers and dates: if a string field contains only
  values like `"123"`, `"456"`, `"789"`, infer that it is semantically
  numeric.
- Detect boolean-like strings: `"true"`, `"false"`, `"yes"`, `"no"`, `"1"`,
  `"0"`.
- Detect categorical fields: if a string field has <20 unique values across
  thousands of records, it is likely an enum.

### 4.5 Domain-Specific JSON Formats

#### GeoJSON (RFC 7946)

```json
{
  "type": "FeatureCollection",
  "features": [
    {
      "type": "Feature",
      "geometry": {
        "type": "Point",
        "coordinates": [102.0, 0.5]
      },
      "properties": {
        "name": "Sample Point"
      }
    }
  ]
}
```

- Fixed structure: `type` field is a discriminator (`Point`, `LineString`,
  `Polygon`, `MultiPoint`, `MultiLineString`, `MultiPolygon`,
  `GeometryCollection`, `Feature`, `FeatureCollection`).
- `coordinates` is an array of arrays (depth depends on geometry type).
- `properties` is a free-form object (this is where schema inference is most
  valuable).
- Detection: look for `"type": "FeatureCollection"` or `"type": "Feature"`
  at the top level.

#### JSON-LD (Linked Data)

```json
{
  "@context": "https://schema.org/",
  "@type": "Person",
  "name": "Jane Doe",
  "jobTitle": "Professor",
  "telephone": "(425) 123-4567",
  "url": "http://www.janedoe.com"
}
```

- Uses `@context` and `@type` keywords for semantic linking.
- Types are IRIs (Internationalized Resource Identifiers) that reference
  external vocabularies.
- Detection: presence of `@context` and/or `@type` keys.
- Schema inference should recognize these as structural metadata, not data
  fields.

#### FHIR (Healthcare)

```json
{
  "resourceType": "Patient",
  "id": "example",
  "name": [{"family": "Doe", "given": ["John"]}],
  "birthDate": "1990-01-15"
}
```

- `resourceType` is a discriminator for the resource type.
- Defined by HL7 FHIR specification with hundreds of resource types.
- Detection: presence of `resourceType` key.

#### JSON:API

```json
{
  "data": {
    "type": "articles",
    "id": "1",
    "attributes": {
      "title": "JSON:API paints my bikeshed!"
    },
    "relationships": {
      "author": {"data": {"type": "people", "id": "9"}}
    }
  }
}
```

- Highly structured envelope with `data`, `type`, `id`, `attributes`,
  `relationships`, `links`, `meta`.
- Detection: top-level `data` with nested `type`/`id`/`attributes`.

### 4.6 What Makes Real-World JSON Messy?

A comprehensive catalogue of messiness:

1. **Inconsistent types**: same field is `string` in some records, `number` in
   others, `null` in yet others. Often due to upstream bugs or different data
   sources being merged.

2. **String-encoded values**: numbers, booleans, dates, and even nested JSON
   encoded as strings. Example: `"metadata": "{\"key\":\"value\"}"`. This is
   extremely common in log data and data warehouse exports.

3. **Inconsistent null representations**: `null`, `""`, `"null"`, `"N/A"`,
   `"none"`, `"-"`, `0`, `false` all used to mean "no value."

4. **Inconsistent date formats**: ISO 8601, Unix timestamps (seconds vs.
   milliseconds), locale-specific formats (`"01/15/2024"` vs `"15/01/2024"`),
   relative dates (`"yesterday"`).

5. **Mixed casing of keys**: `"firstName"`, `"first_name"`, `"FirstName"`,
   `"FIRST_NAME"` across different records or even within the same record.

6. **Sparse objects**: most fields are null/absent in most records. Common in
   data exports from systems with many optional fields.

7. **Deeply nested structures**: 10+ levels of nesting, often with
   inconsistent structure at each level.

8. **Arrays of mixed types**: `[1, "two", null, {"three": 3}]`. Sometimes
   intentional (tagged unions), sometimes accidental.

9. **Large arrays with subtle variation**: 10,000-element arrays where element
   #7,432 has a different shape than the rest.

10. **Escaped/double-encoded data**: JSON within JSON strings, HTML entities
    within values, URL-encoded values.

11. **Numeric precision issues**: `0.1 + 0.2 = 0.30000000000000004` appearing
    in data. Very large integers losing precision.

12. **Schema drift over time**: the JSON structure changes between API versions
    or over time as the upstream system evolves. A dataset spanning years may
    have multiple shapes.

13. **Non-deterministic field ordering**: the same logical record has fields in
    different orders across instances.

14. **Magic values**: sentinel values like `-1` for "unknown", `9999-12-31`
    for "no end date", `"TBD"` for "not yet determined."

15. **Truncated data**: incomplete JSON due to log rotation, network timeouts,
    or buffer overflows.

16. **Duplicate keys**: `{"a": 1, "a": 2}` -- technically allowed by RFC 8259
    but behavior is undefined.

17. **Polymorphic fields**: a field is sometimes a single object and sometimes
    an array of objects (common in XML-to-JSON conversions where single child
    elements become objects and multiple children become arrays).

---

## 5. Value Analysis Techniques

Beyond structural schema inference, analyzing the actual values provides much
richer metadata. This section covers techniques for characterizing value
distributions.

### 5.1 Cardinality Analysis

**Definition**: cardinality is the number of distinct values observed for a
field.

#### Cardinality Categories

| Cardinality | Example | Implication |
|---|---|---|
| 1 (constant) | `"status": "active"` in every record | Could be a `const` in schema; might be a filter artifact |
| 2-5 (very low) | `"type": "A" \| "B" \| "C"` | Likely an enum; represent as `enum` in schema |
| 6-50 (low) | Country codes, status values | Probably categorical; consider `enum` |
| 51-1000 (medium) | City names, product categories | Categorical but large; enum may be unwieldy |
| >1000 (high) | User IDs, email addresses, timestamps | Identifier or free-form field; not an enum |
| Equal to record count (unique) | Primary keys, UUIDs | Likely an identifier field |

#### Implementation

- For exact cardinality: use a `Set` or `HashSet` to collect unique values.
  Memory cost: O(unique_values * avg_value_size).
- For approximate cardinality (large datasets): use HyperLogLog, which
  estimates cardinality with ~2% error using only ~12 KB of memory regardless
  of dataset size.
- Track the first N unique values (e.g., first 100) for enum detection and
  sample display.
- For string fields, also track the most common values (top-K frequency).

#### Cardinality Ratios

- `cardinality / total_records`: if close to 1.0, field is likely a unique ID.
  If close to 0.0, field is likely categorical.
- `cardinality / max_possible_cardinality`: e.g., for a boolean field, max
  cardinality is 2 (or 3 with null). For an integer field with `minimum: 0`
  and `maximum: 10`, max cardinality is 11.

### 5.2 Distribution Analysis

#### Numeric Fields

- **Range**: `[min, max]`. Store as `x-min-observed` and `x-max-observed`.
- **Central tendency**: mean, median. Useful for detecting outliers.
- **Percentiles**: p25, p50, p75, p95, p99. Reveals distribution shape.
- **Histogram**: bucket values into ranges and count. Useful for detecting
  bimodal distributions or outliers.
- **Standard deviation**: high variance suggests diverse data; very low
  variance suggests the field might be nearly constant.
- **Integer vs. float**: if all observed values have no fractional part, the
  field is likely semantically integer even if encoded as float.
- **Special values**: count of 0, -1, MAX_INT, etc. These may be sentinels.

#### String Fields

- **Length distribution**: `[min_length, max_length]`, mean length, length
  histogram.
- **Character set analysis**: ASCII only? Unicode? Contains digits? Contains
  special characters?
- **Pattern detection**: do all values match a regex? Common patterns:
  - UUID: `/^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/i`
  - ISO date: `/^\d{4}-\d{2}-\d{2}$/`
  - Email: `/^[^@]+@[^@]+\.[^@]+$/`
  - URL: `/^https?:\/\//`
  - IP address: `/^\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}$/`
  - Phone number: various patterns with country codes
- **Prefix/suffix commonality**: if all values start with `"usr_"` or end with
  `".jpg"`, this is useful metadata.
- **Case analysis**: all uppercase? All lowercase? Mixed? CamelCase?
  snake_case?

#### Array Fields

- **Length distribution**: min, max, mean, median number of elements.
- **Empty rate**: percentage of arrays that are empty `[]`.
- **Element type consistency**: what percentage of arrays have all elements of
  the same type?

#### Boolean Fields

- **True rate**: percentage of `true` values. If >99% true or >99% false, the
  field may be nearly constant.

### 5.3 Null/Missing Rate Analysis

#### Null vs. Missing

These are semantically different in JSON:

- **Null**: the field is present with value `null`. Means "known to be absent"
  or "explicitly no value."
  ```json
  {"name": "Alice", "middle_name": null}
  ```
- **Missing**: the field is not present in the object. Means "no information
  provided" or "not applicable."
  ```json
  {"name": "Alice"}
  ```

For schema inference, track both separately:

```
field "middle_name":
  present_non_null: 450 (45%)
  present_null: 200 (20%)
  missing: 350 (35%)
```

#### Implications for Schema

| Present Rate | Null Rate | Schema Decision |
|---|---|---|
| 100% | 0% | Required, non-nullable |
| 100% | >0% | Required, nullable (`type: ["string", "null"]`) |
| <100% | 0% | Optional, non-nullable (field may be absent) |
| <100% | >0% | Optional, nullable (field may be absent OR null) |
| <5% | any | Possibly a rarely-used field; flag for review |
| 0% | 100% | Always null when present; possibly deprecated or unused |

#### Correlation Analysis

- Do null/missing rates correlate across fields? E.g., if `shipping_address`
  is null, is `shipping_date` always null too? This suggests a conditional
  relationship that could be expressed with `if`/`then` in JSON Schema.
- Do null rates change over time? Could indicate schema evolution.

### 5.4 Semantic Type Detection

The most valuable -- and most challenging -- form of value analysis. The goal
is to infer not just the JSON type (`string`, `number`) but the semantic
meaning (email, phone number, country code, currency, etc.).

#### Detection Strategies

##### 1. Field Name Heuristics

The field name itself often reveals semantic intent:

| Name Pattern | Likely Semantic Type |
|---|---|
| `*email*`, `*mail*` | Email address |
| `*phone*`, `*tel*`, `*mobile*`, `*fax*` | Phone number |
| `*url*`, `*link*`, `*href*`, `*website*` | URL |
| `*date*`, `*time*`, `*_at`, `*_on`, `*timestamp*` | Date/time |
| `*id`, `*_id`, `*Id`, `*uuid*`, `*guid*` | Identifier |
| `*name*`, `*first_name*`, `*last_name*` | Person name |
| `*address*`, `*street*`, `*city*`, `*state*`, `*zip*`, `*postal*` | Address component |
| `*country*`, `*country_code*` | Country (code or name) |
| `*currency*`, `*currency_code*` | Currency code |
| `*lat*`, `*latitude*` | Latitude |
| `*lon*`, `*lng*`, `*longitude*` | Longitude |
| `*price*`, `*amount*`, `*cost*`, `*total*` | Monetary value |
| `*percent*`, `*rate*`, `*ratio*` | Percentage/ratio |
| `*color*`, `*colour*` | Color value |
| `*ip*`, `*ip_address*` | IP address |
| `*port*` | Port number |
| `*path*`, `*file*`, `*filename*`, `*dir*` | File path |
| `*password*`, `*secret*`, `*token*`, `*key*`, `*api_key*` | Sensitive/secret |
| `*version*` | Version string |
| `*lang*`, `*language*`, `*locale*` | Language/locale code |
| `*mime*`, `*content_type*` | MIME type |

##### 2. Value Pattern Matching

Apply regex patterns to sampled values:

```
Email:       /^[a-zA-Z0-9._%+-]+@[a-zA-Z0-9.-]+\.[a-zA-Z]{2,}$/
UUID:        /^[0-9a-f]{8}-[0-9a-f]{4}-[1-5][0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/i
ISO Date:    /^\d{4}-\d{2}-\d{2}$/
ISO DateTime:/^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}/
IPv4:        /^(\d{1,3}\.){3}\d{1,3}$/
IPv6:        /^([0-9a-fA-F]{1,4}:){7}[0-9a-fA-F]{1,4}$/
URL:         /^https?:\/\/[^\s]+$/
MAC Address: /^([0-9A-Fa-f]{2}[:-]){5}([0-9A-Fa-f]{2})$/
Hex Color:   /^#[0-9a-fA-F]{6}$/
US Phone:    /^(\+1)?[-.\s]?\(?\d{3}\)?[-.\s]?\d{3}[-.\s]?\d{4}$/
US ZIP:      /^\d{5}(-\d{4})?$/
SSN:         /^\d{3}-\d{2}-\d{4}$/    (sensitive!)
Credit Card: /^\d{4}[\s-]?\d{4}[\s-]?\d{4}[\s-]?\d{4}$/  (sensitive!)
```

##### 3. Dictionary Lookup

For categorical fields, check if values match known dictionaries:

- **ISO 3166-1 alpha-2**: country codes (`US`, `GB`, `DE`, ...)
- **ISO 3166-1 alpha-3**: country codes (`USA`, `GBR`, `DEU`, ...)
- **ISO 4217**: currency codes (`USD`, `EUR`, `GBP`, ...)
- **ISO 639-1**: language codes (`en`, `fr`, `de`, ...)
- **IANA time zones**: `America/New_York`, `Europe/London`, ...
- **MIME types**: `application/json`, `text/html`, ...
- **US states**: `CA`, `NY`, `TX`, ...
- **HTTP status codes**: `200`, `404`, `500`, ...
- **HTTP methods**: `GET`, `POST`, `PUT`, `DELETE`, ...

##### 4. Statistical Type Detection

- **Latitude**: number in range [-90, 90], often with 4-8 decimal places.
- **Longitude**: number in range [-180, 180], often with 4-8 decimal places.
- **Unix timestamp (seconds)**: integer in range [946684800, 2524608000]
  (roughly 2000-2050).
- **Unix timestamp (milliseconds)**: integer in range
  [946684800000, 2524608000000].
- **Port number**: integer in range [0, 65535].
- **HTTP status code**: integer in range [100, 599].
- **Percentage**: number in range [0, 100] or [0, 1].
- **Age**: integer in range [0, 150].
- **Year**: integer in range [1900, 2100].

##### 5. Combined Confidence Scoring

For each candidate semantic type, compute a confidence score:

```
score = (name_match_weight * name_score)
      + (pattern_match_weight * pattern_score)
      + (dictionary_match_weight * dictionary_score)
      + (statistical_match_weight * statistical_score)
```

Report the highest-scoring semantic type if above a threshold. Multiple
semantic types may apply (e.g., a field named `created_at` with ISO datetime
values matches both name and pattern heuristics with high confidence).

#### Sensitive Data Detection

Semantic type detection should specifically flag potentially sensitive fields:

- **PII (Personally Identifiable Information)**: names, email addresses, phone
  numbers, physical addresses, dates of birth, SSNs.
- **Financial**: credit card numbers, bank account numbers, routing numbers.
- **Authentication**: passwords, API keys, tokens, secrets, private keys.
- **Health**: medical record numbers, diagnoses (if detectable).

This is valuable for compliance (GDPR, HIPAA, PCI-DSS) and for warning users
about sensitive data in their schemas.

### 5.5 Implementation Considerations for Value Analysis

#### Sampling Strategy

For large datasets, analyzing every value is expensive. Use stratified sampling:

1. **First N records**: capture the initial structure.
2. **Random sample of M records**: capture the distribution.
3. **Last P records**: detect schema drift (later records may differ).
4. **Total**: N + M + P (e.g., 100 + 5000 + 100 = 5200 records analyzed).

Report the sampling parameters alongside results so users understand coverage.

#### Memory-Efficient Statistics

- Use streaming algorithms where possible:
  - **Min/Max**: O(1) memory.
  - **Mean**: running mean with O(1) memory.
  - **Variance/StdDev**: Welford's online algorithm, O(1) memory.
  - **Percentiles**: use t-digest or Q-digest for approximate percentiles
    with bounded memory.
  - **Cardinality**: HyperLogLog for approximate distinct counts.
  - **Top-K frequent values**: Count-Min Sketch + min-heap.
- For exact statistics on small datasets, just collect all values.

#### Thresholds and Configuration

Users should be able to configure:

- Minimum records before making schema decisions (e.g., do not declare
  `required` until 100+ records seen).
- Null rate threshold for nullable vs. non-nullable.
- Cardinality threshold for enum detection.
- Confidence threshold for semantic type detection.
- Whether to enable sensitive data detection.

---

## 6. Architectural Recommendations for autoschema

Based on this research, here are key design decisions for the autoschema
project:

### 6.1 Pipeline Architecture

```
Input -> Format Detector -> Parser -> Record Iterator ->
  Schema Inferrer -> Value Analyzer -> Schema Merger ->
    Output Formatter -> JSON Schema / TypeScript / Zod / etc.
```

### 6.2 Primary Output: JSON Schema (Draft 2020-12) with Extensions

- Use JSON Schema 2020-12 as the canonical output format.
- Add custom `x-*` annotation keywords for:
  - `x-observed-count`: how many records were analyzed.
  - `x-null-rate`: percentage of null values (0.0 to 1.0).
  - `x-missing-rate`: percentage of records where the field was absent.
  - `x-unique-count`: number of distinct values (or approximate).
  - `x-sample-values`: array of example values.
  - `x-min-observed` / `x-max-observed`: observed range for numbers.
  - `x-mean` / `x-median` / `x-stddev`: numeric statistics.
  - `x-min-length` / `x-max-length`: string length range.
  - `x-semantic-type`: inferred semantic type with confidence.
  - `x-sensitive`: boolean flag for potentially sensitive data.
  - `x-format-detected`: the input format (json, ndjson, concatenated).
  - `x-total-records`: total records in the input.
  - `x-sampling-strategy`: description of sampling if applicable.

### 6.3 Secondary Outputs

- TypeScript interfaces (for developer convenience).
- Zod schemas (for runtime validation).
- Avro schemas (for data pipeline integration).
- Plain-English summary (for non-technical stakeholders).

### 6.4 Key Design Principles

1. **Be lenient in what you accept**: handle BOM, trailing commas, comments,
   single quotes. Log warnings but do not fail.
2. **Be precise in what you produce**: output valid JSON Schema 2020-12. Test
   against Ajv or another compliant validator.
3. **Preserve information**: do not discard observations. The custom extensions
   carry the analytical metadata that JSON Schema alone would lose.
4. **Stream by default**: use streaming/incremental parsing for scalability.
   Fall back to full-load only when needed (e.g., for global statistics that
   require multiple passes).
5. **Make decisions configurable**: thresholds for required/optional, enum
   detection, sensitive data, type promotion -- all should be user-controlled.
6. **Detect and report anomalies**: do not just produce the schema; also
   produce a list of anomalies (type conflicts, suspicious values, rare
   fields, possible data quality issues).

---

## References and Sources

- [JSON Schema Draft 2020-12 Release Notes](https://json-schema.org/draft/2020-12/release-notes)
- [JSON Schema Draft 2020-12 Specification](https://json-schema.org/draft/2020-12)
- [JSON Schema Type-Specific Keywords](https://json-schema.org/understanding-json-schema/reference/type)
- [JSON Streaming (Wikipedia)](https://en.wikipedia.org/wiki/JSON_streaming)
- [NDJSON Specification](https://jsonltools.com/ndjson-format-specification)
- [NDJSON.com Definition](https://ndjson.com/definition/)
- [Relaxed JSON](https://www.relaxedjson.org/)
- [JSONC Specification](https://jsonc.org/)
- [JSON Trailing Commas & RFC 8259](https://jsonformatterspro.com/blog/json-trailing-comma-rfc-8259/)
- [tidwall/jsonc - Parse JSON with comments and trailing commas](https://github.com/tidwall/jsonc)
- [stream-json - Node.js streaming JSON parser](https://github.com/uhop/stream-json)
- [clarinet - SAX-based streaming JSON parser](https://github.com/dscape/clarinet)
- [json-stream (Python)](https://pypi.org/project/json-stream/)
- [Avro vs JSON Schema vs Protobuf (AutoMQ)](https://www.automq.com/blog/avro-vs-json-schema-vs-protobuf-kafka-data-formats)
- [Schema Evolution in Avro, Protobuf, and JSON Schema](https://www.javacodegeeks.com/2025/06/schema-evolution-in-apache-avro-protobuf-and-json-schema.html)
- [Schema Evolution in Avro, Protocol Buffers and Thrift (Kleppmann)](https://martin.kleppmann.com/2012/12/05/schema-evolution-in-avro-protocol-buffers-thrift.html)
- [Avro vs Protobuf vs JSON Schema (Conduktor)](https://www.conduktor.io/glossary/avro-vs-protobuf-vs-json-schema)
- [Zod Documentation](https://zod.dev/)
- [Zod GitHub](https://github.com/colinhacks/zod)
- [GenSON - Python JSON Schema Generator](https://github.com/wolverdude/GenSON)
- [genson-rs - Rust JSON Schema Inference](https://github.com/junyu-w/genson-rs)
- [quicktype - Generate Types from JSON](https://github.com/glideapps/quicktype)
- [json-schema-merge-allof](https://github.com/mokkabonna/json-schema-merge-allof)
- [Reducing Ambiguity in JSON Schema Discovery (Spoth, Kennedy)](https://odin.cse.buffalo.edu/papers/2021/SIGMOD-JsonSchemas.pdf)
- [Schema Inference for Massive JSON Datasets (Baazizi et al., EDBT 2017)](https://openproceedings.org/2017/conf/edbt/paper-62.pdf)
- [JSON Schema Inference Approaches (Springer)](https://link.springer.com/chapter/10.1007/978-3-030-65847-2_16)
- [Databricks Auto Loader Schema Inference](https://docs.databricks.com/aws/en/ingestion/cloud-object-storage/auto-loader/schema)
- [Ajv Type Coercion Rules](https://ajv.js.org/coercion.html)
- [Semantic Data Types (Begtin)](https://medium.com/@ibegtin/semantic-data-types-systematic-approach-and-types-registry-a2c2a60a467b)
- [Snowflake Sensitive Data Classification for JSON](https://docs.snowflake.com/en/release-notes/2026/other/2026-02-05-sensitive-data-classification-json)
- [Column Profiling (ScienceDirect)](https://www.sciencedirect.com/topics/computer-science/column-profiling)
- [Data Profiling (ScienceDirect)](https://www.sciencedirect.com/topics/computer-science/data-profiling)
- [Elastic Common Schema (ECS) Logging](https://www.elastic.co/docs/reference/ecs/logging/intro)
- [ECS Logging with Pino](https://www.elastic.co/docs/reference/ecs/logging/nodejs/pino)
- [GeoJSON (Wikipedia)](https://en.wikipedia.org/wiki/GeoJSON)
- [GeoJSON-LD](https://geojson.org/geojson-ld/)
- [JSON-LD](https://json-ld.org/)
- [JSON:API Specification](https://jsonapi.org/format/)
- [JSON:API Examples](https://jsonapi.org/examples/)
- [API Pagination Patterns (MuleSoft)](https://www.mulesoft.com/api/design/api-pagination-patterns)
- [The Art of JSON Design (InnoVirtuoso)](https://innovirtuoso.com/programming/the-art-of-json-design-principles-patterns-and-best-practices-for-scalable-apis-and-data-structures/)
- [GSoC 2026: JSON Schema Compatibility Checker](https://github.com/json-schema-org/community/issues/984)
