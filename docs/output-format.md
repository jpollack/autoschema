# Output Format Guide

autoschema produces two output formats: a rich custom format (default) and
standard JSON Schema. This guide covers both.

## autoschema Format

### Top-Level Structure

Every autoschema output has three keys:

```json
{
  "meta": { ... },
  "types": [ ... ],
  "root": { ... }
}
```

**`meta`** -- metadata about the analysis run:

| Field | Type | Description |
|-------|------|-------------|
| `total_records` | integer | Number of records analyzed |
| `input_format` | string | Detected format: `"ndjson"`, `"json_array"`, or `"single_object"` |

**`types`** -- a flat array of all discovered object types. Each type is
identified by its zero-based index in this array. This is the heart of the
output.

**`root`** -- describes the top-level records and points into the `types`
array.

### Root Entry

When all top-level records are the same type:

```json
"root": {
  "count": 2000,
  "type": 0
}
```

When records are of multiple types:

```json
"root": {
  "count": 4000,
  "types": [
    { "type": 0, "frequency": 0.75 },
    { "type": 1, "frequency": 0.25 }
  ]
}
```

The `type`/`types` singular-plural convention appears throughout the output:
`"type"` means uniform, `"types"` means a union of multiple types with
frequencies.

### Type Entries

Each element in the `types` array describes a discovered object type:

```json
{
  "contexts": ["root", "root.related_items[]"],
  "count": 2000,
  "discriminator": { "field": "kind", "value": "product" },
  "fields": { ... }
}
```

| Field | Type | Description |
|-------|------|-------------|
| `contexts` | string[] | Where in the data tree this type was observed |
| `count` | integer | Number of objects of this type |
| `discriminator` | object or null | The field and value that identify this type, if detected |
| `fields` | object | Map of field names to field descriptors |

#### Contexts

Context strings describe the path from the root to where objects were found:

| Context | Meaning |
|---------|---------|
| `root` | A top-level record |
| `root.orders[]` | Element of the `orders` array on a top-level record |
| `root.orders[].items[]` | Element of `items` within an order |
| `root.orders[].shipping` | The `shipping` object within an order |

When the same type appears at multiple locations (e.g., a shared "address"
type used in both `billing_address` and `shipping_address`), all locations
are listed in `contexts`.

#### Discriminators

A discriminator is a field whose value identifies which type an object is.
Common examples: `"type"`, `"kind"`, `"category"`.

```json
"discriminator": {
  "field": "type",
  "value": "user"
}
```

When no discriminator is detected, this field is `null`.

### Field Descriptors

Each field in a type's `fields` map is a descriptor with statistics. The
available statistics depend on the field's type.

#### Common Fields

Every field descriptor includes:

| Field | Type | Description |
|-------|------|-------------|
| `presence` | float | Fraction of parent objects containing this field (0.0-1.0) |
| `count` | integer | Number of non-null observations |
| `type` or `types` | varies | The field's type (see [Type References](#type-references)) |

#### String Fields

```json
"email": {
  "presence": 1.0,
  "count": 2000,
  "type": "string",
  "unique_values": 1950,
  "min_length": 10,
  "max_length": 45,
  "format": "email",
  "sample_values": ["alice@example.com", "bob@company.org"]
}
```

