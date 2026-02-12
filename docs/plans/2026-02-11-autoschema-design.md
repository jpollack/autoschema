# autoschema: Design Document

A tool that takes unknown JSON data as input and produces a comprehensive,
machine-readable description of its structure, types, value characteristics,
and object variants. Point it at any JSON or NDJSON file and it tells you
everything you need to know to build viewers, parsers, and tools for that data.

---

## 1. Problem Statement

When you encounter an unknown JSON file -- an API dump, a log export, a data
feed -- you need to understand what's inside before you can work with it. Today
this means manually scanning the data, writing ad-hoc scripts, or using tools
that produce shallow type-only schemas missing the details that matter.

Existing tools (GenSON, quicktype, schema-infer, etc.) share common
limitations: no variant detection for mixed object collections, no statistical
profiling, no context-aware type classification, and no format detection beyond
basic types. No single tool gives you the full picture.

autoschema fills this gap. It is a "one stop shop" that analyzes unknown JSON
and reports:

- Every distinct object type (variant) in the data
- How those types relate to each other structurally
- Which fields each type has, their types, and whether they're required
- Statistical profiles: cardinality, null rates, value distributions
- Detected formats (UUIDs, dates, emails, etc.)
- Discriminator fields that determine which variant an object is
- JSON embedded within string fields

The output is a custom JSON format designed for maximum expressiveness. It is
not JSON Schema (though a separate tool could consume it to produce one).

---

## 2. Input

### 2.1 Accepted Formats

**Primary:** NDJSON (newline-delimited JSON). One JSON value per line. This is
the simplest model and covers the most common case: a collection of records.

**Also accepted:** A standard JSON file containing a single array of objects.
The tool treats each array element as a record, equivalent to NDJSON.

A standard JSON file containing a single top-level object is treated as one
record.

### 2.2 Input Detection

The tool peeks at the input to determine its format:

1. Strip optional UTF-8 BOM.
2. Skip leading whitespace.
3. If the first non-whitespace character is `[`, attempt to parse as a JSON
   array. If successful and the array contains objects, treat each element as
   a record.
4. If the first line parses as a complete JSON value and the second line also
   parses as a complete JSON value, treat as NDJSON.
5. If the first non-whitespace character is `{` and the entire input is a
   single JSON object, treat as a single record.

### 2.3 Lenient Parsing

If strict JSON parsing fails, retry with lenient parsing:

- Strip BOM markers
- Remove single-line (`//`) and multi-line (`/* */`) comments
- Allow trailing commas
- Log warnings about non-standard JSON features encountered

### 2.4 No Streaming Optimization (For Now)

Load all data into memory. Computers are fast; fidelity matters more than
memory efficiency at this stage. Streaming and sampling can be added later
as performance optimizations without changing the core algorithms.

---

## 3. Core Concept: Recursive Collection Analysis

The central insight: **any collection of objects at any depth in the tree
deserves the same full analysis.** There is no distinction between "top-level
NDJSON records" and "an array of objects nested three levels deep inside a
`results` field." Both are collections of objects that need type analysis,
variant detection, and statistical profiling.

### 3.1 Recursive Walk

At every node in the data tree, the tool asks: "what am I looking at?"

- **Scalar** (string, number, boolean, null): accumulate value statistics.
- **Object**: record its field names, then recurse into each field's values.
- **Array**: collect all elements from all occurrences of this array across
  all parent records, then analyze that collection recursively. This is where
  "array of mixed objects" triggers the same variant detection as top-level
  records.

This means the tool does not need special-case logic for "top-level stream"
vs. "nested array." They flow through the same analysis pipeline.

### 3.2 Context Paths

As the tool walks the data, every object gets tagged with its **context
path** -- the chain of field names (and array markers) that led to it.

Examples:
- `root` -- a top-level record
- `root.orders[]` -- an element of the `orders` array on a top-level record
- `root.orders[].line_items[]` -- a line item within an order
- `root.orders[].line_items[].product` -- the product object within a line item

Context paths serve two purposes:
1. **Disambiguation:** two objects with identical field sets but different
   context paths may be different types.
2. **Documentation:** the `contexts` field in the output tells you where
   in the tree each type was found.

---

## 4. Multi-Pass Analysis Pipeline

The analysis runs in four passes. Each pass uses the output of the previous
one.

### Pass 1: Parse and Collect

