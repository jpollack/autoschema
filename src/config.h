// src/config.h
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace autoschema {

struct DiscriminatorConfig {
    double min_presence = 0.95;
    double min_distinctness = 0.15;
    size_t max_cardinality = 50;
};

struct AnalysisConfig {
    double jaccard_threshold = 0.8;
    size_t cardinality_threshold = 50;
    size_t sample_count = 10;
    bool compact = false;
    bool quiet = false;
    bool timing = false;
    size_t max_depth = 64;
    double equivalence_threshold = 0.9;
    double categorical_ratio = 0.05;
    DiscriminatorConfig discriminator;
    size_t max_string_values = 10000;
    size_t max_string_length = 0;  // 0 = unlimited
    std::string output_format = "autoschema";
    std::string output_file;             // empty = stdout
    size_t sample_limit = 0;             // 0 = no limit (--sample N)
    double sample_rate = 0.0;            // 0.0 = no sampling (--sample-rate R, 0.0-1.0)
    bool recurse_json_strings = false;   // --recurse-json-strings
    std::string type_filter;             // --type-filter PREFIX
    std::vector<std::string> fields_filter;  // --fields f1,f2,...
    size_t min_records = 0;              // --min-records N
    bool quality_annotations = false;    // --quality-annotations
};

} // namespace autoschema