| Field | Type | Description |
|-------|------|-------------|
| `unique_values` | integer | Number of distinct string values observed |
| `min_length` | integer | Length of the shortest string |
| `max_length` | integer | Length of the longest string |
| `format` | string or absent | Detected format (see [Detected Formats](#detected-formats)) |
| `sample_values` | string[] | Representative values (up to `--sample-count`) |
| `value_distribution` | object or absent | Value-to-frequency map, present only for categorical fields |

**Categorical fields** -- when a string field has low cardinality (few unique
values relative to total count), the output includes a `value_distribution`
mapping each value to its frequency:

```json
"status": {
  "presence": 1.0,
  "count": 5000,
  "type": "string",
  "unique_values": 3,
  "value_distribution": {
    "active": 0.6,
    "inactive": 0.3,
    "pending": 0.1
  }
}
```

#### Number Fields

```json
"age": {
  "presence": 1.0,
  "count": 2000,
  "type": "integer",
  "min": 18,
  "max": 95,
  "mean": 34.5,
  "unique_values": 70,
  "is_integer": true
}
```

| Field | Type | Description |
|-------|------|-------------|
| `min` | number | Minimum observed value |
| `max` | number | Maximum observed value |
| `mean` | number | Arithmetic mean |
| `unique_values` | integer | Number of distinct values |
| `is_integer` | boolean | Whether all values are whole numbers |

The `type` is `"integer"` when all values are whole numbers, `"number"`
otherwise.

#### Boolean Fields

```json
"active": {
  "presence": 0.95,
  "count": 1900,
  "type": "boolean",
  "true_rate": 0.73
}
```

| Field | Type | Description |
|-------|------|-------------|
| `true_rate` | float | Fraction of values that are `true` (0.0-1.0) |

#### Array Fields

```json
"tags": {
  "presence": 1.0,
  "count": 2000,
  "type": "array",
  "element_type": "string",
  "length": {
    "min": 0,
    "max": 15,
    "mean": 3.2
  }
}
```

| Field | Type | Description |
|-------|------|-------------|
| `element_type` or `element_types` | varies | Type(s) of array elements |
| `length` | object | Array length statistics: `min`, `max`, `mean` |

For arrays of objects, `element_type` is an integer index into the `types`
array:

```json
"orders": {
  "presence": 1.0,
  "count": 500,
  "type": "array",
  "element_type": 2,
  "length": { "min": 1, "max": 50, "mean": 4.3 }
}
```

This means each element of `orders` is an object described by `types[2]`.

For arrays with mixed element types:

```json
"items": {
  "type": "array",
  "element_types": [
    { "type": "string", "frequency": 0.7 },
    { "type": "integer", "frequency": 0.3 }
  ],
  "length": { "min": 1, "max": 10, "mean": 3.0 }
}
```

#### Null and Mixed-Type Fields

When a field is always null:

```json
"deleted_at": {
  "presence": 1.0,
  "count": 0,
  "type": "null"
}
```

When a field has multiple types across different records, `types` (plural)
replaces `type`:

```json
"value": {
  "presence": 1.0,
  "types": [
    { "type": "string", "frequency": 0.6 },
    { "type": "integer", "frequency": 0.3 },
    { "type": "null", "frequency": 0.1 }
  ]
}
```

### Type References

Type values throughout the output are either:

- A **string keyword**: `"string"`, `"number"`, `"integer"`, `"boolean"`,
  `"null"`, `"array"` -- a primitive type
- An **integer**: `0`, `1`, `2` -- an index into the `types` array,
  referencing a discovered object type

This is unambiguous because primitives are always strings and object
references are always integers.

### Detected Formats

For string fields, autoschema tests values against known patterns and reports
the format when all (or nearly all) non-null values match:

| Format | Description | Example |
|--------|-------------|---------|
| `uuid` | UUID v1-v5 | `550e8400-e29b-41d4-a716-446655440000` |
| `email` | Email address | `user@example.com` |
| `ipv4` | IPv4 address | `192.168.1.1` |
| `ipv6` | IPv6 address (full form) | `2001:0db8:85a3:0000:0000:8a2e:0370:7334` |
| `date-time` | ISO 8601 date-time | `2024-01-15T10:30:00Z` |
| `date` | ISO 8601 date | `2024-01-15` |
| `time` | ISO 8601 time | `10:30:00Z` |
| `duration` | ISO 8601 duration | `P1Y2M3DT4H5M6S` |
| `uri` | URI with scheme | `https://example.com/path` |
| `json` | Embedded JSON | `{"key": "value"}` |

Formats are checked in priority order (most specific first). A field reports
at most one format.

## JSON Schema Format

When invoked with `--output-format json-schema`, autoschema produces a
standard JSON Schema (Draft 2020-12) document.

### Structure

```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "$defs": {
    "user": { ... },
    "org": { ... }
  },
  "oneOf": [
    { "$ref": "#/$defs/user" },
    { "$ref": "#/$defs/org" }
  ]
}
```

When a discriminator was detected, types are named by their discriminator
value. Otherwise they receive generated names like `type_0`, `type_1`.

For a single root type, the top level is a direct schema (no `oneOf`).

### Type Mapping

autoschema types map to JSON Schema as follows:

| autoschema | JSON Schema |
|------------|-------------|
| `"string"` | `{ "type": "string" }` |
| `"integer"` | `{ "type": "integer" }` |
| `"number"` | `{ "type": "number" }` |
| `"boolean"` | `{ "type": "boolean" }` |
| `"null"` | `{ "type": "null" }` |
| `"array"` | `{ "type": "array", "items": ... }` |
| object ref | `{ "$ref": "#/$defs/name" }` |

### Constraints

The JSON Schema output includes constraints derived from the statistical
analysis:

- String `min_length` / `max_length` become `minLength` / `maxLength`
- Number `min` / `max` become `minimum` / `maximum`
- Constant fields (1 unique value) use `const`
- Detected `format` is included directly (e.g., `"format": "email"`)
- Fields above the required threshold are listed in `required`

### Extension Properties

By default, `x-autoschema` extensions are included on each type:

```json
"x-autoschema": {
  "confidence": 1.0,
  "contexts": ["root"],
  "count": 2000,
  "discriminator": { "field": "type", "value": "user" }
}
```

And at the top level:

```json
"x-autoschema-meta": {
  "input_format": "ndjson",
  "total_records": 4000
},
"x-autoschema-discriminator": {
  "propertyName": "type"
}
```

Use `--json-schema-no-extensions` to omit these.

## Reading the Output Programmatically

### Iterating types

```python
import json

schema = json.load(open("schema.json"))

for i, t in enumerate(schema["types"]):
    disc = t["discriminator"]
    label = f'{disc["field"]}={disc["value"]}' if disc else f"type_{i}"
    print(f"Type {i} ({label}): {t['count']} objects")
    for name, field in t["fields"].items():
        print(f"  {name}: {field.get('type', field.get('types'))}")
```

### Following type references

```python
def resolve_type(ref, types):
    """Resolve a type reference to a label."""
    if isinstance(ref, int):
        t = types[ref]
        d = t.get("discriminator")
        return f'{d["field"]}={d["value"]}' if d else f"type_{ref}"
    return ref  # primitive like "string", "integer"

# Example: resolve an array's element type
field = schema["types"][0]["fields"]["orders"]
if field["type"] == "array":
    elem = field.get("element_type") or field.get("element_types")
    if isinstance(elem, int):
        print(f"Array of {resolve_type(elem, schema['types'])}")
```

### Extracting categorical fields

```python
for t in schema["types"]:
    for name, field in t["fields"].items():
        if "value_distribution" in field:
            print(f"{name}: {list(field['value_distribution'].keys())}")
```