Walk all records recursively. For every location in the tree (identified by
context path), build a **collection node** that accumulates:

- All objects observed at this location (stored as their field-presence
  vectors and raw field values)
- All scalar values observed at this location (for statistical accumulators)
- Counts: how many times this location was visited, how many times it
  contained null, how many times it was absent

For scalar values, accumulate:
- Type counts (string, number, boolean, null)
- For strings: collect all values into a set (for cardinality and frequency
  analysis), check if each value parses as JSON
- For numbers: track min, max, sum, count, whether all values are integers

No classification happens in this pass. It is pure observation.

### Pass 2: Initial Clustering (Variant Detection)

At each collection node that contains objects, run the variant detection
algorithm:

**Step 1: Build field-presence vectors.** For each object, create a set of
its field names. Example: `{"name", "email", "role"}`.

**Step 2: Cluster by field-set similarity.** Use the Jaccard index
(intersection over union of field sets) as the similarity metric. Group
objects whose field sets have a Jaccard index above a threshold (default:
0.8). Objects below the threshold are in different clusters.

**Step 3: Refine with value distributions.** Within each cluster, check for
sub-populations. If a field like `"status"` has disjoint value sets across
sub-groups (e.g., half have `status in {active, inactive}` and the other half
have `status in {pending, shipped, delivered}`), split the cluster.

**Step 4: Detect discriminator fields.** For each clustering, look for a field
whose value perfectly (or near-perfectly) predicts which cluster an object
belongs to. Common patterns:
- A field named `"type"`, `"kind"`, `"category"`, or `"_type"`
- A field where each unique value maps to exactly one cluster

If a discriminator is found, record it in the type's metadata. This is
extremely common in real-world JSON and is the highest-value signal for
variant detection.

### Pass 3: Contextual Refinement

Now that we have rough types from each collection node, compare them across
different parts of the tree:

**Merge:** If two types at different context paths have the same field sets
and the same value characteristics (same discriminator values, same field
types, similar distributions), they are the same type. Unify them into a
single type entry and list both context paths in `contexts`.

**Split:** If objects at the same context path were clustered together but
appear in fundamentally different parent contexts that change their meaning,
split them. (This is the less common case but important for correctness.)

**Record structural relationships:** If Type A always contains a field whose
value is Type B, record that relationship. This creates the reference graph
in the output.

### Pass 4: Compute Statistics

With types finalized, compute per-type, per-field statistics:

- Presence rate (fraction of parent objects containing this field)
- Type frequencies (if a field has mixed types)
- For strings: cardinality, value distribution (if low-cardinality), format
  detection, JSON-in-string detection, sample values
- For numbers: min, max, mean, is_integer
- For booleans: true/false rate
- For arrays: length min/max/mean, element type(s)

This pass may also reveal further type distinctions (see Section 6.3), but
the primary purpose is enrichment, not restructuring.

---

## 5. Output Format

### 5.1 Top-Level Structure

```json
{
  "meta": {
    "total_records": 45000,
    "input_format": "ndjson"
  },
  "types": [
    { ... },
    { ... },
    { ... }
  ],
  "root": {
    "type": 0,
    "count": 45000
  }
}
```

- **`meta`**: metadata about the analysis run.
- **`types`**: array of all discovered object types. Each type is identified
  by its index in this array.
- **`root`**: describes the top-level record(s). Points to a type by index.

If the top-level records are of multiple types, `root` uses the plural form:

```json
"root": {
  "types": [
    {"type": 0, "frequency": 0.75},
    {"type": 1, "frequency": 0.25}
  ],
  "count": 45000
}
```

### 5.2 Type Entries

Each entry in the `types` array describes a single discovered object type:

```json
{
  "contexts": ["root", "root.related_orders[]"],
  "count": 45000,
  "discriminator": {
    "field": "type",
    "value": "order"
  },
  "fields": {
    "id": { ... },
    "status": { ... },
    "line_items": { ... },
    "shipping_address": { ... }
  }
}
```

- **`contexts`**: where in the data tree this type was observed.
- **`count`**: how many objects of this type were found.
- **`discriminator`**: if a discriminator field was detected, its name and the
  value that identifies this type. `null` if no discriminator.
- **`fields`**: a map of field names to field descriptors.

### 5.3 Field Descriptors

Field descriptors follow two conventions:

**Uniform type (the common case):** a single `type` key.

