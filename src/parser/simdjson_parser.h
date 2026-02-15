// src/parser/simdjson_parser.h
#pragma once

#include "parser/parse_result.h"
#include "analysis/collector.h"
#include "analysis/string_intern.h"
#include <string>
#include <vector>

namespace autoschema {

struct SimdjsonParseResult {
    size_t record_count = 0;
    InputFormat format = InputFormat::empty;
    std::vector<std::string> warnings;
    bool sampled = false;  // true if sampling was active
};

struct ParseOptions {
    size_t max_string_length = 0;
    bool finalize = true;
    size_t sample_limit = 0;    // 0 = no limit
    double sample_rate = 0.0;   // 0.0 = no sampling
    bool recurse_json_strings = false;
};

// Parse content with simdjson and collect each record immediately.
// Falls back to nlohmann lenient parsing if simdjson strict parsing fails.
// When finalize=false, caller must call collector.finalize() after all files are parsed.
// Returns 0 on success, non-zero on failure.
int simdjson_parse_and_collect(
    std::string& content,
    Collector& collector,
    StringInternTable& intern_table,
    SimdjsonParseResult& out_result,
    std::string& out_error,
    const ParseOptions& opts = {}
);

} // namespace autoschema
