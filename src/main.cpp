#include <cstdio>
#include <string>
#include <vector>
#include <CLI/CLI.hpp>
#include "config.h"
#include "progress.h"
#include "version.h"
#include "parser/input_reader.h"
#include "parser/simdjson_parser.h"
#include "analysis/string_intern.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "analysis/statistics.h"
#include "output/serializer.h"
#include "output/json_schema_serializer.h"

int main(int argc, char* argv[]) {
    CLI::App app{"autoschema — analyze JSON/NDJSON data structure"};
    app.set_version_flag("--version", std::string("autoschema version ") + AUTOSCHEMA_VERSION);

    std::vector<std::string> file_paths;
    app.add_option("file", file_paths, "Input JSON/NDJSON file(s) (reads stdin if omitted)");

    autoschema::AnalysisConfig config;
    app.add_option("--jaccard-threshold", config.jaccard_threshold,
                   "Jaccard similarity threshold for clustering (0.0-1.0)")
        ->default_val(0.8)
        ->check(CLI::Range(0.0, 1.0));
    app.add_option("--cardinality-threshold", config.cardinality_threshold,
                   "Max unique values for categorical classification")
        ->default_val(50);
    app.add_option("--sample-count", config.sample_count,
                   "Max sample values to include in output")
        ->default_val(10);
    app.add_flag("--compact", config.compact, "Compact JSON output (no indentation)");
    app.add_flag("-q,--quiet", config.quiet, "Suppress progress output on stderr");
    app.add_flag("--timing", config.timing, "Print JSON timing summary to stderr");
    app.add_option("--max-depth", config.max_depth,
                   "Max recursion depth for JSON tree analysis")
        ->default_val(64);
    app.add_option("--equivalence-threshold", config.equivalence_threshold,
                   "Jaccard threshold for cross-context type merging (0.0-1.0)")
        ->default_val(0.9)
        ->check(CLI::Range(0.0, 1.0));
    app.add_option("--categorical-ratio", config.categorical_ratio,
                   "Max unique/total ratio for categorical classification (0.0-1.0)")
        ->default_val(0.05)
        ->check(CLI::Range(0.0, 1.0));
    app.add_option("--discriminator-min-presence", config.discriminator.min_presence,
                   "Min field presence for discriminator detection (0.0-1.0)")
        ->default_val(0.95)
        ->check(CLI::Range(0.0, 1.0));
    app.add_option("--discriminator-min-distinctness", config.discriminator.min_distinctness,
                   "Min partition distinctness for discriminator detection (0.0-1.0)")
        ->default_val(0.15)
        ->check(CLI::Range(0.0, 1.0));
    app.add_option("--discriminator-max-cardinality", config.discriminator.max_cardinality,
                   "Max unique values for discriminator field detection")
        ->default_val(50);
    app.add_option("--max-string-values", config.max_string_values,
                   "Max unique string values to track per field")
        ->default_val(10000);
    app.add_option("--max-string-length", config.max_string_length,
                   "Max string value length to store (0 = unlimited, truncates longer strings)")
        ->default_val(0);
    app.add_option("-o,--output", config.output_file,
                   "Write output to file instead of stdout");
    app.add_option("--output-format", config.output_format,
                   "Output format: autoschema or json-schema")
        ->default_val("autoschema")
        ->check(CLI::IsMember({"autoschema", "json-schema"}));
    app.add_option("--sample", config.sample_limit,
                   "Analyze only the first N records")
        ->default_val(0);
    app.add_option("--sample-rate", config.sample_rate,
                   "Probabilistic sampling rate (0.0-1.0, deterministic seed)")
        ->default_val(0.0)
        ->check(CLI::Range(0.0, 1.0));
    app.add_flag("--recurse-json-strings", config.recurse_json_strings,
                 "Parse JSON embedded in string values into $json child nodes");
    app.add_option("--type-filter", config.type_filter,
                   "Only output types whose context path starts with PREFIX");
    app.add_option("--fields", config.fields_filter,
                   "Only include named fields in output (comma-separated)");
    app.add_option("--min-records", config.min_records,
                   "Omit types with count below N")
        ->default_val(0);
    app.add_flag("--quality-annotations", config.quality_annotations,
                 "Include data quality annotations (field roles, empty string rate, outliers, sparsity)");

    autoschema::JsonSchemaConfig js_config;
    app.add_option("--json-schema-required-threshold", js_config.required_threshold,
                   "Min presence for required fields in JSON Schema (0.0-1.0)")
        ->default_val(0.95)
        ->check(CLI::Range(0.0, 1.0));
    bool no_extensions = false;
    app.add_flag("--json-schema-no-extensions", no_extensions,
                 "Omit x-autoschema extension properties from JSON Schema output");
    bool no_additional = false;
    app.add_flag("--json-schema-no-additional-properties", no_additional,
                 "Set additionalProperties to false in JSON Schema output");

    CLI11_PARSE(app, argc, argv);

    if (no_extensions) js_config.extensions = false;
    if (no_additional) js_config.additional_properties = false;

    autoschema::Progress progress;
    progress.set_quiet(config.quiet);
    progress.set_timing(config.timing);

    // Build parse options from config
    autoschema::ParseOptions parse_opts;
    parse_opts.max_string_length = config.max_string_length;
    parse_opts.sample_limit = config.sample_limit;
    parse_opts.sample_rate = config.sample_rate;
    parse_opts.recurse_json_strings = config.recurse_json_strings;

    // String interning table shared across all passes
    autoschema::StringInternTable intern_table;

    autoschema::Collector collector(intern_table);
    collector.set_max_depth(config.max_depth);

    size_t total_records = 0;
    autoschema::InputFormat input_format = autoschema::InputFormat::empty;
    bool sampled = false;
    std::string error;
    int rc;

    if (file_paths.empty()) {
        // Read from stdin
        progress.start_phase("read");
        std::string content;
        rc = autoschema::read_stdin(content, error);
        progress.end_phase();
        if (rc != 0) {
            std::fprintf(stderr, "Error: %s\n", error.c_str());
            return 1;
        }

        progress.start_phase("analyze");
        autoschema::SimdjsonParseResult parse_result;
        rc = autoschema::simdjson_parse_and_collect(content, collector, intern_table, parse_result, error, parse_opts);
        if (rc != 0) {
            std::fprintf(stderr, "Error: %s\n", error.c_str());
            return 1;
        }
        for (const auto& w : parse_result.warnings) {
            std::fprintf(stderr, "Warning: %s\n", w.c_str());
        }
        total_records = parse_result.record_count;
        input_format = parse_result.format;
        sampled = parse_result.sampled;
        progress.end_phase(std::to_string(total_records) + " records");
    } else if (file_paths.size() == 1) {
        // Single file
        progress.start_phase("read");
        std::string content;
        rc = autoschema::read_file(file_paths[0], content, error);
        if (rc != 0) {
            std::fprintf(stderr, "Error: %s\n", error.c_str());
            return 1;
        }
        double size_mb = static_cast<double>(content.size()) / (1024.0 * 1024.0);
        char size_buf[64];
        std::snprintf(size_buf, sizeof(size_buf), "%.1f MB", size_mb);
        progress.end_phase(size_buf);

        progress.start_phase("analyze");
        autoschema::SimdjsonParseResult parse_result;
        rc = autoschema::simdjson_parse_and_collect(content, collector, intern_table, parse_result, error, parse_opts);
        if (rc != 0) {
            std::fprintf(stderr, "Error: %s\n", error.c_str());
            return 1;
        }
        for (const auto& w : parse_result.warnings) {
            std::fprintf(stderr, "Warning: %s\n", w.c_str());
        }
        total_records = parse_result.record_count;
        input_format = parse_result.format;
        sampled = parse_result.sampled;
        progress.end_phase(std::to_string(total_records) + " records");
    } else {
        // Multiple files — parse each independently into the same collector
        progress.start_phase("read+analyze");
        parse_opts.finalize = false;
        for (const auto& fp : file_paths) {
            std::string content;
            rc = autoschema::read_file(fp, content, error);
            if (rc != 0) {
                std::fprintf(stderr, "Error: %s: %s\n", fp.c_str(), error.c_str());
                return 1;
            }
            autoschema::SimdjsonParseResult parse_result;
            rc = autoschema::simdjson_parse_and_collect(content, collector, intern_table, parse_result, error, parse_opts);
            if (rc != 0) {
                std::fprintf(stderr, "Error: %s: %s\n", fp.c_str(), error.c_str());
                return 1;
            }
            for (const auto& w : parse_result.warnings) {
                std::fprintf(stderr, "Warning: %s: %s\n", fp.c_str(), w.c_str());
            }
            total_records += parse_result.record_count;
            if (parse_result.sampled) sampled = true;
        }
        collector.finalize();
        input_format = autoschema::InputFormat::multi_file;
        progress.end_phase(std::to_string(file_paths.size()) + " files, " +
                          std::to_string(total_records) + " records");
    }

    // Pass 2: Variant detection
    progress.start_phase("cluster");
    autoschema::VariantDetector vd(intern_table, config.jaccard_threshold, config.max_depth, config.discriminator);
    auto node_variants = vd.detect_all(collector.root());
    progress.end_phase();

    // Pass 3: Refinement
    progress.start_phase("refine");
    autoschema::Refiner refiner(intern_table);
    refiner.set_max_depth(config.max_depth);
    refiner.set_equivalence_threshold(config.equivalence_threshold);
    rc = refiner.refine(node_variants, collector.root());
    if (rc != 0) {
        std::fprintf(stderr, "Error: type refinement failed\n");
        return 1;
    }
    autoschema::TypeRegistry& reg = refiner.registry_mut();
    progress.end_phase(std::to_string(reg.types().size()) + " types");

    // Free Pass 2 output — no longer needed after refinement
    node_variants.clear();
    node_variants.shrink_to_fit();

    // Pass 4: Statistics
    progress.start_phase("stats");
    autoschema::StatisticsComputer sc;
    sc.set_sample_count(config.sample_count);
    sc.set_cardinality_threshold(config.cardinality_threshold);
    sc.set_categorical_ratio(config.categorical_ratio);
    rc = sc.compute(reg, intern_table);
    if (rc != 0) {
        std::fprintf(stderr, "Error: statistics computation failed\n");
        return 1;
    }
    autoschema::StatisticsComputer::generate_signatures(reg, intern_table);
    progress.end_phase();

    // Free collector and object data — statistics are computed, pointers no longer needed
    reg.clear_objects();
    {
        autoschema::Collector tmp = std::move(collector);
    }

    // Build output filter
    autoschema::OutputFilter out_filter;
    out_filter.type_filter = config.type_filter;
    out_filter.min_records = config.min_records;
    for (const auto& f : config.fields_filter) {
        out_filter.fields_filter.insert(f);
    }

    // Serialize and output
    progress.start_phase("serialize");
    nlohmann::json output;
    if (config.output_format == "json-schema") {
        js_config.quality_annotations = config.quality_annotations;
        autoschema::JsonSchemaSerializer js(intern_table, js_config);
        output = js.serialize(reg, total_records, input_format, out_filter);
        if (sampled && js_config.extensions) {
            output["x-autoschema-meta"]["sampled"] = true;
        }
    } else {
        autoschema::Serializer serializer(intern_table);
        serializer.set_quality_annotations(config.quality_annotations);
        output = serializer.serialize(reg, total_records, input_format, out_filter);
        if (sampled) {
            output["meta"]["sampled"] = true;
        }
    }
    progress.end_phase();

    int indent = config.compact ? -1 : 2;
    std::string output_str = output.dump(indent) + "\n";
    if (!config.output_file.empty()) {
        FILE* f = std::fopen(config.output_file.c_str(), "w");
        if (!f) {
            std::fprintf(stderr, "Error: cannot open output file: %s\n", config.output_file.c_str());
            return 1;
        }
        std::fwrite(output_str.data(), 1, output_str.size(), f);
        std::fclose(f);
    } else {
        std::fwrite(output_str.data(), 1, output_str.size(), stdout);
    }

    progress.print_total();
    progress.dump_timing();

    return 0;
}