```json
"id": {
  "presence": 1.0,
  "type": "string",
  "format": "uuid",
  "unique_values": 45000,
  "sample_values": ["a1b2c3d4-...", "e5f6a7b8-..."]
}
```

**Mixed types (union):** a `types` array with frequencies.

```json
"shipping_address": {
  "presence": 0.92,
  "types": [
    {"type": 2, "frequency": 0.87},
    {"type": "null", "frequency": 0.13}
  ]
}
```

The consumer checks for the key name: `"type"` (singular) means uniform,
`"types"` (plural) means union.

### 5.4 Type References

Type values are either:
- A **primitive keyword**: `"string"`, `"number"`, `"integer"`, `"boolean"`,
  `"null"`, `"array"`
- An **integer index** into the `types` array: `0`, `1`, `2`, etc.

This is unambiguous because primitive keywords are strings and type
references are integers.

### 5.5 Field Statistics

Statistics are attached directly to field descriptors. Which statistics
appear depends on the field's type:

**All fields:**
- `presence` -- float, 0.0 to 1.0. Fraction of parent objects containing
  this field.
- `count` -- integer. Total number of non-null observations.

**Strings:**
- `unique_values` -- integer. Number of distinct values observed.
- `min_length`, `max_length` -- integer. Shortest and longest string.
- `format` -- string or null. Detected format (`"uuid"`, `"date-time"`,
  `"email"`, `"uri"`, `"ipv4"`, `"ipv6"`, `"date"`, `"time"`, `"json"`,
  etc.). Only present if all (or nearly all) non-null values match.
- `value_distribution` -- object mapping values to frequencies. **Only
  included for low-cardinality fields** (unique_values below a threshold,
  default 50). For high-cardinality fields, this is omitted.
- `sample_values` -- array of representative values. Always included
  (capped at a small number, e.g., 10).

**Numbers:**
- `min`, `max` -- number. Observed range.
- `mean` -- number. Arithmetic mean.
- `unique_values` -- integer.
- `is_integer` -- boolean. True if all observed values are whole numbers.

**Booleans:**
- `true_rate` -- float. Fraction of values that are `true`.

**Arrays:**
- `length` -- object with `min`, `max`, `mean`.
- `element_type` or `element_types` -- same singular/plural convention.
  Describes the type(s) of elements found in the array. For arrays of
  objects, these are integer references into the `types` array.

### 5.6 Complete Example

Given this NDJSON input:

```json
{"type":"user","id":"u-001","name":"Alice","email":"alice@example.com","age":30}
{"type":"user","id":"u-002","name":"Bob","email":"bob@example.com","age":25,"phone":"+1-555-0102"}
{"type":"org","id":"o-001","name":"Acme Corp","tax_id":"12-3456789","employee_count":500}
{"type":"org","id":"o-002","name":"Widgets Inc","tax_id":"98-7654321","employee_count":50}
```

The output would be:

```json
{
  "meta": {
    "total_records": 4,
    "input_format": "ndjson"
  },
  "types": [
    {
      "contexts": ["root"],
      "count": 2,
      "discriminator": {"field": "type", "value": "user"},
      "fields": {
        "type": {
          "presence": 1.0,
          "type": "string",
          "unique_values": 1,
          "value_distribution": {"user": 1.0}
        },
        "id": {
          "presence": 1.0,
          "type": "string",
          "unique_values": 2,
          "sample_values": ["u-001", "u-002"]
        },
        "name": {
          "presence": 1.0,
          "type": "string",
          "unique_values": 2,
          "sample_values": ["Alice", "Bob"]
        },
        "email": {
          "presence": 1.0,
          "type": "string",
          "format": "email",
          "unique_values": 2,
          "sample_values": ["alice@example.com", "bob@example.com"]
        },
        "age": {
          "presence": 1.0,
          "type": "number",
          "is_integer": true,
          "min": 25,
          "max": 30,
          "mean": 27.5,
          "unique_values": 2
        },
        "phone": {
          "presence": 0.5,
          "type": "string",
          "unique_values": 1,
          "sample_values": ["+1-555-0102"]
        }
      }
    },
    {
      "contexts": ["root"],
      "count": 2,
      "discriminator": {"field": "type", "value": "org"},
      "fields": {
        "type": {
          "presence": 1.0,
          "type": "string",
          "unique_values": 1,
          "value_distribution": {"org": 1.0}
        },
        "id": {
          "presence": 1.0,
          "type": "string",
          "unique_values": 2,
          "sample_values": ["o-001", "o-002"]
        },
        "name": {
          "presence": 1.0,
          "type": "string",
          "unique_values": 2,
          "sample_values": ["Acme Corp", "Widgets Inc"]
        },
        "tax_id": {
          "presence": 1.0,
          "type": "string",
          "unique_values": 2,
          "sample_values": ["12-3456789", "98-7654321"]
        },
        "employee_count": {
          "presence": 1.0,
          "type": "number",
          "is_integer": true,
          "min": 50,
          "max": 500,
          "mean": 275,
          "unique_values": 2
        }
      }
    }
  ],
  "root": {
    "types": [
      {"type": 0, "frequency": 0.5},
      {"type": 1, "frequency": 0.5}
    ],
    "count": 4
  }
}
```

