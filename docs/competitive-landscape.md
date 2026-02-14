# autoschema: Competitive Landscape

A survey of tools that overlap with autoschema's capabilities — JSON schema inference, data profiling, variant detection, and type generation. Tools are grouped by category, with autoschema's differentiators noted at the end.

---

## 1. Direct Competitors: JSON Schema Inference from Data

These tools take JSON input and produce a schema describing its structure. This is autoschema's core function.

### 1.1 GenSON (Python)

- **Repository:** [github.com/wolverdude/GenSON](https://github.com/wolverdude/GenSON)
- **Language:** Python
- **License:** MIT
- **What it does:** Takes JSON objects and generates JSON Schema documents describing them. Its core differentiator is *schema merging*: feed it any number of JSON objects and it produces a single unified schema. Uses a `SchemaBuilder` class that can be loaded incrementally.
- **Strengths:** Simple API, incremental merging, well-maintained, good Python ecosystem integration.
- **Limitations:** No variant/cluster detection — all objects at the same location are merged into one type. No statistical profiling (no presence rates, cardinality, format detection, value distributions). No performance optimization for large files. Pure schema shape, no analytics.
- **Related:** [genson-rs](https://github.com/junyu-w/genson-rs) is a Rust rewrite claiming 25-75x faster performance. [genson-cli](https://crates.io/crates/genson-cli) provides a CLI wrapper with NDJSON support.

### 1.2 quicktype

- **Website:** [quicktype.io](https://quicktype.io/)
- **Repository:** [github.com/glideapps/quicktype](https://github.com/glideapps/quicktype)
- **Language:** TypeScript
- **License:** Apache 2.0
- **What it does:** Generates strongly-typed models and serializers from JSON, JSON Schema, TypeScript, and GraphQL. Supports output in 20+ languages including TypeScript, Python, Go, Java, C#, C++, Swift, Kotlin, Rust, Ruby, and more. Web app works offline.
- **Strengths:** Widest language output support of any tool. Handles union types (produces `oneOf`-style types when data has mixed shapes). Well-known, active community. Can work from JSON Schema as input (not just raw JSON).
- **Limitations:** No statistical profiling — infers types but not distributions, cardinality, or format. No variant detection via clustering; union types are detected but not discriminators or field-set similarity grouping. Not designed for large-file analysis; processes examples, not datasets. No presence rates, no value sampling, no numeric ranges.

### 1.3 json-schema-inferrer (Java)

- **Repository:** [github.com/saasquatch/json-schema-inferrer](https://github.com/saasquatch/json-schema-inferrer)
- **Language:** Java
- **License:** Apache 2.0
- **What it does:** Java library for inferring JSON Schema from sample JSON documents. Supports multiple JSON Schema draft versions. Has built-in format inference (email, IP, datetime) via Commons Validator. Configurable required-field policies, additional-properties handling, and enum extraction.
- **Strengths:** Good format inference, configurable output, supports multiple schema drafts, well-tested.
- **Limitations:** Library only (no CLI). No statistical profiling. No variant detection. No streaming or large-file support.

### 1.4 jtd-infer (Rust)

- **Repository:** [github.com/jsontypedef/json-typedef-infer](https://github.com/jsontypedef/json-typedef-infer)
- **Language:** Rust
- **License:** MIT
- **What it does:** CLI tool that generates [JSON Type Definition](https://jsontypedef.com/) (RFC 8927) schemas from example data. Reads a sequence of JSON messages (one per line) and outputs a JTD schema. Supports hints for enums, discriminators, and values.
- **Strengths:** Fast (Rust). Produces JTD instead of JSON Schema — JTD is simpler and designed for code generation. Companion `jtd-codegen` generates code in 10+ languages from JTD schemas. Discriminator hints can model tagged unions.
- **Limitations:** Discriminators must be explicitly hinted (`--discriminator-hint`), not auto-detected. No statistical profiling. No clustering or automatic variant detection. JTD is less widely adopted than JSON Schema.
- **Related:** [jtd-codegen](https://github.com/jsontypedef/json-typedef-codegen) generates code from JTD schemas. [jtd-infer-go](https://github.com/bombsimon/jtd-infer-go) is a Go port.

### 1.5 @jsonhero/schema-infer (TypeScript)

- **Repository:** [github.com/triggerdotdev/schema-infer](https://github.com/triggerdotdev/schema-infer)
- **Language:** TypeScript
- **License:** MIT
- **What it does:** Infers JSON Schema (Draft 2020-12) from example JSON. Powers the schema inference in [JSON Hero](https://jsonhero.io/), an open-source web-based JSON explorer. Supports most string formats (dates, URIs, emails, UUIDs, IP addresses). Handles nullable values and required/optional properties. Supports snapshottable inference sessions.
- **Strengths:** Modern JSON Schema draft. Good format detection. Powers a polished visual tool (JSON Hero). Snapshot/restore for incremental inference.
- **Limitations:** JavaScript library, no CLI. No variant detection. No statistical profiling. Designed for single-document exploration, not bulk analysis.

### 1.6 JSONDiscoverer (Java)

- **Repository:** [github.com/SOM-Research/jsonDiscoverer](https://github.com/SOM-Research/jsonDiscoverer)
- **Language:** Java (servlet + AngularJS frontend)
- **License:** EPL 1.0
- **What it does:** Discovers and visualizes the implicit schema of JSON documents. Three modes: *simple discovery* (single service), *advanced discovery* (multi-API global schema), and *composer* (finds composition links between APIs — common concepts and attributes across services). Published as an academic paper in Knowledge-Based Systems (2016).
- **Strengths:** Unique composition detection across APIs. Visual schema output. Academic rigor.
- **Limitations:** Research prototype, not actively maintained. Java servlet deployment. No statistical profiling, no variant detection, no CLI.

### 1.7 Smaller CLI Tools (Rust/Python)

Several smaller tools exist in this space:

| Tool | Language | Notes |
|------|----------|-------|
| [infers-jsonschema](https://crates.io/crates/infers-jsonschema) | Rust | Minimal CLI, reads stdin |
| [json-schema-generator](https://crates.io/crates/json-schema-generator) | Rust | CLI tool, basic inference |
| [drivel](https://crates.io/crates/drivel) | Rust | Infers schema, then generates synthetic data |
| [jsonschema-infer-tool](https://github.com/edgarrmondragon/jsonschema-infer-tool) | Python | CLI wrapper around jsonschema-infer library |

These are generally minimal — they infer types but offer no profiling, no clustering, no format detection.

### 1.8 Online Generators

Several web tools offer JSON-to-schema conversion:

| Tool | URL | Notes |
|------|-----|-------|
| jsonschema.net | [jsonschema.net](https://jsonschema.net/) | Interactive web editor, infers enums, min/max, required. No profiling. |
| Liquid Technologies | [liquid-technologies.com](https://www.liquid-technologies.com/online-json-to-schema-converter) | Free online converter + commercial desktop editor ($150+). Visual schema editor, documentation generation. |
| jsonvalidator.dev | [jsonvalidator.dev/toschema](https://jsonvalidator.dev/toschema) | Online converter with Draft-07 output. |

None of these handle large datasets, variant detection, or statistical profiling.

---

## 2. Data Profiling Tools

These tools analyze datasets to produce statistical summaries. They overlap with autoschema's statistics pass but typically operate on tabular data rather than nested JSON.

### 2.1 Capital One DataProfiler (Python)

- **Repository:** [github.com/capitalone/DataProfiler](https://github.com/capitalone/DataProfiler)
- **Language:** Python
- **License:** Apache 2.0
- **What it does:** Extracts schema, statistics, and entities from datasets. Supports CSV, JSON, Avro, Parquet, text, and pandas DataFrames. Generates per-column statistics (type inference, distributions, null rates, unique counts). Includes pre-trained deep learning models for sensitive data detection (PII: SSN, credit card, phone, email, address).
- **Strengths:** PII/sensitive data detection (unique capability). Rich statistics. Multiple format support. Well-maintained by Capital One. Integrates with Great Expectations.
- **Limitations:** Tabular focus — flattens nested JSON. No variant detection or clustering. No schema output (profiles, doesn't generate schemas). Python-only, not a CLI tool for quick analysis.

### 2.2 ydata-profiling (formerly pandas-profiling) (Python)

- **Repository:** [github.com/ydataai/ydata-profiling](https://github.com/ydataai/ydata-profiling)
- **Language:** Python
- **License:** MIT
- **What it does:** One-line profiling for Pandas and Spark DataFrames. Generates HTML reports with descriptive statistics (mean, median, mode), histograms, correlations, missing data analysis, and time-series statistics. Exports to HTML, JSON, or Jupyter widget.
- **Strengths:** Beautiful HTML reports. Correlation analysis. Missing data visualization. Spark support for scale. Widely used (34K+ GitHub stars).
- **Limitations:** Tabular data only. Cannot handle deeply nested JSON structures natively. No schema inference — profiles columns, not types. No variant detection. Requires loading data into a DataFrame first.

### 2.3 Great Expectations (Python)

- **Repository:** [github.com/great-expectations/great_expectations](https://github.com/great-expectations/great_expectations)
- **Language:** Python
- **License:** Apache 2.0
- **What it does:** Data quality platform. Defines "expectations" (assertions about data) and validates data against them. Auto-profiling generates expectation suites from data. Can create expectations from existing JSON Schema files. Supports many data sources (databases, files, cloud storage).
- **Strengths:** Production-grade data validation. Huge ecosystem. CI/CD integration. Documentation generation. Community.
- **Limitations:** Validation-focused, not discovery-focused. JSON Schema profiler assumes tabular structure. No nested JSON analysis, no variant detection, no type clustering. Heavy framework — not a quick CLI tool.

### 2.4 Soda Core (Python)

- **Repository:** [github.com/sodadata/soda-core](https://github.com/sodadata/soda-core)
- **Language:** Python
- **License:** Apache 2.0
- **What it does:** Data quality engine using YAML-defined data contracts. 50+ built-in checks for schema validation, freshness, volume, and distributions. Connects to Postgres, Snowflake, BigQuery, Databricks, DuckDB, and more.
- **Strengths:** Clean YAML DSL for checks. Multi-platform. CI/CD friendly. Schema contracts.
- **Limitations:** Validates against known schemas, doesn't discover unknown ones. Database-centric (not a file analyzer). No JSON structure analysis, no variant detection.

### 2.5 Frictionless Data Framework (Python)

- **Repository:** [github.com/frictionlessdata/frictionless-py](https://github.com/frictionlessdata/frictionless-py)
- **Language:** Python
- **License:** MIT
- **What it does:** Describes, extracts, validates, and transforms tabular data. `describe()` function infers schema from data samples. Supports CSV, JSON, Excel, and more. Outputs Table Schema (a Frictionless standard). Includes data validation and transformation pipelines.
- **Strengths:** Standards-based (Table Schema, Data Package). Schema inference for multiple formats. Validation and transformation built in.
- **Limitations:** Tabular focus (JSON treated as flat tables). No nested structure analysis. No variant detection or clustering. No rich statistical profiling beyond basic type inference.

---

## 3. MongoDB Schema Analyzers

MongoDB's schemaless document model creates a need for tools that discover the implicit schema — the closest existing use case to autoschema's variant detection.

### 3.1 MongoDB Compass (Schema Tab)

- **Website:** [mongodb.com/products/tools/compass](https://www.mongodb.com/products/tools/compass)
- **License:** SSPL (free to use)
- **What it does:** Official MongoDB GUI. Schema tab samples up to 1000 documents and displays per-field metadata: data types, percentage breakdowns for mixed types, value ranges, and frequency distributions. Visualizes dates, numbers, strings with charts. Detects fields with multiple types and shows percentage breakdown.
- **Strengths:** Best-in-class visualization for document schema. Mixed-type percentage breakdowns. Visual histograms. Built into the official tool.
- **Limitations:** MongoDB-only. Samples 1000 documents (not exhaustive). No clustering or variant detection — fields shown individually, not grouped by type. No exported schema, no CLI. Not applicable to JSON files.

### 3.2 mongodb-schema (Node.js)

- **Repository:** [github.com/mongodb-js/mongodb-schema](https://github.com/mongodb-js/mongodb-schema)
- **Language:** JavaScript/Node.js
- **License:** Apache 2.0
- **What it does:** Infers a probabilistic schema for a MongoDB collection. CLI and programmatic API. As of v6.1.0, includes "Semantic Type Detection" for domain-specific type identification. Powers MongoDB Compass's schema tab.
- **Strengths:** Probabilistic schema (presence rates per field). Semantic type detection. Powers the official MongoDB tool.
- **Limitations:** MongoDB-only (queries collections, not files). No clustering or variant detection. No rich statistics beyond type frequencies.

### 3.3 Variety (JavaScript)

- **Repository:** [github.com/variety/variety](https://github.com/variety/variety)
- **Language:** JavaScript (MongoDB shell script)
- **License:** MIT
- **What it does:** Lightweight MongoDB schema analyzer. Reports per-key statistics: data types, occurrence counts, and percentage of documents containing each key. ASCII table output or JSON.
- **Strengths:** Dead simple. Shows field presence percentages — the closest any pre-autoschema tool gets to presence-rate analysis. Multi-collection support.
- **Limitations:** MongoDB-only. No clustering, no format detection, no value distributions. Not maintained actively.

### 3.4 mongoeye (Go)

- **Repository:** [github.com/mongoeye/mongoeye](https://github.com/mongoeye/mongoeye)
- **Language:** Go
- **License:** GPL-3.0
- **What it does:** Schema and data analyzer for MongoDB. Rich statistics: value/length min/max/avg, histograms (value, length, weekday, hour), most frequent values, unique counts. Can run analysis locally or via MongoDB aggregation framework. JSON and YAML output.
- **Strengths:** Richest statistical output of any MongoDB analyzer. Histograms. Most-frequent-value tracking. Server-side aggregation option.
- **Limitations:** MongoDB-only. No clustering or variant detection. GPL license. Appears unmaintained (last release 2017).

### 3.5 pymongo-schema (Python)

- **Repository:** [github.com/pajachiet/pymongo-schema](https://github.com/pajachiet/pymongo-schema)
- **Language:** Python
- **License:** GPL-3.0
- **What it does:** Extracts MongoDB collection schemas. Reports field names, document counts, presence percentages, and type counts. Includes `compare` function for schema diffing between collections. Can map MongoDB schema to relational (SQL) model.
- **Strengths:** Schema comparison/diffing. SQL mapping. Presence percentages.
- **Limitations:** MongoDB-only. No clustering. GPL license.

### 3.6 Studio 3T Schema Explorer (Commercial)

- **Website:** [studio3t.com](https://studio3t.com/)
- **License:** Commercial (free Community Edition available)
- **What it does:** Commercial MongoDB GUI. Schema Explorer discovers schema across documents, shows per-field statistics with visual charts (histograms for numbers, date distributions by hour/day/month, string length analysis). Exports analysis to Word or CSV. Also includes data comparison/sync, query profiling, and SQL migration tools.
- **Strengths:** Polished visualization. Export to documentation. Commercial support.
- **Limitations:** MongoDB-only. Commercial pricing. No variant detection or clustering. GUI only, no CLI automation.

---

## 4. Platform-Embedded Schema Inference

Large data platforms include schema inference as a built-in feature, typically as part of their data ingestion or catalog pipeline.

### 4.1 Apache Spark / Databricks Auto Loader

- **What it does:** Spark's JSON reader infers schemas automatically from JSON files. Databricks Auto Loader extends this with schema evolution detection (new columns trigger stream restarts with updated schemas). `from_json` function can infer schemas including nested JSON objects.
- **How it compares:** Infers column types for DataFrames. By default infers all JSON fields as strings unless `inferColumnTypes` is enabled. No variant detection, no statistical profiling, no format detection. Designed for ETL ingestion, not analysis.

### 4.2 Snowflake INFER_SCHEMA

- **What it does:** SQL function that detects schemas from staged semi-structured files (JSON, Parquet, Avro, ORC, CSV). Returns column names, data types, nullability, and column order. Can feed directly into `CREATE TABLE ... USING TEMPLATE`.
- **How it compares:** Schema inference for data loading, not analysis. No variant detection, no statistics, no format detection. Reads first 1 MB of files. Snowflake-specific.

### 4.3 AWS Glue Crawlers

- **What it does:** Automatically scans data sources (S3, databases) and extracts metadata into the Glue Data Catalog. Built-in classifiers recognize JSON, CSV, Avro, and other formats. Infers schemas by reading the first 1 MB of files. Supports schema evolution detection.
- **How it compares:** Data catalog population, not analysis. No statistics, no variant detection. Limited to schema shape inference. AWS-specific.

### 4.4 Confluent Schema Registry

- **What it does:** Manages schemas for Kafka topics. Can retroactively infer JSON Schema from existing topics by sampling up to 10 messages from the topic tail. Automatic schema registration during serialization.
- **How it compares:** Samples only 10 messages (by design, for fast UI response). No statistics, no variant detection. Schema management, not analysis. Kafka-specific.

### 4.5 Airbyte Connector Builder

- **What it does:** Analyzes test records from connectors and generates "detected schemas" for streams. Auto-imports detected schema into declared schema on each test read. Normalizes raw JSON blobs into structured tables via custom dbt projects.
- **How it compares:** ELT tool with schema detection as a feature, not a standalone analyzer. No variant detection, no profiling.

---

## 5. Data Contract and API Schema Tools

These tools manage schemas as contracts between data producers and consumers. Schema inference is sometimes a feature, but the focus is on governance and validation.

### 5.1 datacontract CLI (Python)

- **Repository:** [github.com/datacontract/datacontract-cli](https://github.com/datacontract/datacontract-cli)
- **Language:** Python
- **License:** MIT
- **What it does:** CLI tool for working with data contracts (Open Data Contract Standard). Lints contracts, tests data quality against contracts, imports schemas from Iceberg/CSV/JSON, exports to multiple formats. Supports NDJSON.
- **How it compares:** Contract management, not discovery. Import/export schemas but limited inference from raw data. No variant detection, no statistical profiling.

### 5.2 Optic

- **Repository:** [github.com/opticdev/optic](https://github.com/opticdev/optic)
- **Language:** TypeScript
- **License:** MIT
- **What it does:** OpenAPI linting, diffing, and testing. Detects breaking changes between API versions. Can generate OpenAPI specs from HTTP traffic (proxy-based). Schema drift detection for APIs already in production.
- **How it compares:** API-contract focused, not data analysis. Diff/drift detection is analogous to autoschema's planned schema diff feature, but operates on OpenAPI specs, not raw data. Traffic-to-spec generation is a form of inference but operates on HTTP requests/responses, not JSON files.

### 5.3 oasdiff (Go)

- **Repository:** [github.com/oasdiff/oasdiff](https://github.com/oasdiff/oasdiff)
- **Language:** Go
- **License:** Apache 2.0
- **What it does:** Compares two OpenAPI specs and reports differences, including breaking changes. CLI and Go library.
- **How it compares:** Schema diffing for OpenAPI, not raw data. Relevant as prior art for autoschema's planned diff feature.

### 5.4 Singer / Meltano Taps

- **Website:** [hub.meltano.com/singer/spec](https://hub.meltano.com/singer/spec/)
- **What it does:** Singer taps implement automatic schema discovery: they emit a "catalog" of streams with JSON Schema descriptions inferred from data sources. `singer-infer-schema` is a separate utility that infers schema from tap output.
- **How it compares:** ELT ecosystem. Schema inference is a means to catalog generation, not analysis. Individual taps do their own inference (some sample 1000 records). No statistics, no clustering.

---

## 6. Type Generation Tools (JSON -> Code)

These tools generate language-specific type definitions from JSON or JSON Schema. They overlap with autoschema's planned TypeScript/Zod/Pydantic output formats.

### 6.1 quicktype (repeated from 1.2)

The dominant tool here. Generates types in 20+ languages from JSON, JSON Schema, TypeScript, or GraphQL input. Can infer union types from multiple JSON examples.

### 6.2 json-schema-to-zod (TypeScript)

- **Repository:** [github.com/dmitryrechkin/json-schema-to-zod](https://github.com/dmitryrechkin/json-schema-to-zod)
- **What it does:** Converts JSON Schema to Zod validation schemas.
- **How it compares:** Takes JSON Schema as input (which autoschema can produce), generates Zod output. Could be used downstream of autoschema's `--output-format json-schema`.

### 6.3 typify (Rust)

- **Repository:** [github.com/oxidecomputer/typify](https://github.com/oxidecomputer/typify)
- **What it does:** Compiles JSON Schema into idiomatic Rust types.
- **How it compares:** JSON Schema consumer, not producer. Complementary to autoschema.

### 6.4 ts-to-zod / zod-to-ts (TypeScript)

- **Repositories:** [ts-to-zod](https://www.npmjs.com/package/ts-to-zod), [zod-to-ts](https://github.com/sachinraja/zod-to-ts)
- **What they do:** Bidirectional conversion between TypeScript types and Zod schemas.
- **How they compare:** Downstream of type inference. Could consume quicktype or autoschema output.

---

## 7. Commercial / Enterprise Tools

### 7.1 Hackolade (Commercial)

- **Website:** [hackolade.com](https://hackolade.com/)
- **License:** Commercial (free trial)
- **What it does:** Visual data modeling for NoSQL databases and REST APIs. Performs *probabilistic schema inference* from MongoDB, Couchbase, Elasticsearch, and other NoSQL stores via statistical sampling. Generates ERDs for JSON hierarchical structures with nested objects and arrays. Outputs JSON Schema, sample documents, Mongoose schemas, HTML/Markdown/PDF documentation.
- **Strengths:** Most sophisticated visual modeling for document databases. Handles polymorphism and JSON hierarchy natively. Multi-database support. Documentation generation.
- **Limitations:** Commercial, not cheap. GUI-focused, no CLI automation. Inference targets databases, not raw JSON files. No statistical profiling beyond schema shape.

### 7.2 Liquid Technologies Liquid Studio (Commercial)

- **Website:** [liquid-technologies.com](https://www.liquid-technologies.com/)
- **License:** Commercial (from ~$150, free Community Edition)
- **What it does:** XML/JSON editor and schema tools. Generates JSON Schema from sample JSON documents. Visual JSON Schema editor with documentation generation (HTML/PDF). Sample document generation from schemas.
- **Strengths:** Visual editor. Documentation generation. Reasonable pricing.
- **Limitations:** Schema generation only (no profiling). GUI tool, no bulk analysis. No variant detection.

### 7.3 Talend Data Fabric / Qlik (Commercial)

- **Website:** [talend.com](https://www.talend.com/)
- **License:** Commercial (Talend Open Studio was discontinued January 2024)
- **What it does:** Enterprise data integration and quality platform. Data profiling generates per-column statistics, pattern analysis, anomaly detection, and quality metrics. Supports JSON among many formats.
- **Strengths:** Enterprise-grade. Rich profiling. Integration with ETL pipelines.
- **Limitations:** Tabular focus. JSON flattened to columns. No variant detection or JSON-specific analysis. Enterprise pricing. The open-source edition no longer exists.

### 7.4 Monte Carlo (Commercial)

- **Website:** [montecarlodata.com](https://www.montecarlodata.com/)
- **License:** Commercial
- **What it does:** Data observability platform. Automated monitoring of freshness, volume, schema, and distribution. Detects data downtime and pipeline failures. Schema change detection across data warehouse tables.
- **How it compares:** Schema monitoring (drift/changes over time), not schema discovery from raw data. Operates on data warehouses, not JSON files. Enterprise product.

### 7.5 Atlan (Commercial)

- **Website:** [atlan.com](https://atlan.com/)
- **License:** Commercial
- **What it does:** Active metadata catalog for modern data and AI stacks. Data discovery, profiling, quality, lineage, and governance. Integrates with external quality tools (Anomalo, Monte Carlo, Soda).
- **How it compares:** Data catalog — organizes and governs metadata. Some profiling capabilities. Not a JSON analyzer. Enterprise product.

---

## 8. JSON Viewers and Explorers

These tools help humans understand JSON data visually. They overlap with autoschema's use case (understanding unknown data) but take a visual rather than analytical approach.

### 8.1 JSON Hero

- **Website:** [jsonhero.io](https://jsonhero.io/)
- **Repository:** [github.com/triggerdotdev/jsonhero-web](https://github.com/triggerdotdev/jsonhero-web)
- **License:** Apache 2.0
- **What it does:** Beautiful web-based JSON explorer with multiple viewing modes (column, tree, editor). Smart previews infer string content (dates, images, colors, URLs). Auto-generates JSON Schema via @jsonhero/schema-infer. Fuzzy search.
- **How it compares:** Visual exploration tool, not a batch analyzer. Single-document focus. No variant detection, no statistics across multiple records. Complementary — could consume autoschema output for visualization.

### 8.2 JSON Crack

- **Website:** [jsoncrack.com](https://jsoncrack.com/)
- **License:** GPL-3.0 (open source core)
- **What it does:** Visualizes JSON as interactive node graphs. Converts between JSON, YAML, CSV, XML, TOML.
- **How it compares:** Visualization only. No analysis, inference, or profiling.

---

## 9. Comparison Matrix

| Capability | autoschema | GenSON | quicktype | jtd-infer | DataProfiler | ydata-profiling | MongoDB Compass | mongoeye | Hackolade |
|:---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| **Input: JSON files** | Y | Y | Y | Y | Y | via DF | N | N | N |
| **Input: NDJSON** | Y | N | N | Y | N | N | N | N | N |
| **Input: stdin** | Y | Y | Y | Y | N | N | N | N | N |
| **Auto format detection** | Y | N | N | N | Y | N | N/A | N/A | N/A |
| **Lenient parsing (JSONC)** | Y | N | N | N | N | N | N/A | N/A | N/A |
| **Schema inference** | Y | Y | Y | Y | N | N | Y | Y | Y |
| **Variant/cluster detection** | Y | N | N | N | N | N | N | N | partial |
| **Discriminator detection** | Y | N | N | hint | N | N | N | N | N |
| **Field presence rates** | Y | N | N | N | N | N | Y | N | Y |
| **Value distributions** | Y | N | N | N | Y | Y | Y | Y | N |
| **Numeric stats (min/max/mean)** | Y | N | N | N | Y | Y | Y | Y | N |
| **String format detection** | Y | N | N | N | Y | Y | N | N | N |
| **Cardinality classification** | Y | N | N | N | N | N | N | N | N |
| **Sample values** | Y | N | N | N | N | N | N | Y | N |
| **JSON Schema output** | Y | Y | Y | JTD | N | N | N | N | Y |
| **Multi-language type output** | N | N | Y | Y | N | N | N | N | N |
| **Schema diffing** | N | N | N | N | N | N | N | N | N |
| **PII detection** | N | N | N | N | Y | N | N | N | N |
| **Visualization** | N | N | web | N | N | HTML | Y | N | Y |
| **Performance (large files)** | Y | N | N | Y | Y | Y | N/A | N/A | N/A |
| **CLI** | Y | N | Y | Y | N | N | N | Y | N |

---

## 10. Where autoschema Stands

### What no other tool does

**Automatic variant detection with discriminator discovery.** autoschema is the only tool that takes a collection of JSON objects, automatically clusters them into distinct types using field-set Jaccard similarity, and identifies discriminator fields that partition the types. Every other schema inference tool merges all objects at a given location into one schema (losing the signal that a `"type": "user"` object and a `"type": "org"` object are fundamentally different entities). This is autoschema's primary technical differentiator.

**Combined schema inference + statistical profiling in a single pass.** Tools are either schema inferrers (GenSON, quicktype, jtd-infer) that produce structure without statistics, or data profilers (DataProfiler, ydata-profiling) that produce statistics without schema. autoschema does both: it discovers types *and* computes per-field, per-type statistics (presence, cardinality, format, distributions, value sampling, numeric ranges) in one pipeline.

**Nested JSON as a first-class citizen.** Most profiling tools flatten JSON to tabular form. autoschema walks the tree recursively, analyzing arrays-of-objects at every level with the same clustering and profiling treatment as root-level records. Type references connect the hierarchy.

### What autoschema does better

- **Performance on large files:** Sub-second on 21 MB / 43K records (simdjson + string interning + parallel stats). GenSON, quicktype, and most Python tools struggle or are not designed for files of this size.
- **Lenient parsing:** Handles JSONC (comments, trailing commas) gracefully with automatic fallback. Most tools reject non-standard JSON.
- **Rich statistical output:** Presence rates, cardinality classification, value distributions, sample values, format detection (10 formats), boolean true rates, array length statistics — more comprehensive than any single competing tool.

### Where autoschema is behind

- **Language output:** quicktype and jtd-codegen generate code in 20+ languages. autoschema outputs JSON Schema and its native format, but no TypeScript, Python, Go, etc.
- **Visualization:** MongoDB Compass, JSON Hero, Hackolade, and ydata-profiling all have visual interfaces. autoschema is CLI-only with JSON output.
- **PII detection:** Capital One DataProfiler detects sensitive data (SSN, credit cards, phone numbers) using ML models. autoschema has no PII awareness.
- **Schema diffing:** pymongo-schema and Optic have comparison features. autoschema has no diff capability yet.
- **Streaming / bounded memory:** Spark Auto Loader and Snowflake INFER_SCHEMA handle arbitrarily large datasets. autoschema loads the full file into memory.
- **Database integration:** MongoDB tools (Compass, Variety, mongoeye) and platform tools (Spark, Snowflake, Glue) operate directly on data stores. autoschema requires a file or stdin.

### Closest competitors by overlap

1. **mongoeye** — Closest in spirit (schema + rich stats + CLI), but MongoDB-only and unmaintained.
2. **MongoDB Compass Schema Tab** — Similar analytical goals (types, presence, distributions), but visual, MongoDB-only, limited sample size.
3. **Capital One DataProfiler** — Similar profiling depth but tabular-focused, no variant detection, Python library not CLI.
4. **quicktype** — Broader output format support but no statistics, no variant detection, not designed for bulk data.
5. **GenSON** — Same core task (infer schema from many JSON objects) but no clustering, no statistics, much simpler.

### Market position

autoschema occupies an empty niche: **a fast, single-binary CLI tool that both discovers variant types and profiles them statistically from raw JSON/NDJSON files.** No existing open-source or commercial tool combines automatic variant detection, discriminator discovery, recursive nested analysis, and rich per-field statistics in a single pipeline. The closest tools either do schema inference *or* profiling, and none do automatic variant clustering.

The tool's biggest expansion opportunities (per the roadmap) are in **output format breadth** (TypeScript, Zod, Pydantic, SQL — competing with quicktype's output story) and **schema diffing** (competing with Optic and pymongo-schema's comparison features). These would transform it from a discovery tool into a full schema lifecycle tool.

---

## Sources

- [GenSON](https://github.com/wolverdude/GenSON)
- [genson-rs](https://github.com/junyu-w/genson-rs)
- [quicktype](https://github.com/glideapps/quicktype)
- [json-schema-inferrer](https://github.com/saasquatch/json-schema-inferrer)
- [jtd-infer](https://github.com/jsontypedef/json-typedef-infer)
- [@jsonhero/schema-infer](https://github.com/triggerdotdev/schema-infer)
- [JSON Hero](https://jsonhero.io/)
- [JSONDiscoverer](https://github.com/SOM-Research/jsonDiscoverer)
- [Capital One DataProfiler](https://github.com/capitalone/DataProfiler)
- [ydata-profiling](https://github.com/ydataai/ydata-profiling)
- [Great Expectations](https://github.com/great-expectations/great_expectations)
- [Soda Core](https://github.com/sodadata/soda-core)
- [Frictionless Framework](https://framework.frictionlessdata.io/)
- [MongoDB Compass](https://www.mongodb.com/products/tools/compass)
- [mongodb-schema](https://github.com/mongodb-js/mongodb-schema)
- [Variety](https://github.com/variety/variety)
- [mongoeye](https://github.com/mongoeye/mongoeye)
- [pymongo-schema](https://github.com/pajachiet/pymongo-schema)
- [Studio 3T](https://studio3t.com/)
- [Databricks Auto Loader](https://docs.databricks.com/aws/en/ingestion/cloud-object-storage/auto-loader/schema)
- [Snowflake INFER_SCHEMA](https://docs.snowflake.com/en/sql-reference/functions/infer_schema)
- [AWS Glue Crawlers](https://docs.aws.amazon.com/glue/latest/dg/add-crawler.html)
- [Confluent Schema Registry](https://docs.confluent.io/cloud/current/sr/schemas-manage.html)
- [datacontract CLI](https://github.com/datacontract/datacontract-cli)
- [Optic](https://github.com/opticdev/optic)
- [oasdiff](https://github.com/oasdiff/oasdiff)
- [Singer / Meltano](https://hub.meltano.com/singer/spec/)
- [Hackolade](https://hackolade.com/)
- [Liquid Technologies](https://www.liquid-technologies.com/)
- [Monte Carlo](https://www.montecarlodata.com/)
- [Atlan](https://atlan.com/)
- [JSON Crack](https://jsoncrack.com/)
- [jsonschema.net](https://jsonschema.net/)
- [Airbyte](https://docs.airbyte.com/understanding-airbyte/airbyte-protocol)
- [json-schema-to-zod](https://github.com/dmitryrechkin/json-schema-to-zod)
- [typify](https://github.com/oxidecomputer/typify)
- [awesome-jsonschema](https://github.com/sourcemeta/awesome-jsonschema)
