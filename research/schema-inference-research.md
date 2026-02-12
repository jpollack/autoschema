# JSON Schema Inference: Comprehensive Research

> Research compiled for the design of autoschema -- a new JSON schema inference tool.
> Last updated: 2026-02-11

---

## Table of Contents

1. [Existing Tools and Libraries](#1-existing-tools-and-libraries)
2. [JSON Schema Specification (Draft 2020-12)](#2-json-schema-specification-draft-2020-12)
3. [Hard Problems in Schema Inference](#3-hard-problems-in-schema-inference)
4. [Statistical Approaches to Schema Inference](#4-statistical-approaches-to-schema-inference)
5. [Format Detection](#5-format-detection)
6. [Academic Research](#6-academic-research)
7. [Design Considerations for a New Tool](#7-design-considerations-for-a-new-tool)

---

## 1. Existing Tools and Libraries

### 1.1 GenSON (Python)

**Repository:** https://github.com/wolverdude/GenSON
**Language:** Python
**Schema Output:** JSON Schema Draft 6+
**Status:** Effectively unmaintained (no new releases in 12+ months as of 2025)

#### Core Design Philosophy

GenSON operates under three governing rules:
1. Every object provided must validate against the generated schema
2. Any object valid under provided schemas must validate under the result
3. Generated schemas should be as restrictive as possible given rules 1 and 2

This means GenSON errs on the side of permissiveness -- it will never generate a schema that rejects valid input, but it may generate schemas that accept invalid input.

#### API

```python
from genson import SchemaBuilder

builder = SchemaBuilder()
builder.add_object({"name": "Alice", "age": 30})
builder.add_object({"name": "Bob", "age": 25, "email": "bob@example.com"})
schema = builder.to_schema()
```

Key methods:
- `add_object(obj)` -- incorporate a JSON object
- `add_schema(schema)` -- merge in an existing schema
- `to_schema()` -- export as Python dict
- `to_json()` -- export as JSON string

#### Supported Schema Keywords

- `$schema`
- `type`
- `items` (list validation only by default)
- `properties`
- `patternProperties` (only when seeded)
- `required`
- `anyOf`

#### Strengths

- Clean, Pythonic API
- Excellent schema merging -- originally built to describe common structure across many JSON objects
- Extensible via custom `SchemaStrategy` classes
- CLI tool (`genson`) for command-line use
- Deterministic output
- Handles `required` correctly across multiple samples

#### Limitations

- **No format detection** -- strings are always `{"type": "string"}`, never `{"type": "string", "format": "email"}`
- **No numeric constraints** -- no minimum, maximum, multipleOf, exclusiveMinimum, exclusiveMaximum
- **No string constraints** -- no minLength, maxLength, pattern
- **No enum detection** -- every string field stays as a free-form string type
- **No `$ref` support** -- cannot dereference or produce referenced schemas
- **No `const` detection** -- single-value fields not detected
- **Array handling is list-only by default** -- tuple validation requires seeding with a schema
- **No `oneOf` detection** -- uses `anyOf` for union types (which is less restrictive)
- **No `additionalProperties` management** -- never emits `additionalProperties: false`
- **No conditional schemas** -- no if/then/else or dependentSchemas
- **No nested `$ref` factoring** -- repeated sub-objects are not extracted into definitions

#### Rust Port: genson-rs

A Rust reimplementation (https://github.com/junyu-w/genson-rs) claims 25x-75x faster performance than the Python version. Same core algorithm, but much better throughput for large datasets.

---

### 1.2 genson-js (TypeScript/JavaScript)

**Repository:** https://github.com/aspecto-io/genson-js
**Language:** TypeScript
**Schema Output:** JSON Schema (Draft 7)
**Status:** Archived (October 2024)

#### API

```typescript
import { createSchema, mergeSchemas, createCompoundSchema } from 'genson-js';

const schema = createSchema({ userName: 'smith', age: 40 });
const merged = mergeSchemas([schema1, schema2]);
const compound = createCompoundSchema([obj1, obj2, obj3]);
```

Key functions:
- `createSchema()` -- generate schema from single object
- `mergeSchemas()` -- merge multiple schemas into a superset
- `createCompoundSchema()` -- generate schema from array of objects
- `extendSchema()` -- extend existing schema to match additional types
- `areSchemasEqual()` -- schema equality check
- `isSubset()` -- check if one schema is a subset of another

#### Strengths

- TypeScript native with type safety
- Schema comparison and subset utilities
- Compound schema generation in one call

#### Limitations

- Same fundamental limitations as Python GenSON (no format, no constraints, no enum)
- Now archived/unmaintained

---

### 1.3 json-schema-inferrer (Java)

**Repository:** https://github.com/saasquatch/json-schema-inferrer
**Language:** Java
**Schema Output:** JSON Schema Draft 04, 06, 07, 2019-09, 2020-12

#### API

```java
JsonSchemaInferrer inferrer = JsonSchemaInferrer.newBuilder()
    .setSpecVersion(SpecVersion.DRAFT_06)
    .addFormatInferrers(FormatInferrers.email(), FormatInferrers.ip())
    .setAdditionalPropertiesPolicy(AdditionalPropertiesPolicies.notAllowed())
    .setRequiredPolicy(RequiredPolicies.nonNullCommonFields())
    .addEnumExtractors(EnumExtractors.validEnum(Month.class))
    .build();

ObjectNode schema = inferrer.inferForSamples(listOfJsonNodes);
```

#### Strengths

- **Multi-draft support** -- supports all major JSON Schema drafts including 2020-12
- **Format inference** -- built-in email and IP detection via Commons Validator
- **Configurable policies** -- required fields, additionalProperties, enum extraction all configurable
- **Enum extraction** -- can extract enums from known Java enum types
- **Builder pattern** -- clean, composable configuration

#### Limitations

- Java-only (JVM dependency)
- Limited built-in format detection (email and IP only, no UUID/date/URI)
- Enum detection requires knowing the enum type upfront (not data-driven)
- No numeric or string constraint inference
- No conditional schema detection
- No pattern inference

---

### 1.4 quicktype

**Repository:** https://github.com/glideapps/quicktype
**Website:** https://quicktype.io
**Language:** TypeScript
**Primary Output:** Code types (TypeScript, Go, Rust, C#, etc.) -- also JSON Schema

#### Architecture

quicktype uses a multi-stage pipeline:

1. **Read Stage** -- converts JSON input to internal representation (IR)
2. **Simplify Stage** -- unifies similar types, detects map-like objects
3. **Output Stage** -- generates code or schema

#### Internal Type System (IR)

quicktype has a rich internal type system:
- `IRNoInformation`, `IRAnyType`
- `IRNull`, `IRInteger`, `IRDouble`, `IRBool`, `IRString`
- `IRArray`, `IRClass`, `IRMap`
- `IRUnion` -- key for heterogeneous data

#### Type Unification Rules

- Unifying type T with itself gives T
- Two classes A and B are considered "similar" if at least 3/4 of A's properties are also in B with the same type, and vice versa
- Similar classes are unified into a single class
- If a class has 20+ properties all of the same type, it becomes a Map

#### String Transformers

quicktype can detect "transformed string types" -- strings that represent dates, date-times, UUIDs, and other structured values. These get converted to native types in the target language (e.g., `Date` in TypeScript).

#### Strengths

- **Excellent type unification** -- sophisticated algorithm for merging similar types
- **Multi-language output** -- generates code for 20+ languages
- **Format detection** -- detects dates, UUIDs, and other string types
- **Map detection** -- heuristic for detecting dictionary-like objects
- **Web UI** -- interactive tool at quicktype.io

#### Limitations

- **Heuristic-heavy** -- the 3/4 similarity threshold and 20-property map threshold are arbitrary
- **No enum detection** -- strings are always strings
- **No numeric constraints** -- no min/max/multipleOf
- **No string constraints** -- no minLength/maxLength/pattern
- **Simplify stage doesn't run on Schema input** -- only applies to JSON data input
- **No additionalProperties control** beyond the map heuristic
- **JSON Schema output is secondary** -- the tool is primarily designed for code generation

---

### 1.5 jtd-infer (Rust)

**Repository:** https://github.com/jsontypedef/json-typedef-infer
**Language:** Rust
**Schema Output:** JSON Type Definition (RFC 8927), NOT JSON Schema

#### Key Design Decisions

jtd-infer is deliberately conservative:
- By default, never outputs `enum`, `values`, or `discriminator` schemas
- Requires explicit "hints" via CLI flags to detect these patterns
- This makes output predictable and reliable

#### Hint Flags

- `--enum-hint` -- designate string fields as enums (accepts JSON Pointers)
- `--values-hint` -- convert objects from struct to dictionary schema
- `--discriminator-hint` -- identify discriminator property for tagged unions
- `--default-number-type` -- override numeric type inference (e.g., `float64`, `int32`)

#### Number Type Handling

By default, infers the most specific numeric type (e.g., `uint8` for `12`). Can be overridden with `--default-number-type`. Falls back to `float64` for decimals or out-of-range values.

#### Strengths

- **Predictable output** -- conservative defaults mean no surprises
- **Explicit control** via hint flags
- **Fast** -- written in Rust
- **Streaming input** -- reads from stdin or files
- **Good optional property detection** -- correctly marks properties absent from some samples

#### Limitations

- **Not JSON Schema** -- outputs JTD (RFC 8927), a different schema language
- **No format detection** -- strings are just strings
- **No automatic enum/union/discriminator detection** -- requires manual hints
- **No constraint inference** -- no min/max/pattern
- **Not actively maintained** as a major project

---

### 1.6 @jsonhero/schema-infer (TypeScript)

**Repository:** https://github.com/triggerdotdev/schema-infer
**Language:** TypeScript
**Schema Output:** JSON Schema Draft 2020-12

#### Key Features

This library, which powers jsonhero.io, is the most feature-rich of the inference-from-data tools:

```typescript
import { inferSchema } from "@jsonhero/schema-infer";

let inference = inferSchema({ name: "Eric", email: "eric@example.com" });
inference = inferSchema({ name: "James", age: 87 }, inference);
const schema = inference.toJSONSchema();
```

#### Format Detection

Uses `json-infer-types` library internally. Detects:
- ISO 8601 dates and timestamps
- URIs and URLs
- Email addresses
- Hostnames
- IPv4 and IPv6 addresses
- UUIDs

#### Required vs. Optional Properties

Correctly handles required/optional based on multiple samples:
- Properties present in ALL samples are `required`
- Properties missing from any sample are optional

#### Union Types

Uses `anyOf` for conflicting types:
```json
{ "anyOf": [{ "type": "integer" }, { "type": "string" }] }
```

#### Session Persistence

Supports snapshotting and restoring inference state:
```typescript
let snapshot = inference.toSnapshot();
// Save to disk, restore later
inference = inferSchema(newData, restoreSnapshot(loaded));
```

#### Strengths

- **Best format detection** among existing tools
- **2020-12 output** -- latest JSON Schema draft
- **Session persistence** -- can resume inference across sessions
- **Nullable handling** -- properly handles null values
- **Multi-sample required detection** -- correct required/optional inference

#### Limitations

- **No enum detection** -- all strings remain free-form
- **No numeric constraints** -- no min/max/multipleOf
- **No string constraints** -- no minLength/maxLength/pattern
- **No oneOf** -- uses anyOf for all unions (less precise)
- **No discriminator detection** -- no tagged union support
- **No additionalProperties** management
- **No pattern detection** in strings
- **No const detection**
- **No array tuple detection** -- always uses list validation

---

### 1.7 schema-analyzer (JavaScript/npm)

**Repository:** https://github.com/justsml/schema-analyzer
**Language:** JavaScript
**Output:** Statistical analysis (not JSON Schema directly)

#### Unique Approach: Statistical/Heuristic Analysis

Unlike other tools that output a schema, schema-analyzer outputs statistical profiles of data:

#### Type Detection (14 types)

- **Identifiers:** ID, ObjectId, UUID/GUID
- **Temporal:** Date, Timestamp
- **Numeric:** Number (integer), Float (with scale/precision), Currency (62 symbols)
- **Logical/Text:** Boolean (including string booleans), Email, String
- **Complex:** Array (with length stats), Object
- **Null/Unknown**

#### Statistical Metrics (AggregateSummary)

For each field:
- Min, max, mean values
- Percentiles: p25, p33, p50, p66, p75, p99
- Count and rank (internal priority weighting)

#### Enum Detection Heuristic

The most interesting feature -- data-driven enum detection:
- Unique values must not exceed **20** total OR **5% of total records**
- Uses percentile analysis at 30th, 60th, and 90th percentiles for outlier detection
- Minimum recommended sample: 100 rows; 1000+ preferred

#### Strengths

- **Statistical approach** -- provides distributional insights, not just types
- **Data-driven enum detection** -- cardinality-based heuristic
- **Rich type detection** -- 14 distinct types including Currency, ObjectId, UUID
- **Percentile analysis** for outlier detection

#### Limitations

- **Does not output JSON Schema** -- outputs analysis objects
- **Nested data handling incomplete**
- **Requires 100+ rows** minimum for reliable results
- **Overlapping type detection** -- same value can match multiple types

---

### 1.8 mongodb-schema (JavaScript)

**Repository:** https://github.com/mongodb-js/mongodb-schema
**Language:** JavaScript
**Output:** Probabilistic schema descriptions

#### Key Features

- Accepts MongoDB cursors, streams, or arrays of documents
- **Streaming processing** -- handles large collections without loading all data into memory
- **Probabilistic output** -- each field includes probability metrics (e.g., probability: 1.0 means field appears in all documents)
- **Semantic type detection** -- extensible type identification (e.g., GeoJSON detection)
- **Configurable sampling** -- defaults to 100 random documents
- **Structure-only mode** (`--no-values` / `storeValues: false`) for analyzing shape without values

#### Strengths

- Streaming/memory-efficient for large collections
- Probabilistic metrics useful for required/optional decisions
- Semantic type system is extensible

#### Limitations

- MongoDB-specific (designed for MongoDB collections)
- Does not output standard JSON Schema
- Limited format detection beyond MongoDB types

---

### 1.9 Comparison Matrix

| Feature | GenSON | genson-js | json-schema-inferrer | quicktype | jtd-infer | schema-infer | schema-analyzer |
|---------|--------|-----------|---------------------|-----------|-----------|--------------|-----------------|
| **Language** | Python | TypeScript | Java | TypeScript | Rust | TypeScript | JavaScript |
| **Output Format** | JSON Schema 6+ | JSON Schema 7 | JSON Schema 4-2020-12 | Multi-lang + Schema | JTD (RFC 8927) | JSON Schema 2020-12 | Statistical |
| **Multi-sample** | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| **Required detection** | Yes | Yes | Yes | Yes | Yes | Yes | No |
| **Format detection** | No | No | Email, IP | Dates, UUID | No | Dates, email, URI, UUID, IP, hostname | UUID, Date, Email, Currency |
| **Enum detection** | No | No | Manual only | No | Manual hint | No | Yes (heuristic) |
| **Numeric constraints** | No | No | No | No | No | No | Min/max/mean/percentiles |
| **String constraints** | No | No | No | No | No | No | No |
| **Union types** | anyOf | anyOf | anyOf | IRUnion | No | anyOf | N/A |
| **Tuple arrays** | Seed only | No | No | No | No | No | No |
| **additionalProperties** | No | No | Configurable | No | N/A | No | N/A |
| **Discriminator detection** | No | No | No | No | Manual hint | No | No |
| **Streaming support** | No | No | No | No | stdin | Snapshot/restore | No |
| **const detection** | No | No | No | No | No | No | No |
| **Pattern inference** | No | No | No | No | No | No | No |

### Key Gap Analysis

**No existing tool does ALL of the following:**
1. Detects string formats (dates, emails, UUIDs, etc.)
2. Infers numeric constraints (min, max, multipleOf)
3. Infers string constraints (minLength, maxLength, pattern)
4. Detects enums from data distribution
5. Detects `const` values (single-value fields)
6. Distinguishes `oneOf` from `anyOf`
7. Detects tuple-style arrays vs. list-style arrays
8. Detects discriminator/tagged union patterns
9. Manages `additionalProperties`
10. Supports conditional schemas (if/then/else)
11. Outputs JSON Schema 2020-12

This represents the opportunity space for a new tool.

---

## 2. JSON Schema Specification (Draft 2020-12)

### 2.1 Key Changes from Draft 2019-09

- **`prefixItems` replaces array form of `items`** -- clearer tuple vs. list semantics
- **`items` now only means "additional items"** when used alongside `prefixItems`
- **`$dynamicRef` and `$dynamicAnchor`** replace `$recursiveRef`/`$recursiveAnchor`
- **Format vocabulary split** into `format-annotation` and `format-assertion`
- **Regular expressions** now expected to support Unicode

### 2.2 Type System

JSON Schema supports seven primitive types:
- `string`
- `number` (any numeric value including decimals)
- `integer` (whole numbers only)
- `boolean`
- `object`
- `array`
- `null`

Types can be combined: `"type": ["string", "null"]` for nullable strings.

### 2.3 String Validation Keywords

| Keyword | Description | Inference Relevance |
|---------|-------------|-------------------|
| `minLength` | Minimum string length (inclusive) | Can be derived from min observed length |
| `maxLength` | Maximum string length (inclusive) | Can be derived from max observed length |
| `pattern` | Regex the string must match | Hard to infer; possible for structured strings |
| `format` | Semantic format annotation | Detectable via regex/validation |
| `contentMediaType` | MIME type of string content | Possibly detectable |
| `contentEncoding` | Encoding (base64, etc.) | Possibly detectable |

### 2.4 Numeric Validation Keywords

| Keyword | Description | Inference Relevance |
|---------|-------------|-------------------|
| `minimum` | Inclusive lower bound | Derived from min observed value |
| `maximum` | Inclusive upper bound | Derived from max observed value |
| `exclusiveMinimum` | Exclusive lower bound | Tricky to distinguish from inclusive |
| `exclusiveMaximum` | Exclusive upper bound | Tricky to distinguish from inclusive |
| `multipleOf` | Value must be divisible by this | Detectable via GCD of all values |

**Integer vs. Number Detection:**
- If all values are whole numbers: `"type": "integer"`
- If any value has a decimal: `"type": "number"`
- Important edge case: `1.0` in JSON is still a number, not an integer

**multipleOf Inference Strategy:**
- Compute GCD of all observed values
- For decimals, consider the minimal precision (e.g., all values have 2 decimal places -> multipleOf: 0.01)
- Be cautious: small sample sizes may suggest false patterns

### 2.5 Object Validation Keywords

| Keyword | Description | Inference Relevance |
|---------|-------------|-------------------|
| `properties` | Schema for known properties | Core inference output |
| `patternProperties` | Regex-matched property schemas | Detect when keys follow patterns |
| `additionalProperties` | Schema for unlisted properties | Set to false when properties are known |
| `unevaluatedProperties` | Like additionalProperties but subschema-aware | Advanced composition use |
| `required` | List of required properties | Properties present in ALL samples |
| `minProperties` | Minimum property count | Derivable from observed data |
| `maxProperties` | Maximum property count | Derivable from observed data |
| `propertyNames` | Schema for property name validation | Detectable if keys follow patterns |
| `dependentRequired` | If property A present, require B | Detectable via co-occurrence analysis |
| `dependentSchemas` | If property A present, apply subschema | Advanced; hard to infer |

### 2.6 Array Validation Keywords

| Keyword | Description | Inference Relevance |
|---------|-------------|-------------------|
| `items` | Schema for all array items (list validation) | Standard array type inference |
| `prefixItems` | Schemas for positional items (tuple) | Detect fixed-structure arrays |
| `contains` | At least one item must match | Hard to infer |
| `minItems` | Minimum array length | Derivable from observed lengths |
| `maxItems` | Maximum array length | Derivable from observed lengths |
| `uniqueItems` | All items must be unique | Testable on observed data |
| `unevaluatedItems` | Items not covered by prefixItems | Advanced composition use |

**List vs. Tuple Detection (2020-12):**
```json
// List validation -- all items same type
{ "type": "array", "items": { "type": "string" } }

// Tuple validation -- positional types
{
  "type": "array",
  "prefixItems": [
    { "type": "string" },
    { "type": "integer" },
    { "type": "boolean" }
  ],
  "items": false
}
```

### 2.7 Composition Keywords

| Keyword | Semantics | Use Case |
|---------|-----------|----------|
| `allOf` | Must match ALL schemas | Inheritance, refinement |
| `anyOf` | Must match at least ONE | Union types (loose) |
| `oneOf` | Must match EXACTLY ONE | Union types (strict, discriminated) |
| `not` | Must NOT match | Exclusion |

**anyOf vs. oneOf:**
- `anyOf`: an instance can match multiple subschemas simultaneously
- `oneOf`: an instance must match exactly one subschema
- `oneOf` is more precise and useful for discriminated unions
- `anyOf` is safer for inference when you can't guarantee mutual exclusivity

### 2.8 Conditional Keywords

| Keyword | Description |
|---------|-------------|
| `if` | Condition schema |
| `then` | Applied when `if` validates |
| `else` | Applied when `if` does not validate |
| `dependentRequired` | If property present, other properties required |
| `dependentSchemas` | If property present, apply additional schema |

```json
{
  "if": { "properties": { "type": { "const": "Point" } } },
  "then": { "properties": { "coordinates": { "type": "array", "items": { "type": "number" } } } },
  "else": { }
}
```

### 2.9 Constant and Enumeration Keywords

| Keyword | Description | Inference Strategy |
|---------|-------------|-------------------|
| `const` | Exactly one allowed value | Field with only 1 distinct value across all samples |
| `enum` | List of allowed values | Field with low cardinality relative to sample size |

### 2.10 Format Vocabulary (Complete List)

**Dates and Times (RFC 3339 / ISO 8601):**
- `date-time` -- e.g., `"2024-01-20T10:30:00Z"`
- `date` -- e.g., `"2024-01-20"`
- `time` -- e.g., `"10:30:00Z"`
- `duration` -- e.g., `"P3Y6M4DT12H30M5S"`

**Email (RFC 5321/6531):**
- `email` -- e.g., `"user@example.com"`
- `idn-email` -- internationalized email

**Hostnames (RFC 1123/5890):**
- `hostname` -- e.g., `"example.com"`
- `idn-hostname` -- internationalized hostname

**IP Addresses (RFC 2673/4291):**
- `ipv4` -- e.g., `"192.168.1.1"`
- `ipv6` -- e.g., `"2001:db8::1"`

**Resource Identifiers (RFC 3986/3987):**
- `uri` -- e.g., `"https://example.com/path"`
- `uri-reference` -- URI with optional fragment
- `iri` -- internationalized URI
- `iri-reference` -- internationalized URI reference

**Other:**
- `uuid` -- e.g., `"550e8400-e29b-41d4-a716-446655440000"`
- `uri-template` -- RFC 6570 template syntax
- `json-pointer` -- e.g., `"/foo/bar/0"`
- `relative-json-pointer` -- e.g., `"0/foo"`
- `regex` -- valid regular expression

**Important:** By default in 2020-12, `format` is an annotation, not an assertion. For validation, the `format-assertion` vocabulary must be enabled.

---

## 3. Hard Problems in Schema Inference

### 3.1 Enum Detection: Fixed Enum vs. Free-Form String

**The Problem:** Given a field that contains string values, how do you decide if it's a constrained set of values (enum) or an open-ended string?

**Approaches:**

1. **Cardinality threshold** (schema-analyzer approach):
   - If unique values <= 20 AND unique values <= 5% of total samples, treat as enum
   - Example: 1000 samples, 8 unique values -> likely enum
   - Example: 1000 samples, 200 unique values -> likely free-form

2. **Ratio-based heuristic:**
   - `cardinality / sample_count` ratio
   - Low ratio (< 0.05) suggests enum
   - High ratio (> 0.5) suggests free-form
   - Middle range is ambiguous -- may need human input

3. **Value distribution analysis:**
   - Uniform distribution among a small set -> enum
   - Long-tail distribution -> maybe not enum (could be popularity-based)
   - Consider: do new samples introduce new values? (diminishing returns = enum)

4. **Semantic analysis:**
   - Known enum patterns: status codes, country codes, HTTP methods, days of week
   - Naming conventions: fields named "status", "type", "category", "role" are likely enums

**Complications:**
- Small datasets make cardinality unreliable (10 samples with 3 unique values -- enum or just small sample?)
- Growing enums (e.g., product categories) may look free-form at scale
- Mixed strategies: a "status" field might be well-modeled as an enum even with 50 values

**Recommended Strategy:**
- Use cardinality ratio as primary signal
- Apply minimum sample threshold (e.g., 100+ samples)
- Consider value repetition rate (if most values appear multiple times, likely enum)
- Provide confidence scores rather than binary decisions
- Allow user overrides/hints

### 3.2 Detecting Union Types (oneOf)

**The Problem:** When a field has values of different types across samples, is it a union type, or is the data dirty?

**Scenarios:**
- `{"value": 42}` and `{"value": "forty-two"}` -- union of int and string?
- `{"data": {"name": "Alice"}}` and `{"data": [1, 2, 3]}` -- union of object and array?
- `{"amount": 100}` and `{"amount": null}` -- nullable integer?

**Approaches:**

1. **Type frequency analysis:**
   - If 99.9% of values are integers and 0.1% are strings, likely data quality issue
   - If 60% are type A and 40% are type B, likely a genuine union

2. **quicktype's approach:**
   - Creates `IRUnion` for heterogeneous values
   - Considers classes "similar" if 3/4 of properties overlap
   - Unifies similar classes into single class

3. **Jxplain's entropy-based approach (SIGMOD 2021):**
   - Calculate datatype entropy for each key's values
   - Calculate key entropy (entropy of the number of sub-keys)
   - High datatype entropy suggests union type
   - Zero datatype entropy with high key entropy suggests collection/map

**oneOf vs. anyOf Decision:**
- If the types are mutually exclusive (can never both be true), use `oneOf`
- If there's a clear discriminator property, use `oneOf` with discriminator
- When in doubt, `anyOf` is always safe

**Recommended Strategy:**
- Track type distribution per field
- If a field has values of type A and null: use `"type": ["A", "null"]` (nullable)
- If a field has values of types A and B (both non-null, non-object): use `anyOf`
- If a field has objects with different structures: check for discriminator property
- If discriminator found, use `oneOf` with discriminator pattern
- Report distribution percentages alongside the schema for user review

### 3.3 Nullable Fields

**The Problem:** How should null values be represented in the schema?

**Options in JSON Schema 2020-12:**

```json
// Option 1: Type array (preferred in 2020-12)
{ "type": ["string", "null"] }

// Option 2: anyOf
{ "anyOf": [{ "type": "string" }, { "type": "null" }] }

// Option 3: oneOf (inappropriate -- string and null are always mutually exclusive)
{ "oneOf": [{ "type": "string" }, { "type": "null" }] }
```

**Best Practice for 2020-12:**
- Use type array `["string", "null"]` for simple nullable primitives
- Use `anyOf` when the non-null type has additional constraints:
  ```json
  { "anyOf": [
    { "type": "string", "format": "email" },
    { "type": "null" }
  ]}
  ```

**Detection Strategy:**
- If null appears for a field in ANY sample, mark as nullable
- Track null rate for informational purposes
- Distinguish between "field absent" (optional) and "field present but null" (nullable)
- A field can be both optional AND nullable

### 3.4 Required vs. Optional Properties

**The Problem:** Across N samples, how do you determine which properties are required?

**Simple Rule:** A property is required if it appears in 100% of samples where the parent object exists.

**Complications:**
- Small sample sizes: 5 samples is too few to be confident
- Near-miss: property appears in 99.5% of 1000 samples -- required with occasional data errors?
- Evolving schemas: older records may lack newer fields
- Nested objects: required in the context of their parent, not globally

**Approaches:**

1. **Strict (GenSON, schema-infer approach):** Property must appear in ALL samples to be required
2. **Threshold-based:** Property is required if presence rate > some threshold (e.g., 95%)
3. **Statistical:** Use confidence intervals based on sample size

**Recommended Strategy:**
- Default to strict (100%) for safety
- Offer configurable threshold
- Report presence rates per property for user review
- Flag "near-required" properties (e.g., 99%+ presence) for user attention

### 3.5 Deeply Nested Objects

**The Problem:** JSON can be arbitrarily nested. How do you handle deep structures?

**Challenges:**
- Performance: each level of nesting multiplies analysis work
- Schema size: deeply nested schemas become hard to read
- Reuse: the same sub-structure may appear at multiple paths
- Recursion: self-referencing structures (tree nodes, linked lists)

**Strategies:**

1. **Recursive descent:** Process each level independently, same algorithm at each depth
2. **$ref extraction:** Detect repeated sub-structures and extract into `$defs`
3. **Depth limiting:** Allow user to set maximum inference depth
4. **Structural fingerprinting:** Hash the "shape" of objects to detect duplicates

**$ref Extraction Heuristic:**
- Compute a structural fingerprint for each object (set of property names + types)
- If the same fingerprint appears at multiple paths, extract into `$defs`
- Name the definition based on the property name or path

### 3.6 String Pattern Detection

**The Problem:** How do you detect that strings follow a specific format or pattern?

**Approaches:**

1. **Known format matching** (highest priority):
   - Try parsing as date-time, date, email, URI, UUID, IPv4, IPv6, etc.
   - If all values match a known format, annotate with `format`

2. **Regex pattern inference** (hard):
   - Find common prefixes/suffixes
   - Detect character classes (all digits, all alphanumeric, mixed)
   - Detect fixed-length strings
   - Detect delimiter patterns (dashes in UUIDs, dots in IPs)

3. **Structural pattern analysis:**
   - Analyze character frequency at each position
   - Build a character-class template (e.g., `[A-Z]{3}-[0-9]{4}`)
   - This is essentially regex inference, which is computationally expensive

**Practical Priority Order for Format Detection:**
1. UUID (very reliable regex)
2. Email (reliable regex)
3. IPv4 (reliable regex)
4. IPv6 (moderately reliable regex)
5. Date-time / Date / Time (reliable regex + parse validation)
6. URI / URL (moderately reliable regex)
7. Duration (ISO 8601 duration pattern)
8. Hostname (moderately reliable)

### 3.7 Arrays: Mixed Types vs. Homogeneous

**The Problem:** Given an array `[1, "hello", true]`, is this a heterogeneous list or a tuple?

**Decision Framework:**

| Condition | Inference |
|-----------|-----------|
| All items same type | Homogeneous list: `{ "items": { "type": "T" } }` |
| Consistent positional types across samples | Tuple: `{ "prefixItems": [...] }` |
| Random mix of types | Heterogeneous list: `{ "items": { "anyOf": [...] } }` |
| Different lengths, consistent prefix | Tuple with optional trailing items |

### 3.8 Tuple Detection

**The Problem:** When should an array be described as a tuple (positional types) vs. a list?

**Heuristic Signals for Tuple:**
- Fixed length across all samples
- Different types at different positions
- Small length (typically 2-5 elements)
- Positional semantics (e.g., `[latitude, longitude]`, `[x, y, z]`)

**Heuristic Signals for List:**
- Variable length across samples
- Homogeneous element types
- Large number of elements
- Semantically a collection

**Jxplain's Entropy-Based Approach:**
- Calculate datatype entropy: if 0 (all same type), it's collection-like
- Calculate key entropy: if > 1, it's collection-like
- Otherwise, it's tuple-like

**Recommended Strategy:**
1. Check if length is fixed across all samples
2. Check if types at each position are consistent
3. If fixed length AND heterogeneous positional types: tuple
4. If variable length OR homogeneous: list
5. Configurable: allow user to force list or tuple semantics

### 3.9 Large Dataset Efficiency

**The Problem:** Schema inference must work on datasets with millions of records.

**Strategies:**

1. **Streaming/incremental processing:**
   - Process records one at a time, maintaining running state
   - Never load entire dataset into memory
   - schema-infer's snapshot/restore pattern enables this

2. **Sampling:**
   - Random sampling of N records (e.g., 10,000)
   - Stratified sampling for heterogeneous datasets
   - Confidence intervals based on sample size

3. **Parallel processing:**
   - Parametric schema inference (Baazizi et al.) implemented on Spark
   - Divide dataset into chunks, infer independently, merge results
   - Schema merging must be associative and commutative

4. **Approximate data structures:**
   - HyperLogLog for cardinality estimation
   - Count-Min Sketch for frequency estimation
   - T-Digest or Q-Digest for approximate percentiles
   - Bloom filters for "have I seen this value before?"

5. **Early termination:**
   - Stop analyzing a field once schema stabilizes (no new types seen for N records)
   - Diminishing returns: if 10,000 records all match, 10,001st probably will too

**Memory-Efficient State:**
Instead of storing all values, maintain:
- Type counts per field
- Min/max/sum for numeric fields
- Min/max length for string fields
- Cardinality sketch (HyperLogLog)
- Small value set (keep first N unique values; switch to sketch if >N)
- Null count
- Presence count

---

## 4. Statistical Approaches to Schema Inference

### 4.1 Data Profiling Fundamentals

Data profiling examines dataset "vitals" through statistical analysis:

- **Data types** -- type distribution per field
- **Field lengths** -- min, max, mean, distribution
- **Cardinality** -- number of distinct values
- **Uniqueness** -- is every value unique? (potential ID/key)
- **Value sets** -- the actual distinct values (for low-cardinality fields)
- **Format patterns** -- structural patterns in string values
- **Cross-field relationships** -- correlations between fields
- **Null/absence rates** -- how often a field is null or missing

### 4.2 Key Statistical Metrics for Schema Inference

#### Per-Field Metrics

| Metric | Derivable Schema Keyword | Strategy |
|--------|------------------------|----------|
| Type distribution | `type`, `anyOf` | Count occurrences of each JSON type |
| Null rate | `"type": ["T", "null"]` | null_count / total_count |
| Presence rate | `required` | present_count / parent_count |
| Cardinality | `enum` vs. free-form | Count distinct values |
| Uniqueness ratio | (informational) | cardinality / total_count |
| Min value | `minimum` | Track running minimum |
| Max value | `maximum` | Track running maximum |
| Min length | `minLength` | Track min string length |
| Max length | `maxLength` | Track max string length |
| All integers? | `integer` vs. `number` | Track if any decimal values seen |
| GCD of values | `multipleOf` | Running GCD computation |
| All unique? | `uniqueItems` (arrays) | Bloom filter or exact set |
| Fixed length? (arrays) | `minItems`=`maxItems` or tuple | Track min/max array lengths |

#### Distribution-Based Insights

| Distribution Pattern | Inference |
|---------------------|-----------|
| Uniform over small set | Likely enum |
| Zipf/power law over small set | Likely enum with popularity skew |
| Uniform over large range | Free-form numeric |
| Normal distribution | Free-form numeric with soft bounds |
| Bimodal distribution | Possible union type or categorical |
| Heavy null rate (>50%) | Optional field, possibly deprecated |
| Zero null rate | Likely required |
| Cardinality = 1 | `const` |
| Cardinality = sample_count | Unique identifier |

### 4.3 Confidence and Sample Size

The reliability of statistical inference depends on sample size:

| Sample Size | Reliable Inferences |
|-------------|-------------------|
| 1-10 | Types only; everything else unreliable |
| 10-100 | Types, basic required/optional |
| 100-1,000 | Types, required/optional, format detection, basic enum |
| 1,000-10,000 | All of above + numeric constraints, enum detection, cardinality |
| 10,000+ | High confidence on all metrics |

**Rule of Thumb:** You need at least 20x the cardinality of a field to confidently identify it as an enum. (If a field has 10 unique values, you need 200+ samples.)

### 4.4 Enum Detection Decision Tree

```
Is cardinality == 1?
  YES -> const
  NO -> continue

Is cardinality == sample_count (all unique)?
  YES -> free-form (likely identifier)
  NO -> continue

Is cardinality / sample_count < 0.05?
  YES -> likely enum (if sample_count >= 100)
  NO -> continue

Is cardinality <= 20 AND sample_count >= 100?
  YES -> likely enum
  NO -> continue

Are all values from a known set (HTTP methods, countries, etc.)?
  YES -> enum with known vocabulary
  NO -> free-form string
```

### 4.5 multipleOf Detection

Computing `multipleOf` from data:

1. Collect all numeric values for a field
2. For integers: compute GCD of all values
   - If GCD > 1, suggest `multipleOf: GCD`
   - Example: values [10, 20, 30, 40] -> multipleOf: 10
3. For decimals: determine maximum decimal places
   - If all values have <= 2 decimal places, suggest `multipleOf: 0.01`
   - If all values are multiples of 0.25, suggest `multipleOf: 0.25`
4. Verify with confidence: need enough samples to trust the pattern

### 4.6 uniqueItems Detection

For arrays:
1. Track whether all observed arrays have unique items
2. If true across all samples AND arrays are non-trivial (length > 1), suggest `uniqueItems: true`
3. Caveat: requires checking all items within each array, which is O(n*m) where n=samples, m=avg array length

### 4.7 Cross-Field Analysis

Advanced statistical analysis can detect relationships between fields:

- **Co-occurrence:** If field A is present, field B is always present -> `dependentRequired`
- **Conditional types:** If field A = "X", field B is always a number; if A = "Y", B is always a string -> `if/then/else`
- **Mutual exclusion:** Fields A and B never appear together -> possible oneOf/discriminator
- **Correlation:** Numeric fields that are correlated (e.g., age and birth_year)

---

## 5. Format Detection

### 5.1 Detection Priority and Regex Patterns

Formats are listed in order of detection reliability and specificity:

#### UUID (Highest Reliability)

```regex
^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$
```

- Format: `"uuid"`
- False positive rate: Extremely low
- Variant-aware: `[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[1-5][0-9a-fA-F]{3}-[89abAB][0-9a-fA-F]{3}-[0-9a-fA-F]{12}` for stricter v1-v5 matching

#### Email

```regex
^[a-zA-Z0-9._%+\-]+@[a-zA-Z0-9.\-]+\.[a-zA-Z]{2,}$
```

- Format: `"email"`
- False positive rate: Very low
- Note: Full RFC 5322 compliance is much more complex, but this covers 99%+ of real-world emails

#### IPv4

```regex
^((25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)\.){3}(25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)$
```

- Format: `"ipv4"`
- False positive rate: Low (but version numbers like "1.2.3.4" can match)

#### IPv6

```regex
^([0-9a-fA-F]{1,4}:){7}[0-9a-fA-F]{1,4}$
```

- Format: `"ipv6"`
- Note: Simplified pattern; full IPv6 with :: compression is more complex
- Full pattern should handle compressed forms, mapped IPv4, etc.

#### Date-Time (ISO 8601)

```regex
^\d{4}-\d{2}-\d{2}[T ]\d{2}:\d{2}:\d{2}(\.\d+)?(Z|[+-]\d{2}:\d{2})?$
```

- Format: `"date-time"`
- Should also validate with actual date parsing (regex alone can't catch Feb 30)
- Common variants: with/without timezone, with/without milliseconds

#### Date (ISO 8601)

```regex
^\d{4}-\d{2}-\d{2}$
```

- Format: `"date"`
- False positive rate: Moderate (could match other dash-separated numbers)
- Validate: month 01-12, day 01-31

#### Time (ISO 8601)

```regex
^\d{2}:\d{2}:\d{2}(\.\d+)?(Z|[+-]\d{2}:\d{2})?$
```

- Format: `"time"`
- Validate: hours 00-23, minutes 00-59, seconds 00-59

#### URI / URL

```regex
^https?://[^\s/$.?#].[^\s]*$
```

- Format: `"uri"`
- More permissive pattern for general URIs:
  ```regex
  ^[a-zA-Z][a-zA-Z0-9+\-.]*://[^\s]+$
  ```
- False positive rate: Low for http/https; moderate for general URI schemes

#### Duration (ISO 8601)

```regex
^P(\d+Y)?(\d+M)?(\d+D)?(T(\d+H)?(\d+M)?(\d+(\.\d+)?S)?)?$
```

- Format: `"duration"`
- Example: `"P3Y6M4DT12H30M5S"` (3 years, 6 months, 4 days, 12 hours, 30 minutes, 5 seconds)

#### Hostname

```regex
^([a-zA-Z0-9]([a-zA-Z0-9\-]{0,61}[a-zA-Z0-9])?\.)+[a-zA-Z]{2,}$
```

- Format: `"hostname"`
- False positive rate: Moderate (many strings can look like hostnames)
- Should be checked AFTER email (email contains hostname)

#### JSON Pointer

```regex
^(/([^/~]|~[01])*)*$
```

- Format: `"json-pointer"`
- Example: `"/foo/bar/0"`

### 5.2 Format Detection Strategy

**Order of operations matters** -- check more specific formats first:

1. UUID (very specific pattern)
2. Email (contains @, specific structure)
3. IPv4 (dotted quad numbers)
4. IPv6 (colon-separated hex)
5. Date-time (ISO 8601 with T separator)
6. Date (ISO 8601 date only)
7. Time (ISO 8601 time only)
8. Duration (ISO 8601 P-prefix)
9. URI/URL (scheme://)
10. JSON Pointer (starts with /)
11. Hostname (last resort for domain-like strings)

**Consensus requirement:** A format should be assigned only if ALL non-null values match the pattern. If even one value doesn't match, the field should not be annotated with that format.

**Threshold option:** Alternatively, allow a configurable threshold (e.g., 95% match) for noisy data, reporting the match rate.

### 5.3 Additional Detectable Patterns (Beyond JSON Schema Formats)

These patterns are not part of the JSON Schema format vocabulary but can be detected and annotated via `pattern` or custom annotations:

| Pattern | Regex | Notes |
|---------|-------|-------|
| US Phone | `^\+?1?[\-\s.]?\(?\d{3}\)?[\-\s.]?\d{3}[\-\s.]?\d{4}$` | Many formats |
| US ZIP Code | `^\d{5}(-\d{4})?$` | 5 or 9 digits |
| US SSN | `^\d{3}-\d{2}-\d{4}$` | Sensitive data |
| Credit Card | `^\d{4}[\s-]?\d{4}[\s-]?\d{4}[\s-]?\d{4}$` | Luhn check recommended |
| Hex Color | `^#[0-9a-fA-F]{6}$` | CSS colors |
| Semantic Version | `^\d+\.\d+\.\d+(-[a-zA-Z0-9.]+)?$` | SemVer |
| ISO Country (2-letter) | `^[A-Z]{2}$` | With known country code validation |
| ISO Country (3-letter) | `^[A-Z]{3}$` | With known country code validation |
| ISO Currency | `^[A-Z]{3}$` | With known currency code validation |
| Base64 | `^[A-Za-z0-9+/]+=*$` | Variable length |
| MongoDB ObjectId | `^[0-9a-fA-F]{24}$` | 24 hex characters |
| Slug | `^[a-z0-9]+(-[a-z0-9]+)*$` | URL-friendly strings |

---

## 6. Academic Research

### 6.1 Parametric Schema Inference for Massive JSON Datasets (Baazizi et al., VLDB Journal 2019)

**Key Contributions:**
- Defines a JSON type language that balances simplicity and expressiveness
- Presents a **parametric** inference algorithm where analysts can control precision vs. conciseness
- Implements on **Apache Spark** for parallelization
- Handles irregularities in real-world JSON data

**Algorithm Properties:**
- Schema inference is associative and commutative (enables parallel reduce)
- Parametric: a single parameter controls how aggressively types are merged
- Scales to massive datasets (millions of documents)

**Relevance:** Demonstrates that schema inference can be parallelized via MapReduce-style computation if the merge operation is properly designed.

### 6.2 Reducing Ambiguity in JSON Schema Discovery -- Jxplain (Spoth et al., SIGMOD 2021)

**Key Contributions:**
- Identifies that ambiguity in the schema design space forces simplifying assumptions
- Proposes entropy-based heuristics to make better decisions

**Entropy-Based Heuristics:**
- **Datatype entropy:** Entropy of a key's value datatypes
  - Entropy = 0 means all values are the same type -> collection-like
  - High entropy means diverse types -> union or polymorphic
- **Key entropy:** Entropy of the number of sub-keys under a key
  - Entropy > 1 means variable structure -> collection-like (map/dict)
  - Low entropy means consistent structure -> tuple-like or fixed object

**Decision Rule:**
- A key is "collection-like" if: datatype entropy = 0 OR key entropy > 1
- Otherwise: "tuple-like" (fixed object)

**Relevance:** Provides principled, entropy-based heuristics for the tuple-vs-list and object-vs-map decisions.

### 6.3 Extracting JSON Schemas with Tagged Unions (Klessinger et al., 2022/2023)

**Key Contributions:**
- First proposal for automatic discovery of tagged unions in JSON data
- Formalizes tagged unions as unary constant conditional functional dependencies (ucCFDs)
- Encodes discoveries as JSON Schema `if-then-else` constructs

**Algorithm (4 stages):**
1. **Relational Encoding:** Convert JSON objects reachable by same path into relational tuples
2. **Dependency Discovery:** Find patterns like `[type="Point"] -> [coordinates has schema X]`
3. **Candidate Pruning:** Filter dependencies without sufficient data support
4. **Schema Composition:** Overlay if-then-else constructs on base schemas

**Pattern Detected:**
```json
{
  "if": { "properties": { "type": { "const": "Point" } } },
  "then": { "properties": { "coordinates": { ... point schema ... } } }
}
```

**Tested on:** GeoJSON and TopoJSON datasets with configurable detection threshold.

**Relevance:** The only work that addresses automatic detection of discriminated unions / tagged unions. Their approach of looking for conditional functional dependencies is directly applicable.

### 6.4 ReCG: Bottom-Up JSON Schema Discovery (Yun et al., VLDB 2024)

**Key Contributions:**
- Bottom-up approach (from leaves upward) instead of top-down
- Uses Minimum Description Length (MDL) principles to choose between candidate schemas
- More informed decisions because lower-level information is available

**Key Insight:** Top-down algorithms must make decisions about node types without knowing what's below them, leading to poor heuristic choices. Bottom-up processing has full leaf-level information when deciding higher-level structure.

**Results:**
- 47% improvement in recall and precision
- 46% better F1 score
- 2.11x faster than state-of-the-art

**Relevance:** Suggests that a bottom-up processing strategy produces better schemas than top-down.

### 6.5 Large Language Models for JSON Schema Discovery (Mior, 2024)

**Key Contributions:**
- Uses LLMs to add semantic information to syntactically inferred schemas
- Three tasks: (1) natural language descriptions, (2) meaningful definition names, (3) identifying useful properties

**Key Insight:** Existing schema discovery focuses on syntax and ignores semantics. LLMs can bridge this gap by providing human-readable descriptions and meaningful naming.

**Relevance:** LLMs could be used as a post-processing step to enrich mechanically inferred schemas with descriptions, better property names for `$defs`, and filtering of noise fields.

### 6.6 JSON Schema Inference Approaches Survey (Veinhardt & Koupil, 2020)

**Key Findings from comparative analysis:**
- Features and support for detection of references, union types, required/optional properties differ greatly among approaches
- Common limitations: lack of parallelization, limited union type detection
- Three-stage process is common: (1) per-document schema, (2) per-collection schema, (3) merged unified schema

---

## 7. Design Considerations for a New Tool

### 7.1 Core Architecture Recommendations

Based on the research, a next-generation JSON schema inference tool should:

1. **Use streaming/incremental processing** -- process one record at a time, maintaining compact state
2. **Support snapshot/restore** -- enable resumable inference sessions (like schema-infer)
3. **Be parallelizable** -- ensure merge operation is associative and commutative (like Baazizi et al.)
4. **Process bottom-up** -- analyze leaf nodes first, then compose upward (like ReCG)
5. **Output JSON Schema 2020-12** -- the latest draft, using `prefixItems` for tuples

### 7.2 Feature Priorities

**Tier 1 (Must Have):**
- Type inference (all 7 JSON types + integer/number distinction)
- Required vs. optional detection (across multiple samples)
- Nullable detection (type array approach)
- Format detection (top 10 formats: uuid, email, ipv4, ipv6, date-time, date, time, uri, duration, hostname)
- Basic enum detection (cardinality heuristic)
- const detection (single-value fields)
- Nested object handling (recursive descent)
- Array list validation

**Tier 2 (Should Have):**
- Numeric constraints (minimum, maximum, multipleOf)
- String constraints (minLength, maxLength)
- Tuple detection (fixed-length heterogeneous arrays)
- additionalProperties control
- $ref extraction for repeated sub-structures
- uniqueItems detection
- minItems/maxItems for arrays

**Tier 3 (Nice to Have):**
- Pattern inference for structured strings
- Discriminator/tagged union detection (if/then/else)
- dependentRequired detection (co-occurrence analysis)
- oneOf with discriminator (vs. anyOf)
- patternProperties detection
- Confidence scores for all inferences
- LLM-assisted semantic enrichment (descriptions, definition names)

### 7.3 State Management for Streaming

Per-field state that enables streaming without storing all values:

```
FieldState:
  path: string                    # JSON path to this field
  total_count: int                # how many times parent was seen
  present_count: int              # how many times this field was present
  null_count: int                 # how many times value was null
  type_counts: Map<Type, int>     # count per JSON type

  # String state
  min_length: int
  max_length: int
  format_match_counts: Map<Format, int>  # how many values matched each format
  unique_values: Set<string> | null      # keep until cardinality exceeds threshold
  cardinality_sketch: HyperLogLog       # approximate cardinality for large sets

  # Numeric state
  min_value: number
  max_value: number
  sum: number                     # for mean calculation
  all_integers: bool              # false if any decimal seen
  gcd: number | null              # running GCD for multipleOf

  # Array state
  min_items: int
  max_items: int
  item_type_counts: Map<Type, int>  # types seen across all items
  positional_types: List<Set<Type>> # types at each position (for tuple detection)
  all_unique_items: bool

  # Object state (for nested objects)
  child_fields: Map<string, FieldState>
```

### 7.4 Enum Detection Algorithm

```
function shouldBeEnum(field: FieldState, config: Config) -> EnumDecision:
  cardinality = field.unique_values?.size ?? field.cardinality_sketch.estimate()
  sample_count = field.present_count - field.null_count

  if cardinality == 0:
    return NOT_ENUM

  if cardinality == 1:
    return CONST  # use "const" keyword instead

  if sample_count < config.min_samples_for_enum (default: 100):
    return INSUFFICIENT_DATA

  if cardinality == sample_count:
    return NOT_ENUM  # all unique -> identifier, not enum

  ratio = cardinality / sample_count

  if ratio <= config.enum_threshold (default: 0.05) AND cardinality <= config.max_enum_values (default: 20):
    return ENUM(values: field.unique_values, confidence: 1.0 - ratio)

  if ratio <= 0.10 AND cardinality <= 50:
    return MAYBE_ENUM(values: field.unique_values, confidence: 0.5)

  return NOT_ENUM
```

### 7.5 Format Detection Pipeline

```
function detectFormat(values: Iterator<string>) -> Format?:
  # Initialize match counters for all formats
  matchers = [
    (UUID_REGEX, "uuid"),
    (EMAIL_REGEX, "email"),
    (IPV4_REGEX, "ipv4"),
    (IPV6_REGEX, "ipv6"),
    (DATETIME_REGEX, "date-time"),
    (DATE_REGEX, "date"),
    (TIME_REGEX, "time"),
    (DURATION_REGEX, "duration"),
    (URI_REGEX, "uri"),
    (HOSTNAME_REGEX, "hostname"),
  ]

  counts = Map<string, int>()
  total = 0

  for value in values:
    if value is null: continue
    total += 1
    for (regex, name) in matchers:
      if regex.matches(value):
        counts[name] += 1

  # Return the most specific format that matches ALL values
  # Priority: more specific formats first (UUID before string, IPv4 before hostname)
  for (_, name) in matchers:
    if counts.get(name, 0) == total:
      return name

  return null
```

**Important optimization:** Use early rejection. If a value fails a format check, immediately eliminate that format from consideration for the field. This avoids redundant regex checks.

### 7.6 Tuple vs. List Detection

```
function detectArrayType(field: FieldState) -> ArrayType:
  if field.min_items != field.max_items:
    return LIST  # variable length -> list

  if field.min_items > 10:
    return LIST  # too many elements for a meaningful tuple

  # Fixed length, small array -- check if positional types are consistent
  length = field.min_items

  for pos in 0..length:
    if field.positional_types[pos].size() > 1:
      # Multiple types at this position -- still might be tuple
      # Check if the type pattern is the same at every position
      pass

  # Check if all positions have the same type set
  all_same = all positions have identical type sets

  if all_same:
    return LIST  # same type at every position -> list
  else:
    return TUPLE  # different types at different positions -> tuple
```

### 7.7 Configuration Surface

A good inference tool should be configurable:

```
InferenceConfig:
  # Schema output
  schema_draft: "2020-12" | "2019-09" | "draft-07"

  # Required detection
  required_threshold: float = 1.0  # 1.0 = must appear in ALL samples

  # Enum detection
  enable_enum_detection: bool = true
  enum_cardinality_threshold: float = 0.05
  max_enum_values: int = 20
  min_samples_for_enum: int = 100

  # Format detection
  enable_format_detection: bool = true
  format_match_threshold: float = 1.0  # 1.0 = ALL values must match

  # Numeric constraints
  enable_numeric_constraints: bool = true
  enable_multiple_of: bool = true

  # String constraints
  enable_string_length_constraints: bool = true
  enable_pattern_inference: bool = false  # off by default (expensive)

  # Array handling
  enable_tuple_detection: bool = true
  max_tuple_length: int = 10

  # Object handling
  additional_properties: "allow" | "deny" | "infer"
  enable_ref_extraction: bool = true
  min_ref_occurrences: int = 2

  # Advanced
  enable_discriminator_detection: bool = false
  enable_dependent_required: bool = false
  max_depth: int = 50

  # Performance
  max_enum_tracking_values: int = 1000  # switch to sketch above this
  sample_size: int | null = null  # null = process all records
```

### 7.8 Open Questions for Further Research

1. **How to handle schema evolution?** Real datasets evolve over time. Should the tool detect schema versions?

2. **How to handle conflicting constraints?** If early samples suggest `minimum: 0` but later samples include -1, should the schema be updated?

3. **How to validate inferred schemas?** Should the tool verify that all input data validates against the output schema?

4. **How to present uncertainty?** Confidence scores, warnings, or a separate "analysis report" alongside the schema?

5. **How to handle recursive/self-referencing structures?** Trees, linked lists, and other recursive types need `$ref` with recursive anchors.

6. **Should the tool support multiple output formats?** JSON Schema, JSON Type Definition, TypeScript types, Zod schemas, etc.?

7. **How to integrate with LLMs?** Post-processing step for semantic enrichment? Interactive mode for ambiguous decisions?

---

## Sources

### Tools and Libraries
- [GenSON (Python)](https://github.com/wolverdude/GenSON)
- [genson-rs (Rust)](https://github.com/junyu-w/genson-rs)
- [genson-js (TypeScript)](https://github.com/aspecto-io/genson-js)
- [json-schema-inferrer (Java)](https://github.com/saasquatch/json-schema-inferrer)
- [quicktype](https://github.com/glideapps/quicktype)
- [quicktype - Under the Hood](http://blog.quicktype.io/under-the-hood/)
- [jtd-infer (Rust)](https://github.com/jsontypedef/json-typedef-infer)
- [@jsonhero/schema-infer (TypeScript)](https://github.com/triggerdotdev/schema-infer)
- [schema-analyzer (JavaScript)](https://github.com/justsml/schema-analyzer)
- [mongodb-schema (JavaScript)](https://github.com/mongodb-js/mongodb-schema)

### JSON Schema Specification
- [JSON Schema Draft 2020-12](https://json-schema.org/draft/2020-12)
- [JSON Schema 2020-12 Release Notes](https://json-schema.org/draft/2020-12/release-notes)
- [Understanding JSON Schema](https://json-schema.org/understanding-json-schema/)
- [JSON Schema Validation Specification](https://datatracker.ietf.org/doc/html/draft-bhutton-json-schema-validation-01)
- [Format Annotations (2020-12)](https://www.learnjsonschema.com/2020-12/format-annotation/format/)
- [Array Validation](https://json-schema.org/understanding-json-schema/reference/array)
- [Object Validation](https://json-schema.org/understanding-json-schema/reference/object)
- [Conditional Schemas](https://json-schema.org/understanding-json-schema/reference/conditionals)
- [Composition (allOf/anyOf/oneOf)](https://json-schema.org/understanding-json-schema/reference/combining)

### Academic Papers
- [Parametric Schema Inference for Massive JSON Datasets (Baazizi et al., VLDB Journal 2019)](https://link.springer.com/article/10.1007/s00778-018-0532-7)
- [Reducing Ambiguity in JSON Schema Discovery -- Jxplain (Spoth et al., SIGMOD 2021)](https://dl.acm.org/doi/10.1145/3448016.3452801)
- [Extracting JSON Schemas with Tagged Unions (Klessinger et al., 2023)](https://arxiv.org/abs/2306.07085)
- [ReCG: Bottom-Up JSON Schema Discovery (Yun et al., VLDB 2024)](https://dl.acm.org/doi/10.14778/3681954.3682019)
- [Large Language Models for JSON Schema Discovery (Mior, 2024)](https://arxiv.org/abs/2407.03286)
- [JSON Schema Inference Approaches Survey (Springer)](https://link.springer.com/chapter/10.1007/978-3-030-65847-2_16)
- [A Comparative Analysis of JSON Schema Inference (SciTePress 2022)](https://www.scitepress.org/PublishedPapers/2022/110460/110460.pdf)
