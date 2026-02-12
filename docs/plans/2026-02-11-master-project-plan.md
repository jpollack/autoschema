# autoschema: Master Project Plan

> **For Claude:** This is a master plan spanning many sessions. Each milestone
> below will get its own detailed implementation plan using the
> `superpowers:writing-plans` skill before work begins.

**Goal:** Build a command-line tool that analyzes unknown JSON data and produces
a comprehensive, machine-readable description of its structure, types, variants,
and value characteristics.

**Architecture:** Four-pass pipeline (Collect → Cluster → Refine → Profile)
operating on an in-memory representation. Input parsing feeds into a recursive
tree walker that builds collection nodes at every path. Variant detection via
Jaccard clustering and discriminator search runs at every collection node. Output
is a flat type array with index-based references.

**Language:** TypeScript (Node.js). JSON is native, type safety helps with the
complex internal data structures, and the ecosystem has strong CLI and testing
libraries.

**Tech Stack:**
- Runtime: Node.js (>=20 LTS)
- Language: TypeScript (strict mode)
- Build: tsup (fast, zero-config bundler for CLI tools)
- Test: Vitest (fast, native TypeScript, good assertion library)
- CLI: commander (lightweight, well-maintained)
- Lint/Format: Biome (single tool for both, fast, TypeScript-native)

---

## Principles for Building with Claude Code

These apply across all milestones:

1. **TDD everywhere.** Every milestone starts with test design. Tests are written
   before implementation. This catches misunderstandings early and gives Claude
   clear success criteria.

2. **Vertical slices over horizontal layers.** Get something working end-to-end
   as early as possible (Milestone 4). Then widen the feature surface. This means
   each milestone produces observable, testable behavior -- not just internal
   plumbing.

3. **Type-first development.** Define TypeScript interfaces before writing
   implementation code. The type system is the specification. This is especially
   important for autoschema's complex internal data structures and output format.

4. **Small, frequent commits.** Each logical step within a milestone gets its own
   commit. This makes rollback easy and gives clear progress markers.

5. **CLAUDE.md maintained continuously.** Update project instructions as
   conventions are established. Future sessions should never have to rediscover
   patterns.

6. **Code review at milestone boundaries.** Use the code-reviewer skill after
   each milestone to catch drift from the design before it compounds.

7. **One milestone per planning session.** Before starting work on a milestone,
   create a detailed implementation plan with exact file paths, test cases, and
   commands. Never start coding from the master plan directly.

8. **Fixture-driven testing.** Build a library of JSON test fixtures early and
   expand it with each milestone. Fixtures serve as both test data and living
   documentation of what the tool handles.

---

## Milestone Overview

```
M1  Project Setup & Core Types           ← foundation
M2  Input Parsing                        ← can read any JSON input
M3  Pass 1: Recursive Collection         ← can walk and observe all data
M4  Minimal End-to-End (Single Type)     ← first working pipeline, no variants
M5  Pass 2: Variant Detection            ← clustering and discriminators
M6  Pass 3: Contextual Refinement        ← cross-context merging
M7  Pass 4: Statistics & Format Detection ← full statistical profiling
M8  CLI & Integration                    ← usable command-line tool
M9  Edge Cases & Hardening              ← production-ready robustness
M10 End-to-End Validation & Polish       ← real-world data, performance, docs
```

Dependencies:
```
M1 → M2 → M3 → M4 → M5 → M6 → M7 → M8
                                       ↘
                                        M9 → M10
```

M1-M4 are strictly sequential (each builds on the last). M5-M7 correspond to
Passes 2-4 and are sequential. M8 (CLI) can begin in parallel with M7 but
depends on M6. M9 and M10 come after the core pipeline is complete.

---

## Milestone 1: Project Setup & Core Types

**Goal:** Establish the project skeleton with build, test, lint, and type
definitions for all core data structures.

**What gets built:**
- Project directory structure (`src/`, `tests/`, `fixtures/`)
- `package.json` with all dependencies
- TypeScript config (strict mode)
- Vitest config
- Biome config
- CLAUDE.md with project conventions
- `.gitignore`
- Core type definitions:
  - Output format types (`AutoschemaOutput`, `TypeEntry`, `FieldDescriptor`,
    `RootDescriptor`, `Meta`)
  - Internal pipeline types (`CollectionNode`, `ScalarAccumulator`,
    `FieldPresenceVector`, `ContextPath`)
  - Input types (`InputFormat`, `ParsedInput`)
