# autoschema

Point it at any JSON file and it tells you what's inside. Not just types:
variants, discriminators, value distributions, format detection, and
statistical profiles. Everything you need to build viewers, parsers, and tools
for unknown data.

Most schema-inference tools produce a flat union of all fields. autoschema
discovers that your 45,000 records contain 3 distinct object types
distinguished by a `kind` field, that the `email` field is always a valid
email, that `status` has exactly 5 values, and that the nested `line_items[]`
array contains its own 2 subtypes.

## Features

- **Variant detection** -- discovers distinct object types via Jaccard
  clustering and discriminator field analysis
- **Recursive analysis** -- nested arrays of objects get the same full
  treatment as top-level records
- **Format detection** -- UUID, email, date-time, date, time, IPv4, IPv6,
  URI, duration, and JSON-in-string
- **Statistical profiles** -- cardinality, value distributions, min/max/mean,
  presence rates, string lengths
- **Two output formats** -- autoschema (rich, machine-readable) and JSON
  Schema (standard, compatible)
- **Flexible input** -- NDJSON, JSON arrays, single objects, with lenient
  parsing for comments and trailing commas
- **Fast** -- analyzes 43,000 records (21 MB) in under 1 second

## Install

autoschema is built from source with CMake. Requires a C++20 compiler (GCC
10+, Clang 12+). All dependencies are fetched automatically.

```bash
git clone https://github.com/youruser/autoschema.git
cd autoschema
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The binary is at `./build/autoschema`.

## Quick Start

### Analyze an NDJSON file

```bash
autoschema data.ndjson
```

### Pipe from stdin

```bash
cat records.json | autoschema
```

### Analyze with JSON Schema output

```bash
autoschema data.ndjson --output-format json-schema
```

### Compact output for piping

```bash
autoschema data.ndjson --compact -q | jq '.types | length'
```

## Example

Given this NDJSON input with mixed record types:

```json
{"type":"user","id":"u-001","name":"Alice","email":"alice@example.com","age":30}
{"type":"user","id":"u-002","name":"Bob","email":"bob@example.com","age":25}
{"type":"org","id":"o-001","name":"Acme Corp","tax_id":"12-3456789","employee_count":500}
{"type":"org","id":"o-002","name":"Widgets Inc","tax_id":"98-7654321","employee_count":50}
```

autoschema discovers two distinct types, each with a discriminator:

```json
{
  "meta": {
    "input_format": "ndjson",
    "total_records": 4
  },
  "root": {
    "count": 4,
    "types": [
      { "frequency": 0.5, "type": 0 },
      { "frequency": 0.5, "type": 1 }
    ]
  },
  "types": [
    {
      "contexts": ["root"],
      "count": 2,
      "discriminator": { "field": "type", "value": "org" },
      "fields": {
        "employee_count": {
          "count": 2, "is_integer": true,
          "max": 500, "mean": 275.0, "min": 50,
          "presence": 1.0, "type": "integer", "unique_values": 2
        },
        "name": {
          "count": 2, "max_length": 11, "min_length": 9,
          "presence": 1.0, "type": "string", "unique_values": 2,
          "sample_values": ["Acme Corp", "Widgets Inc"]
        },
        "tax_id": {
          "count": 2, "max_length": 10, "min_length": 10,
          "presence": 1.0, "type": "string", "unique_values": 2,
          "sample_values": ["12-3456789", "98-7654321"]
        }
      }
    },
    {
      "contexts": ["root"],
      "count": 2,
      "discriminator": { "field": "type", "value": "user" },
      "fields": {
        "age": {
          "count": 2, "is_integer": true,
          "max": 30, "mean": 27.5, "min": 25,
          "presence": 1.0, "type": "integer", "unique_values": 2
        },
        "email": {
          "count": 2, "format": "email",
          "presence": 1.0, "type": "string", "unique_values": 2,
          "sample_values": ["alice@example.com", "bob@example.com"]
        },
        "name": {
          "count": 2,
          "presence": 1.0, "type": "string", "unique_values": 2,
          "sample_values": ["Alice", "Bob"]
        }
      }
    }
  ]
}
```

The tool found two types (`org` and `user`), identified `type` as the
discriminator field, detected `email` format on the email field, and computed
statistics for every field. Some fields are abbreviated above for readability
-- the actual output includes all fields and full statistics.

## Nested Data

autoschema analyzes nested structures recursively. Arrays of objects get their
own variant detection, and types reference each other by index:

```bash
echo '{"user":"alice","orders":[{"id":1,"items":["pen","book"]},{"id":2,"items":["laptop"]}]}
{"user":"bob","orders":[{"id":3,"items":["desk","chair","lamp"]}]}' | autoschema -q
```

The output discovers two types: a root type (index 0) with an `orders` array
field, and an order type (index 1) at context `root.orders[]`. The root type's
`orders` field references type 1 via `"element_type": 1`.

## Output Formats

### autoschema (default)

A rich, custom JSON format designed for maximum expressiveness. Includes
variant detection, discriminators, value distributions, format detection,
and full statistical profiles. See the [output format guide](docs/output-format.md)
for complete documentation.

### JSON Schema

Standard JSON Schema (Draft 2020-12) output, suitable for validation tooling:

```bash
autoschema data.ndjson --output-format json-schema
```

When discriminators are detected, types are named by their discriminator value
and referenced via `$defs`. autoschema-specific metadata is included in
`x-autoschema` extension properties (disable with `--json-schema-no-extensions`).

## Documentation

- [CLI Reference](docs/cli-reference.md) -- every flag and option with examples
- [Output Format Guide](docs/output-format.md) -- how to read and consume autoschema output
- [Design Document](docs/plans/2026-02-11-autoschema-design.md) -- architecture and algorithms

## How It Works

autoschema runs a four-pass analysis pipeline:

1. **Collect** -- parse input and walk the data tree recursively, accumulating
   observations (field presence, scalar values, array lengths) at every node
2. **Cluster** -- at each node with objects, detect distinct types via
   field-set Jaccard similarity and discriminator detection
3. **Refine** -- compare types across tree locations, merge structural
   duplicates, resolve cross-context references
4. **Profile** -- compute per-type, per-field statistics, detect string
   formats, classify cardinality

## License

"talk to me"
