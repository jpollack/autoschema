#include <cstdio>
#include <string>
#include "parser/input_reader.h"
#include "parser/json_parser.h"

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

    std::printf("Parsed %zu records (format: %s)\n",
                result.records.size(),
                result.format == autoschema::InputFormat::ndjson ? "ndjson" :
                result.format == autoschema::InputFormat::json_array ? "json_array" :
                result.format == autoschema::InputFormat::single_object ? "single_object" :
                "empty");

    return 0;
}