- Tests that validate the type definitions compile and basic type guards work

**Key decisions:**
- Directory layout: `src/types/`, `src/input/`, `src/passes/`, `src/output/`,
  `src/cli/`
- Export structure: barrel exports per module
- Test layout: mirrors `src/` under `tests/`
- Fixture location: `tests/fixtures/` with subdirectories per category

**Exit criteria:**
- `npm run build` produces working output
- `npm test` runs and passes
- `npm run lint` passes
- All core types defined and exported
- CLAUDE.md documents all conventions

**Estimated sessions:** 1

---

## Milestone 2: Input Parsing

**Goal:** Parse any supported JSON input format into a uniform internal
representation (array of records).

**What gets built:**
- Input format detection (peek-based: array vs. NDJSON vs. single object)
- JSON array parser (standard `JSON.parse`, extract elements)
- NDJSON parser (line-by-line parsing)
- Single object handler (wrap in array)
- Lenient parsing fallback:
  - BOM stripping
  - Comment removal (`//` and `/* */`)
  - Trailing comma tolerance
  - Warning collection for non-standard features
- Input from file path and stdin

**Test fixtures needed:**
- Valid JSON array of objects
- Valid NDJSON (multiple lines)
- Single JSON object
- JSON array with BOM
- JSON with comments (single-line and multi-line)
- JSON with trailing commas
- Empty input (empty file, empty array, empty NDJSON)
- Malformed input (invalid JSON that can't be recovered)
- Large NDJSON (for basic performance sanity)
- Mixed types in array (objects, scalars, nested)

**Key design:**
- `parseInput(source: string | ReadableStream): ParsedInput`
- `ParsedInput = { format: InputFormat; records: unknown[]; warnings: string[] }`
- Format detection is a pure function on the first bytes
- Lenient parsing is a separate code path, only triggered on strict parse failure

**Exit criteria:**
- All input formats correctly detected and parsed
- Lenient parsing recovers from BOM, comments, trailing commas
- Clear error messages for unrecoverable input
- All fixture files pass through parser

**Estimated sessions:** 1-2

---

## Milestone 3: Pass 1 — Recursive Collection

**Goal:** Walk all parsed records recursively and build collection nodes at every
tree location, accumulating observations without performing any classification.

**What gets built:**
- Recursive tree walker
- Context path construction (`root`, `root.orders[]`, `root.orders[].items[]`)
- Collection node builder:
  - Object observations: field-presence vectors, raw field values
  - Scalar observations: type counts, value sets, numeric accumulators
  - Visit counts, null counts, absence counts
- Tree of collection nodes indexed by context path

**Internal data structures:**
- `CollectionNode`: the central accumulator
  - `path: ContextPath`
  - `objects: ObjectObservation[]` (field names + raw values)
  - `scalarsByType: Map<ScalarType, ScalarAccumulator>`
  - `visitCount, nullCount, absentCount`
  - `children: Map<string, CollectionNode>` (field name → child node)
  - `arrayElements: CollectionNode | null` (for array fields)
- `ObjectObservation`: `{ fieldSet: Set<string>, values: Record<string, unknown> }`
- `ScalarAccumulator`:
  - Strings: value set (for cardinality), count
  - Numbers: min, max, sum, count, allIntegers flag
  - Booleans: trueCount, falseCount

**Test fixtures needed:**
- Flat objects (no nesting) → single collection node at root
- Nested objects → child collection nodes
- Arrays of objects → array element collection nodes
- Mixed scalar types at same path
- Deeply nested structure (3-4 levels)
- Objects with optional fields (some present, some absent)
- Null values at various positions

**Key design:**
- Pure data collection — no decisions, no classification
- The walker doesn't care about types yet; it just records what it sees
- Each path in the tree gets exactly one `CollectionNode`
- Arrays create a special `[]` path segment and collect all elements across all
  occurrences into one node

**Exit criteria:**
- Given any parsed input, produces correct collection nodes at every path
- Context paths are correctly constructed for all nesting levels
- Scalar accumulators track all required statistics
- Object observations capture complete field-presence vectors
- No classification or type decisions happen in this pass

**Estimated sessions:** 1-2

---

## Milestone 4: Minimal End-to-End (Single Type)

**Goal:** Produce the first working autoschema output for the simple case: input
where all records share the same shape (no variants needed).

**What gets built:**
- Simple type builder (one type per collection node, no clustering)
- Field descriptor construction from scalar accumulators
- Output serializer (collection tree → `AutoschemaOutput` JSON)
- Basic array element type handling (homogeneous arrays only)
- Root descriptor (single-type case only)
- Meta construction

**This deliberately skips:**
- Variant detection (all objects at a node become one type)
- Format detection (strings are just "string")
- Cross-context merging
- Value distributions and sample values
- Tuple detection

**Test approach:**
- Golden file tests: input JSON → expected output JSON
- Start with the simplest cases:
  1. Single flat object → one type with basic field descriptors
  2. Array of identical objects → one type, correct counts
  3. Nested objects → multiple types with references
  4. Object with array field → array descriptor with element type
  5. Optional fields → presence < 1.0

**Exit criteria:**
- Given uniform JSON input, produces correct autoschema output
- Output matches the format specified in Section 5 of the design doc
- Types are referenced by index, primitives by keyword string
- Nested objects create separate type entries
- Array fields have correct element_type references
- The pipeline runs: parse → collect → build types → serialize

**Why this milestone matters:** This is the first time we can run the tool and
see output. Everything before this was plumbing. From here on, every milestone
adds visible capability to a working tool.

**Estimated sessions:** 1-2

---

## Milestone 5: Pass 2 — Variant Detection

**Goal:** Implement the clustering algorithm that detects distinct object types
within a collection of mixed objects.

**What gets built:**
- Jaccard similarity computation between field sets
- Discriminator field detection:
  - Candidate identification (>=95% presence, string type, low cardinality)
  - Partition distinctness measurement
  - Best discriminator selection
- Jaccard agglomerative clustering (with configurable threshold, default 0.8)
- Field-set hashing optimization (cluster distinct shapes, not individual
  objects)
- Value-based refinement within clusters
- Integration into pipeline: Pass 2 runs after Pass 1, produces typed clusters

**Test fixtures needed:**
- Clean discriminator: objects with a `type` field that perfectly partitions
  (the user/org example from the design doc)
- No discriminator, distinct field sets: objects that cluster by field similarity
- Sub-populations: objects that look similar but split on value distributions
- Single type (no clustering needed): regression test that uniform data still
  works
- Many variants (5+): stress test the clustering
- Near-threshold cases: objects with Jaccard ~0.8 that test boundary behavior
- High-cardinality field sets: test the hashing optimization

**Key algorithms (from design doc Section 6.1):**
- `detectVariants(objects)` → main entry point
- `findDiscriminator(objects, vectors)` → check for clean partitioning field
- `jaccardCluster(vectors, objects, threshold)` → agglomerative clustering
- `refineByValueDistributions(cluster)` → split clusters on value patterns

**Exit criteria:**
- Discriminator detection correctly identifies `type`, `kind`, `category` fields
- Jaccard clustering produces correct groupings at various thresholds
- Value-based refinement splits clusters with disjoint value distributions
- Hashing optimization produces same results as naive O(n^2) approach
- Output includes `discriminator` field on type entries where detected
- Root descriptor uses plural `types` form when multiple variants exist

**Estimated sessions:** 2-3

---

## Milestone 6: Pass 3 — Contextual Refinement

**Goal:** Compare types discovered at different tree locations, merge equivalent
types, and record structural relationships.

**What gets built:**
- Cross-context type comparison:
  - Field-set similarity (Jaccard > 0.9)
  - Field type distribution similarity
  - Discriminator field name matching
- Type merging: unify equivalent types into single entries with multiple contexts
- Type splitting: separate types that share a context but differ by parent
  context (rare case)
- Structural relationship recording: when Type A contains a field of Type B,
  record the reference
- Type index reassignment after merging (compact the types array)

**Test fixtures needed:**
- Same object shape at two different paths → should merge into one type with
  two contexts
- Similar but not identical shapes at different paths → should remain separate
- Self-referential structure (tree node with `children` array of same type) →
  type references itself
- Object that appears both at root and nested → merged with both contexts listed
- Discriminated variants appearing at multiple paths → merge by variant, not
  just by shape

**Key algorithm (from design doc Section 6.4):**
- `mergeTypesAcrossContexts(allNodeTypes)` → pairwise comparison, grouping,
  unification

**Exit criteria:**
- Types appearing at multiple paths are correctly merged
- Context arrays list all paths where a type was found
- Self-referential types produce valid index references
- Type indices are compact (no gaps after merging)
- Statistics are combined when types merge

**Estimated sessions:** 1-2

---

## Milestone 7: Pass 4 — Statistics & Format Detection

**Goal:** Enrich type entries with full statistical profiles, format detection,
cardinality classification, and value sampling.

**What gets built:**
- **Format detection** (design doc Section 6.2):
  - Regex-based detection for: UUID, email, IPv4, IPv6, date-time, date, time,
    duration, URI
  - JSON-in-string detection (try parse)
  - Priority ordering (specific formats first)
  - Early elimination (one non-matching value disqualifies format)
- **Cardinality classification** (design doc Section 6.3):
  - constant, unique, categorical, freeform
  - Threshold-based (default: <=50 unique values AND <5% ratio → categorical)
- **String statistics:**
  - unique_values count, min_length, max_length
  - value_distribution (categorical fields only)
  - sample_values (capped at 10)
  - format detection result
- **Number statistics:**
  - min, max, mean, unique_values, is_integer
- **Boolean statistics:**
  - true_rate
- **Array statistics:**
  - length (min, max, mean)
  - element_type/element_types (with variant detection on elements)
- Integration: Pass 4 runs after Pass 3, enriches finalized type entries

**Test fixtures needed:**
- Strings with UUIDs → format: "uuid"
- Strings with emails → format: "email"
- Strings with ISO dates → format: "date-time"
- Strings with URIs → format: "uri"
- Strings with embedded JSON → format: "json"
- Mixed formats (some UUID, some not) → no format detected
- Low-cardinality string field → value_distribution included
- High-cardinality string field → value_distribution omitted, samples included
- Constant field → single value reported
- Numeric field → correct min/max/mean/is_integer
- Boolean field → correct true_rate
- Array field with length variation → correct length stats
- All formats on one object (each field a different format)

**Exit criteria:**
- All 10 format types correctly detected
- Format detection uses early elimination (fast for large datasets)
- Cardinality classification matches design doc thresholds
- All statistic types computed and present in output
- Sample values are representative and capped
- Value distributions only appear for categorical fields

**Estimated sessions:** 2-3

---

## Milestone 8: CLI & Integration

**Goal:** Package the tool as a usable command-line application with file/stdin
input, options, and clear output.

**What gets built:**
- CLI entry point with commander
- Input sources: file path argument, stdin (pipe)
- Options:
  - `--threshold <number>` — Jaccard clustering threshold (default: 0.8)
  - `--no-stats` — skip Pass 4 for faster structural-only output
  - `--pretty` / `--compact` — output formatting (default: pretty)
  - `--lenient` / `--strict` — parsing mode (default: try strict, fall back to
    lenient)
- Error handling: clear messages for file not found, parse failures, etc.
- Exit codes: 0 success, 1 input error, 2 internal error
- stderr for warnings and errors, stdout for output only
- Package as executable via `bin` field in package.json
- npm link / npx support

**Test approach:**
- Integration tests that invoke the CLI as a subprocess
- Test each option flag
- Test stdin piping
- Test error cases (missing file, bad JSON)
- Test exit codes

**Exit criteria:**
- `autoschema data.json` produces correct output to stdout
- `cat data.json | autoschema` works via stdin
- All options work as documented
- Error messages are clear and actionable
- Exit codes are correct
- `npx autoschema` works after npm link

**Estimated sessions:** 1-2

---

## Milestone 9: Edge Cases & Hardening

**Goal:** Handle all edge cases from design doc Section 8, add robustness for
real-world data, and optimize performance bottlenecks.

**What gets built:**
- **Empty/degenerate inputs** (Section 8.1):
  - Empty input → `total_records: 0`, empty types
  - Always-empty arrays → `element_type: "unknown"`
  - Always-null fields → `type: "null"`
  - Empty objects → valid type with no fields
  - Single record → output works, low-confidence note
- **Circular structures** (Section 8.3):
  - Cycle detection via visited context-path tracking
  - Self-referential type references in output
- **High cardinality optimization** (Section 8.4):
  - Field-set signature hashing for large collections
  - Cluster distinct signatures, not individual objects
- **Ambiguous variant boundaries** (Section 8.5):
  - Clustering confidence indicator in output
- **Robustness:**
  - Extremely large strings (truncate for sample values)
  - Extremely deep nesting (depth limit with warning)
  - Objects with hundreds of fields
  - Unicode field names and values

**Test approach:**
- Dedicated edge case fixtures for each scenario
- Property-based tests where applicable (e.g., "any valid JSON produces valid
  output")
- Performance benchmarks for high-cardinality scenarios

**Exit criteria:**
- All edge cases from design doc Section 8 handled
- No crashes on any valid JSON input
- Performance acceptable for files up to ~100MB
- Cycle detection prevents infinite recursion
- Confidence indicators present where clustering is ambiguous

**Estimated sessions:** 2-3

---

## Milestone 10: End-to-End Validation & Polish

**Goal:** Validate the tool against real-world data patterns, ensure output
quality, and prepare for release.

**What gets built:**
- **Real-world test suite:**
  - API response envelopes (pagination, error shapes)
  - Structured log data (ECS-style, Bunyan-style)
  - Data exports (flat records with string-encoded types)
  - GeoJSON samples
  - Mixed-type collections from actual APIs
- **Output validation:**
  - Schema for the output format itself (validate our own output)
  - Round-trip tests: parse output, verify all type references resolve
  - Verify output examples from design doc Section 5.6 match exactly
- **Performance:**
  - Benchmark suite with various file sizes
  - Profile and optimize hot paths
  - Memory usage tracking
- **Documentation:**
  - README with usage examples
  - Output format specification (extracted from design doc)
  - Contributing guide
- **Release prep:**
  - npm package configuration
  - Version 0.1.0

**Exit criteria:**
- Tool produces correct, useful output for all real-world test cases
- Output validates against its own schema
- Performance is acceptable (process 100K records in under 10 seconds)
- README clearly explains what the tool does and how to use it
- Package is publishable to npm

**Estimated sessions:** 2-3

---

## Total Estimated Effort

| Milestone | Sessions | Cumulative |
|-----------|----------|------------|
| M1: Project Setup & Core Types | 1 | 1 |
| M2: Input Parsing | 1-2 | 2-3 |
| M3: Pass 1 — Recursive Collection | 1-2 | 3-5 |
| M4: Minimal End-to-End | 1-2 | 4-7 |
| M5: Pass 2 — Variant Detection | 2-3 | 6-10 |
| M6: Pass 3 — Contextual Refinement | 1-2 | 7-12 |
| M7: Pass 4 — Statistics & Formats | 2-3 | 9-15 |
| M8: CLI & Integration | 1-2 | 10-17 |
| M9: Edge Cases & Hardening | 2-3 | 12-20 |
| M10: Validation & Polish | 2-3 | 14-23 |

**Total: 14-23 sessions**

---

## Open Questions

These should be resolved before or during the relevant milestone:

1. **Node.js version target?** Plan assumes >=20 LTS. Affects which built-in
   APIs are available (e.g., `structuredClone`, `crypto.randomUUID`).

2. **Threshold configurability scope.** The design doc mentions configurable
   Jaccard threshold. Should cardinality thresholds (categorical cutoff at 50)
   also be configurable via CLI? Plan assumes yes but as a lower priority.

3. **Output stability guarantees.** Should the output format be considered stable
   from v0.1.0, or should we mark it as experimental? Affects whether we need
   a format version field.

4. **Lenient parsing scope.** The design doc lists BOM, comments, and trailing
   commas. Should we also handle single-quoted strings? Plan follows the design
   doc exactly.

5. **Sample value selection strategy.** "Representative values" — should this be
   random, first-seen, most-frequent, or stratified? Plan defers this to M7
   implementation planning.

---

## How to Use This Plan

1. **Pick the next milestone** (go in order, M1 through M10).
2. **Create a detailed implementation plan** for that milestone using the
   `superpowers:writing-plans` skill. The detailed plan will have exact file
   paths, complete test code, implementation code, and commands.
3. **Execute the milestone** using either subagent-driven development (same
   session) or the executing-plans skill (separate session).
4. **Review** using the code-reviewer skill before moving to the next milestone.
5. **Update CLAUDE.md** with any new conventions or patterns discovered.
6. **Repeat** until all milestones are complete.
