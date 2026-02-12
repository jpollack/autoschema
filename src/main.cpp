#include <cstdio>
#include <string>
#include "parser/input_reader.h"
#include "parser/json_parser.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "analysis/statistics.h"
#include "output/serializer.h"

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::fprintf(stderr, "autoschema version 0.1.0\n");
        std::fprintf(stderr, "Usage: autoschema <file>\n");
        return 0;
    }

    std::string path = argv[1];
    std::string content, error;

    int rc = autoschema::read_file(path, content, error);
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }

    autoschema::ParseResult result;
    rc = autoschema::parse_json(content, result, error);
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }

    // Print warnings to stderr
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
    autoschema::VariantDetector vd;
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
    rc = sc.compute(reg);
    if (rc != 0) {
        std::fprintf(stderr, "Error: statistics computation failed\n");
        return 1;
    }

    // Serialize and output
    autoschema::Serializer serializer;
    nlohmann::json output = serializer.serialize(
        reg, result.records.size(), result.format);

    std::printf("%s\n", output.dump(2).c_str());

    return 0;
}