Note: with only 4 records, many of the statistical features would be marked
as low-confidence. The example is small for readability.

---

## 6. Algorithms

### 6.1 Variant Detection (Clustering)

This is the most important algorithm in the tool. Given a collection of
objects at a particular location in the tree, determine how many distinct
types exist and which objects belong to which type.

#### Input

A list of objects, each represented as:
- A set of field names (the field-presence vector)
- The raw values of each field
- The context path where this object was found

#### Algorithm

```
function detect_variants(objects):
    if len(objects) == 0:
        return []

    # Step 1: compute field-presence vectors
    vectors = [set(obj.keys()) for obj in objects]

    # Step 2: find candidate discriminator fields first
    # A discriminator is a field present in all (or nearly all) objects
    # whose value partitions the objects into groups with distinct field sets
    discriminator = find_discriminator(objects, vectors)

    if discriminator:
        # Partition by discriminator value -- this is the cleanest case
        groups = group_by(objects, discriminator.field)
        clusters = []
        for value, group_objects in groups:
            clusters.append(Cluster(
                objects=group_objects,
                discriminator={"field": discriminator.field, "value": value}
            ))
        return clusters

    # Step 3: no clean discriminator -- cluster by field-set similarity
    clusters = jaccard_cluster(vectors, objects, threshold=0.8)

    # Step 4: within each cluster, check for value-based sub-populations
    refined = []
    for cluster in clusters:
        sub_clusters = refine_by_value_distributions(cluster)
        refined.extend(sub_clusters)

    return refined
```

#### Discriminator Detection

```
function find_discriminator(objects, vectors):
    # A field is a discriminator candidate if:
    # 1. It is present in >= 95% of objects
    # 2. It is a string with low cardinality
    # 3. Its values partition the objects such that each partition
    #    has a meaningfully different field set

    all_fields = union(vectors)
    candidates = []

    for field in all_fields:
        presence = count(obj for obj in objects if field in obj) / len(objects)
        if presence < 0.95:
            continue

        values = [obj[field] for obj in objects if field in obj]
        if not all(isinstance(v, str) for v in values):
            continue

        unique = set(values)
        if len(unique) < 2 or len(unique) > 50:
            continue

        # Check: do different values correlate with different field sets?
        partitions = group_by_value(objects, field)
        field_sets = {val: union_of_field_sets(group) for val, group in partitions}

        # Measure how distinct the partitions' field sets are
        distinctness = measure_partition_distinctness(field_sets)
        if distinctness > threshold:
            candidates.append((field, distinctness))

    if candidates:
        # Return the most distinctive candidate
        return max(candidates, key=lambda c: c[1])
    return None
```

#### Jaccard Clustering

```
function jaccard_cluster(vectors, objects, threshold):
    # Simple agglomerative clustering using Jaccard similarity
    # Start with each object in its own cluster
    clusters = [[i] for i in range(len(objects))]

    # Compute pairwise Jaccard similarity between cluster representatives
    # (use the union of field sets within each cluster as the representative)
    while True:
        best_sim = 0
        best_pair = None

        for i, j in all_pairs(clusters):
            fields_i = union(vectors[k] for k in clusters[i])
            fields_j = union(vectors[k] for k in clusters[j])
            sim = jaccard(fields_i, fields_j)
            if sim > best_sim:
                best_sim = sim
                best_pair = (i, j)

        if best_sim < threshold:
            break

        # Merge the most similar pair
        merge(clusters, best_pair)

    return clusters
```

