#include <cstdio>
#include <string>
#include <CLI/CLI.hpp>
#include "config.h"
#include "parser/input_reader.h"
#include "parser/json_parser.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "analysis/statistics.h"
#include "output/serializer.h"

int main(int argc, char* argv[]) {
    CLI::App app{"autoschema — analyze JSON/NDJSON data structure"};
    app.set_version_flag("--version", "autoschema version 0.1.0");

    std::string file_path;
    app.add_option("file", file_path, "Input JSON/NDJSON file (reads stdin if omitted)");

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

    CLI11_PARSE(app, argc, argv);

    // Read input
    std::string content, error;
    int rc;
    if (file_path.empty()) {
        rc = autoschema::read_stdin(content, error);
    } else {
        rc = autoschema::read_file(file_path, content, error);
    }
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }

    // Parse
    autoschema::ParseResult result;
    rc = autoschema::parse_json(content, result, error);
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }

    for (const auto& w : result.warnings) {
        std::fprintf(stderr, "Warning: %s\n", w.c_str());
    }

    // Pass 1: Collect
    autoschema::Collector collector;
    rc = collector.collect(result.records);
    if (rc != 0) {
        std::fprintf(stderr, "Error: data collection failed\n");
        return 1;
    }

    // Pass 2: Variant detection
    autoschema::VariantDetector vd(config.jaccard_threshold);
    auto node_variants = vd.detect_all(collector.root());

    // Pass 3: Refinement
    autoschema::Refiner refiner;
    rc = refiner.refine(node_variants, collector.root());
    if (rc != 0) {
        std::fprintf(stderr, "Error: type refinement failed\n");
        return 1;
    }

    // Pass 4: Statistics
    autoschema::TypeRegistry& reg = refiner.registry_mut();
    autoschema::StatisticsComputer sc;
    sc.set_sample_count(config.sample_count);
    sc.set_cardinality_threshold(config.cardinality_threshold);
    rc = sc.compute(reg);
    if (rc != 0) {
        std::fprintf(stderr, "Error: statistics computation failed\n");
        return 1;
    }

    // Serialize and output
    autoschema::Serializer serializer;
    nlohmann::json output = serializer.serialize(
        reg, result.records.size(), result.format);

    int indent = config.compact ? -1 : 2;
    std::printf("%s\n", output.dump(indent).c_str());

    return 0;
}
