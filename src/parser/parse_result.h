#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace autoschema {

enum class InputFormat {
    ndjson,
    json_array,
    single_object,
    multi_file,
    empty
};

struct ParseResult {
    std::vector<nlohmann::json> records;
    InputFormat format = InputFormat::empty;
    std::vector<std::string> warnings;
};

} // namespace autoschema
