# CLI Reference

```
autoschema [OPTIONS] [file]
```

Analyzes JSON/NDJSON data and reports its structure, types, and statistics.

Reads from a file if given a path, or from stdin if no file is specified.
Output goes to stdout. Progress messages and timing go to stderr.

## Input

| Option | Default | Description |
|--------|---------|-------------|
| `file` | stdin | Input JSON or NDJSON file path |

autoschema auto-detects the input format:

- **NDJSON** -- one JSON value per line, each treated as a record
- **JSON array** -- a top-level `[...]` where each element is a record
- **Single object** -- a top-level `{...}` treated as one record

Lenient parsing handles BOM markers, `//` and `/* */` comments, and trailing
commas when strict parsing fails.

## Output Control

| Option | Default | Description |
|--------|---------|-------------|
| `--output-format FORMAT` | `autoschema` | Output format: `autoschema` or `json-schema` |
| `--compact` | off | Compact JSON output (no indentation) |
| `-q, --quiet` | off | Suppress progress output on stderr |
| `--timing` | off | Print JSON timing summary to stderr |

### Examples

Write compact output to a file:

```bash
autoschema data.ndjson --compact -q > schema.json
```

Time each pipeline phase:

```bash
autoschema data.ndjson --timing -q 2>timing.json >schema.json
```

The timing output is a JSON object on stderr with wall-clock and CPU time for
each phase (read, analyze, cluster, refine, stats, serialize):

```json
{
  "phases": {
    "read":      { "wall": 0.45, "cpu": 0.44 },
    "analyze":   { "wall": 0.12, "cpu": 0.12 },
    "cluster":   { "wall": 0.08, "cpu": 0.08 },
    "refine":    { "wall": 0.01, "cpu": 0.01 },
    "stats":     { "wall": 0.15, "cpu": 0.28 },
    "serialize": { "wall": 0.05, "cpu": 0.05 }
  },
  "total": { "wall": 0.86, "cpu": 0.98 }
}
```

## Clustering Options

These control how autoschema groups objects into distinct types.

| Option | Default | Description |
|--------|---------|-------------|
| `--jaccard-threshold FLOAT` | `0.8` | Jaccard similarity threshold for clustering (0.0-1.0) |
| `--equivalence-threshold FLOAT` | `0.9` | Jaccard threshold for cross-context type merging (0.0-1.0) |

The **jaccard threshold** controls how similar two objects' field sets must be
to belong to the same type. Lower values merge more aggressively (fewer types);
higher values split more (more types).

The **equivalence threshold** controls when types discovered at different tree
locations are considered the same type and merged. This is typically set higher
than the jaccard threshold.

### Examples

Strict clustering (split on small field differences):

```bash
autoschema data.ndjson --jaccard-threshold 0.95
```

Loose clustering (merge unless fields are very different):

```bash
autoschema data.ndjson --jaccard-threshold 0.5
```

## Discriminator Detection

These control how autoschema identifies fields that distinguish between types
(like a `type` or `kind` field).

| Option | Default | Description |
|--------|---------|-------------|
| `--discriminator-min-presence FLOAT` | `0.95` | Min field presence for discriminator detection (0.0-1.0) |
| `--discriminator-min-distinctness FLOAT` | `0.15` | Min partition distinctness for discriminator detection (0.0-1.0) |
| `--discriminator-max-cardinality UINT` | `50` | Max unique values for discriminator field detection |

A field qualifies as a discriminator candidate if it is present in at least
`min-presence` fraction of objects, is a string with at most
`max-cardinality` unique values, and its values partition objects into groups
with field-set distinctness above `min-distinctness`.

### Examples

Require the discriminator field to be present in every record:

```bash
autoschema data.ndjson --discriminator-min-presence 1.0
```

## Cardinality and Sampling

These control how string fields are classified (categorical vs. free-form) and
how many sample values are included in the output.

| Option | Default | Description |
|--------|---------|-------------|
| `--cardinality-threshold UINT` | `50` | Max unique values for categorical classification |
| `--categorical-ratio FLOAT` | `0.05` | Max unique/total ratio for categorical classification (0.0-1.0) |
| `--sample-count UINT` | `10` | Max sample values to include in output |
| `--max-string-values UINT` | `10000` | Max unique string values to track per field |

A string field is classified as **categorical** (and gets a full
`value_distribution` in the output) when it has at most `cardinality-threshold`
unique values AND its unique-to-total ratio is below `categorical-ratio`.
Otherwise it is classified as free-form and gets only `sample_values`.

### Examples

Treat fields with up to 100 unique values as categorical:

```bash
autoschema data.ndjson --cardinality-threshold 100
```

Include more sample values in the output:

```bash
autoschema data.ndjson --sample-count 25
```

## String Handling

| Option | Default | Description |
|--------|---------|-------------|
| `--max-string-length UINT` | `0` (unlimited) | Truncate string values longer than this during collection |

When set to a non-zero value, string values longer than the limit are truncated
at the collection boundary. This reduces memory usage for datasets with very
long string fields (e.g., base64 blobs, HTML content). Truncation happens
before format detection and statistics, so detected formats and string lengths
reflect the truncated values.

### Examples

Truncate strings longer than 200 characters:

```bash
autoschema data.ndjson --max-string-length 200
```

## Depth Limit

| Option | Default | Description |
|--------|---------|-------------|
| `--max-depth UINT` | `64` | Max recursion depth for JSON tree analysis |

Limits how deep the recursive tree walk goes. Prevents excessive memory usage
on deeply nested or recursive structures. Objects beyond this depth are still
counted but not analyzed.

## JSON Schema Options

These options apply only when `--output-format json-schema` is used.

| Option | Default | Description |
|--------|---------|-------------|
| `--json-schema-required-threshold FLOAT` | `0.95` | Min presence for required fields (0.0-1.0) |
| `--json-schema-no-extensions` | off | Omit `x-autoschema` extension properties |
| `--json-schema-no-additional-properties` | off | Set `additionalProperties: false` |

The **required threshold** controls which fields are marked as `required` in
the JSON Schema output. Fields with presence at or above this threshold are
required; fields below it are optional.

By default, autoschema includes `x-autoschema` extension properties with
metadata like discriminators, contexts, and observation counts. Use
`--json-schema-no-extensions` for a clean JSON Schema without extensions.

### Examples

Generate strict JSON Schema (no extra properties, fields required only at 100%):

```bash
autoschema data.ndjson \
  --output-format json-schema \
  --json-schema-required-threshold 1.0 \
  --json-schema-no-additional-properties \
  --json-schema-no-extensions
```

## General

| Option | Description |
|--------|-------------|
| `-h, --help` | Print help message and exit |
| `--version` | Print version and exit |