For large collections (thousands of objects), the O(n^2) pairwise comparison
is expensive. Optimization: first group objects with **identical** field sets
(O(n) via hashing), then run clustering on the distinct field-set groups
rather than individual objects. In practice, even data with dozens of types
typically has fewer than 100 distinct field-set patterns.

#### Value-Based Refinement

```
function refine_by_value_distributions(cluster):
    # For each low-cardinality field in the cluster, check if its values
    # partition the cluster into sub-populations with different characteristics

    for field in low_cardinality_fields(cluster):
        partitions = group_by_value(cluster.objects, field)

        # Check if the partitions have meaningfully different field sets
        # or value distributions on other fields
        if partitions_are_distinct(partitions):
            return [sub_cluster for partition in partitions]

    return [cluster]  # no refinement needed
```

### 6.2 Format Detection

For string fields, detect known formats by testing all values against a
prioritized list of patterns.

#### Priority Order

Check more specific formats first to avoid false matches:

1. **UUID** -- `^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$`
2. **Email** -- `^[a-zA-Z0-9._%+-]+@[a-zA-Z0-9.-]+\.[a-zA-Z]{2,}$`
3. **IPv4** -- `^((25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)\.){3}(25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)$`
4. **IPv6** -- `^([0-9a-fA-F]{1,4}:){7}[0-9a-fA-F]{1,4}$` (simplified)
5. **Date-time** -- `^\d{4}-\d{2}-\d{2}[T ]\d{2}:\d{2}:\d{2}(\.\d+)?(Z|[+-]\d{2}:\d{2})?$`
6. **Date** -- `^\d{4}-\d{2}-\d{2}$`
7. **Time** -- `^\d{2}:\d{2}:\d{2}(\.\d+)?(Z|[+-]\d{2}:\d{2})?$`
8. **Duration** -- `^P(\d+Y)?(\d+M)?(\d+D)?(T(\d+H)?(\d+M)?(\d+(\.\d+)?S)?)?$`
9. **URI** -- `^[a-zA-Z][a-zA-Z0-9+\-.]*://[^\s]+$`
10. **JSON** -- attempt `JSON.parse()`; if it succeeds, the string contains
    embedded JSON

#### Algorithm

```
function detect_format(values):
    # Initialize candidate set with all formats
    candidates = set(ALL_FORMATS)
    total = 0

    for value in values:
        if value is null:
            continue
        total += 1

        # Test each remaining candidate
        still_valid = set()
        for format in candidates:
            if format == "json":
                if is_valid_json(value):
                    still_valid.add("json")
            elif format_regex[format].matches(value):
                still_valid.add(format)
        candidates = still_valid

        if len(candidates) == 0:
            return null  # no format matches all values

    # Return the most specific matching format (first in priority order)
    for format in FORMAT_PRIORITY:
        if format in candidates:
            return format

    return null
```

Key property: early elimination. As soon as one value fails a format check,
that format is eliminated for the entire field. This makes format detection
fast even for large collections -- most formats are eliminated after the first
few values.

### 6.3 Cardinality-Based Classification

For string fields, cardinality determines how the field is characterized:

```
function classify_string_field(values, total_count):
    unique = set(values)
    cardinality = len(unique)

    if cardinality == 0:
        return "empty"

    if cardinality == 1:
        # Constant field -- always the same value
        return "constant"

    if cardinality == total_count:
        # Every value is unique -- likely an identifier
        return "unique"

    ratio = cardinality / total_count

    if cardinality <= 50 and ratio < 0.05:
        # Low cardinality relative to record count -- enum-like
        # Include full value distribution in output
        return "categorical"

    # High cardinality -- free-form string
    # Include only sample values and basic stats
    return "freeform"
```

This classification drives what statistics are included in the output:
- **constant**: include the value
- **categorical**: include full `value_distribution`
- **unique**: include `unique_values` count and `sample_values`
- **freeform**: include `unique_values` count and `sample_values`

### 6.4 Context-Aware Type Merging

After Pass 2 produces clusters at each collection node independently, Pass 3
compares types across different nodes:

