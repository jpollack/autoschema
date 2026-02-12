// src/output/serializer.cpp
#include "output/serializer.h"

using json = nlohmann::json;

namespace autoschema {

json Serializer::serialize(const TypeRegistry& registry,
                           size_t total_records,
                           InputFormat format) const {
    json output;

    // Meta
    std::string format_str;
    switch (format) {
        case InputFormat::ndjson:        format_str = "ndjson"; break;
        case InputFormat::json_array:    format_str = "json_array"; break;
        case InputFormat::single_object: format_str = "single_object"; break;
        case InputFormat::empty:         format_str = "empty"; break;
    }
    output["meta"] = {{"total_records", total_records}, {"input_format", format_str}};

    // Types (empty for now)
    output["types"] = json::array();

    // Root (placeholder)
    output["root"] = {{"count", total_records}};

    return output;
}

} // namespace autoschema
