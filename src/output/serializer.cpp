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

    // Types
    json types_array = json::array();
    for (size_t i = 0; i < registry.size(); ++i) {
        const auto& rt = registry.at(i);
        json type_obj;

        // Contexts
        json ctx_arr = json::array();
        for (const auto& ctx : rt.contexts) {
            ctx_arr.push_back(ctx.str());
        }
        type_obj["contexts"] = ctx_arr;

        // Count
        type_obj["count"] = rt.count;

        // Discriminator
        if (rt.discriminator.has_value()) {
            type_obj["discriminator"] = {
                {"field", rt.discriminator->field},
                {"value", rt.discriminator->value}
            };
        } else {
            type_obj["discriminator"] = nullptr;
        }

        // Fields (empty for now — populated in Task 3)
        type_obj["fields"] = json::object();

        types_array.push_back(std::move(type_obj));
    }
    output["types"] = types_array;

    // Root (placeholder — populated in Task 5)
    output["root"] = {{"count", total_records}};

    return output;
}

} // namespace autoschema