```
function merge_types_across_contexts(all_node_types):
    # all_node_types: list of (context_path, [Type]) pairs

    # Build a list of all types across all nodes
    all_types = []
    for context, types in all_node_types:
        for t in types:
            t.context = context
            all_types.append(t)

    # Compare every pair of types from different contexts
    merged = []
    used = set()

    for i, type_a in enumerate(all_types):
        if i in used:
            continue
        group = [type_a]
        for j, type_b in enumerate(all_types):
            if j in used or j <= i:
                continue
            if type_a.context == type_b.context:
                continue  # same node, already handled
            if types_are_equivalent(type_a, type_b):
                group.append(type_b)
                used.add(j)
        used.add(i)
        merged.append(unify_type_group(group))

    return merged
```

Two types are considered equivalent if:
1. Their field sets have Jaccard similarity > 0.9
2. For shared fields, the type distributions are similar
3. If both have discriminators, the discriminator field name is the same
   (but values differ -- they are different variants of the same family)

Equivalent types are unified: their `contexts` arrays are merged, their
statistics are combined, and they get a single index in the output.

### 6.5 Array Element Analysis

When a field's value is an array, the tool analyzes its elements:

```
function analyze_array_field(all_arrays):
    # all_arrays: list of arrays observed for this field

    # Collect all elements across all arrays
    all_elements = flatten(all_arrays)

    # Compute length statistics
    lengths = [len(arr) for arr in all_arrays]
    length_stats = {
        "min": min(lengths),
        "max": max(lengths),
        "mean": mean(lengths)
    }

    # Classify elements
    if all elements are scalars of the same type:
        element_type = that type  # e.g., "string"
    elif all elements are objects:
        # Run variant detection on the elements -- same algorithm as top-level
        variants = detect_variants(all_elements)
        if len(variants) == 1:
            element_type = variants[0].type_index  # single type reference
        else:
            element_types = [
                {"type": v.type_index, "frequency": v.count / len(all_elements)}
                for v in variants
            ]
    else:
        # Mixed scalars and/or objects
        element_types = compute_type_frequencies(all_elements)

    # Optional: tuple detection (low priority)
    if all lengths are equal and max length <= 10:
        if positional types differ:
            mark as tuple

    return ArrayDescriptor(length_stats, element_type or element_types)
```

The critical point: `detect_variants(all_elements)` is the same algorithm
used at the top level. This is what makes the analysis truly recursive --
nested arrays of mixed objects get the same variant detection, discriminator
search, and statistical profiling as top-level records.

### 6.6 Tuple Detection (Low Priority)

Tuples are rare in JSON but detectable:

```
function detect_tuple(all_arrays):
    lengths = [len(arr) for arr in all_arrays]

    # All arrays must have the same length
    if min(lengths) != max(lengths):
        return NOT_TUPLE

    length = lengths[0]

    # Tuple length should be small
    if length > 10:
        return NOT_TUPLE

    # Check if positional types are consistent but differ across positions
    positional_types = []
    for pos in range(length):
        types_at_pos = set(typeof(arr[pos]) for arr in all_arrays)
        positional_types.append(types_at_pos)

    # If all positions have the same type set, it's a list, not a tuple
    if all(t == positional_types[0] for t in positional_types):
        return NOT_TUPLE

    return TUPLE(positional_types)
```

---

## 7. Design Decisions and Rationale

### 7.1 Custom Format, Not JSON Schema

JSON Schema is an industry standard, but it is designed for **validation**,
not **description**. It cannot express:
- Value frequencies and distributions
- Presence rates (only binary required/optional)
- Cardinality
- Sample values
- Discriminator metadata
- Type counts and variant relationships

A custom format designed for observation lets us include everything we learn.
A downstream tool can always strip the statistical metadata and emit JSON
Schema if needed.

### 7.2 Types as a Flat Array

All discovered object types live in a flat array at the top level, referenced
by index. This avoids:
- Deep nesting in the output (which mirrors the input's nesting and defeats
  the purpose of analysis)
- The need to auto-generate type names (we don't have domain knowledge to
  name things)
- Duplication when the same type appears in multiple contexts

The `contexts` field on each type tells you where in the tree it was found.
The `discriminator` field (when present) gives it a natural human-readable
identity.

### 7.3 Singular vs. Plural Type Convention

`"type": "string"` for uniform fields, `"types": [...]` for unions. This
keeps the common case clean and the consumer logic simple: check which key
exists.

### 7.4 Variant Detection as a Core Feature

Most existing tools treat all objects at a location as one merged type. This
loses critical structural information. If an array contains 12 different
object shapes, knowing "there are 12 types, distinguished by the `kind`
field" is far more useful than "here are 50 optional fields, some of which
co-occur."

Variant detection is not optional or best-effort. It runs everywhere,
always. Co-occurrence analysis is a core part of the pipeline.

### 7.5 Context-Aware Classification

An object's type is not just about its own fields -- it's also about where
it appears in the tree. The same `{"name", "value"}` shape means different
things in different contexts. The multi-pass pipeline handles this by first
clustering locally (Pass 2), then comparing across contexts (Pass 3).

### 7.6 Statistics as Optional Post-Processing

The core output is types, structure, field presence, and basic cardinality.
Extended statistics (distributions, min/max, means, samples) add value but
can be computed as a separate enrichment pass. This keeps the core algorithm
focused and allows the tool to produce a quick structural analysis without
the overhead of full profiling if desired.

### 7.7 JSON-in-String Detection

String fields that contain embedded JSON are flagged with `"format": "json"`.
The tool does not recurse into the embedded JSON for analysis -- that is a
natural future extension. Detecting it is cheap (try parsing) and extremely
useful because JSON-in-strings is common in log data, message queues, and
database exports.

---

## 8. Edge Cases

### 8.1 Empty and Degenerate Inputs

- **Empty input**: return an empty schema with `total_records: 0`.
- **Always-empty arrays**: `element_type` is `"unknown"`.
- **Always-null field**: type is `"null"`, no further analysis.
- **Empty objects** (no fields): a valid distinct type with zero fields.
- **Single record**: types and structure are reported, but statistical
  analysis is marked as low-confidence.

### 8.2 Clustering Thresholds

The Jaccard similarity threshold for clustering (default 0.8) controls the
granularity of type detection:
- Too strict (0.95): every minor optional field creates a new type.
- Too loose (0.5): genuinely different types get merged.
- The discriminator detection overrides the threshold: if a clean
  discriminator exists, trust it even if field overlap is high.

The threshold should be configurable.

### 8.3 Circular/Self-Referential Structures

A tree node type that contains `"children": [array of same type]` is handled
naturally by the type-reference system. The type references itself by index.
The recursive walk detects this by tracking visited context-path patterns and
stopping when it encounters a cycle.

### 8.4 Very High Cardinality at a Single Node

If a collection node contains millions of objects, the O(n^2) clustering
becomes prohibitive. Optimization: hash objects by their field-set signature
and cluster the distinct signatures rather than individual objects. This
reduces n from "number of objects" to "number of distinct shapes" (typically
small).

### 8.5 Ambiguous Variant Boundaries

Some data has a continuum of shapes rather than discrete types (e.g., objects
with 50 optional fields where any subset may be present). The clustering
algorithm will produce clusters, but they may not correspond to meaningful
types. The output should include a confidence indicator for the clustering
quality.

---

## 9. Future Extensions

These are explicitly out of scope for the initial design but are natural
follow-ups:

1. **Recurse into JSON-in-strings**: parse the embedded JSON and analyze it
   with the same pipeline.
2. **Streaming mode**: process records one at a time with bounded memory for
   very large files.
3. **Sampling**: for enormous datasets, analyze a representative sample and
   report sampling metadata.
4. **JSON Schema export**: consume the autoschema output and produce a
   standard JSON Schema.
5. **Type naming via LLM**: use a language model to suggest human-readable
   names for discovered types based on their fields and context.
6. **Schema diff**: compare two autoschema outputs to detect structural
   changes between dataset versions.
7. **Interactive mode**: present the analysis incrementally and let the user
   guide clustering decisions.
8. **Multiple output formats**: TypeScript interfaces, Zod schemas, Avro,
   Protobuf.

---

## 10. Summary

autoschema is a four-pass JSON analysis tool:

1. **Collect**: walk all data recursively, accumulate observations at each
   tree location.
2. **Cluster**: at each location with objects, detect distinct types via
   field-set similarity and discriminator detection.
3. **Refine**: compare types across tree locations, merge duplicates, split
   context-dependent types.
4. **Profile**: compute per-type, per-field statistics, detect formats,
   classify cardinality.

The output is a flat array of discovered types with full field descriptors,
structural relationships via index references, discriminator metadata, and
rich statistical profiles. It tells you everything you need to know to build
viewers, parsers, and tools for unknown JSON data.
