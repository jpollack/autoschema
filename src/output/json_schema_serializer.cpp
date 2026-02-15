// src/output/json_schema_serializer.cpp
#include "output/json_schema_serializer.h"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>

using json = nlohmann::json;

namespace autoschema {

JsonSchemaSerializer::JsonSchemaSerializer(const StringInternTable& intern,
                                           const JsonSchemaConfig& config)
    : intern_(intern), config_(config) {}

std::string JsonSchemaSerializer::format_string(InputFormat format) {
    switch (format) {
        case InputFormat::ndjson:        return "ndjson";
        case InputFormat::json_array:    return "json_array";
        case InputFormat::single_object: return "single_object";
        case InputFormat::multi_file:    return "multi_file";
        case InputFormat::empty:         return "empty";
    }
    return "unknown";
}

std::string JsonSchemaSerializer::map_format(const std::string& format) {
    if (format == "uuid") return "uuid";
    if (format == "email") return "email";
    if (format == "ipv4") return "ipv4";
    if (format == "ipv6") return "ipv6";
    if (format == "date-time") return "date-time";
    if (format == "date") return "date";
    if (format == "time") return "time";
    if (format == "duration") return "duration";
    if (format == "uri") return "uri";
    return "";  // "json" and others don't map to standard JSON Schema formats
}

json JsonSchemaSerializer::primitive_to_schema(const std::string& type_name_str,
                                               const FieldDescriptor& fd,
                                               const std::map<size_t, std::string>& type_names) const {
    json schema;

    if (type_name_str == "string") {
        schema["type"] = "string";
        if (fd.has_string_stats) {
            // Check for constant value
            if (fd.cardinality == Cardinality::constant && !fd.value_distribution.empty()) {
                schema["const"] = fd.value_distribution.begin()->first;
            }
            // Check for categorical (enum)
            else if (fd.cardinality == Cardinality::categorical && !fd.value_distribution.empty()) {
                json enum_vals = json::array();
                for (const auto& [val, freq] : fd.value_distribution) {
                    enum_vals.push_back(val);
                }
                schema["enum"] = enum_vals;
            }

            std::string mapped = map_format(fd.format);
            if (!mapped.empty()) {
                schema["format"] = mapped;
            }
            if (fd.min_length > 0) {
                schema["minLength"] = fd.min_length;
            }
            if (fd.max_length > 0) {
                schema["maxLength"] = fd.max_length;
            }
        }
    } else if (type_name_str == "integer") {
        schema["type"] = "integer";
        if (fd.has_number_stats) {
            schema["minimum"] = static_cast<int64_t>(fd.num_min);
            schema["maximum"] = static_cast<int64_t>(fd.num_max);
            if (fd.num_format == "epoch_seconds" || fd.num_format == "epoch_millis") {
                schema["format"] = "date-time";
                schema["x-autoschema-encoding"] = fd.num_format;
            }
        }
    } else if (type_name_str == "number") {
        schema["type"] = "number";
        if (fd.has_number_stats) {
            schema["minimum"] = fd.num_min;
            schema["maximum"] = fd.num_max;
            if (fd.num_format == "epoch_seconds" || fd.num_format == "epoch_millis") {
                schema["format"] = "date-time";
                schema["x-autoschema-encoding"] = fd.num_format;
            }
        }
    } else if (type_name_str == "boolean") {
        schema["type"] = "boolean";
    } else if (type_name_str == "null") {
        schema["type"] = "null";
    } else if (type_name_str == "object") {
        schema["type"] = "object";
    } else if (type_name_str == "array") {
        schema["type"] = "array";
        if (fd.has_array_stats) {
            schema["minItems"] = fd.length_min;
            schema["maxItems"] = fd.length_max;

            if (fd.has_uniform_element_type) {
                if (!fd.uniform_element_type.is_primitive) {
                    // Array of registered object type → $ref
                    auto it = type_names.find(fd.uniform_element_type.type_index);
                    if (it != type_names.end()) {
                        schema["items"] = {{"$ref", "#/$defs/" + it->second}};
                    } else {
                        schema["items"] = {{"type", "object"}};
                    }
                } else if (fd.uniform_element_type.primitive_name != "unknown") {
                    json items;
                    items["type"] = fd.uniform_element_type.primitive_name;
                    schema["items"] = items;
                }
            } else if (!fd.mixed_element_types.empty()) {
                json any_of = json::array();
                for (const auto& tf : fd.mixed_element_types) {
                    json item;
                    if (!tf.type_ref.is_primitive) {
                        auto it = type_names.find(tf.type_ref.type_index);
                        if (it != type_names.end()) {
                            item["$ref"] = "#/$defs/" + it->second;
                        } else {
                            item["type"] = "object";
                        }
                    } else {
                        item["type"] = tf.type_ref.primitive_name;
                    }
                    any_of.push_back(item);
                }
                schema["items"] = {{"anyOf", any_of}};
            }
        }
    }

    return schema;
}

json JsonSchemaSerializer::field_to_schema(const FieldDescriptor& fd,
                                           const std::map<size_t, std::string>& type_names) const {
    // Uniform type case
    if (fd.is_uniform_type) {
        if (!fd.uniform_type.is_primitive) {
            // Object reference
            auto it = type_names.find(fd.uniform_type.type_index);
            if (it != type_names.end()) {
                json schema;
                schema["$ref"] = "#/$defs/" + it->second;
                return schema;
            }
        }
        return primitive_to_schema(fd.uniform_type.primitive_name, fd, type_names);
    }

    // Mixed type case
    // Check if it's exactly one non-null type + null (nullable field)
    bool has_null = false;
    std::vector<const TypeFrequency*> non_null_types;
    for (const auto& tf : fd.mixed_types) {
        if (tf.type_ref.is_primitive && tf.type_ref.primitive_name == "null") {
            has_null = true;
        } else {
            non_null_types.push_back(&tf);
        }
    }

    if (non_null_types.size() == 1 && has_null) {
        const auto& tf = *non_null_types[0];
        if (!tf.type_ref.is_primitive) {
            // Nullable object ref → oneOf
            auto it = type_names.find(tf.type_ref.type_index);
            json schema;
            json one_of = json::array();
            if (it != type_names.end()) {
                one_of.push_back({{"$ref", "#/$defs/" + it->second}});
            }
            one_of.push_back({{"type", "null"}});
            schema["oneOf"] = one_of;
            return schema;
        }
        // Nullable primitive → type array
        json schema = primitive_to_schema(tf.type_ref.primitive_name, fd, type_names);
        // Replace "type" with array ["typename", "null"]
        if (schema.contains("type") && schema["type"].is_string()) {
            json type_arr = json::array();
            type_arr.push_back(schema["type"]);
            type_arr.push_back("null");
            schema["type"] = type_arr;
        }
        return schema;
    }

    // Multiple non-null types (possibly + null)
    json schema;
    json one_of = json::array();
    for (const auto& tf : fd.mixed_types) {
        if (tf.type_ref.is_primitive && tf.type_ref.primitive_name == "null") {
            one_of.push_back({{"type", "null"}});
        } else if (!tf.type_ref.is_primitive) {
            auto it = type_names.find(tf.type_ref.type_index);
            if (it != type_names.end()) {
                one_of.push_back({{"$ref", "#/$defs/" + it->second}});
            }
        } else {
            one_of.push_back({{"type", tf.type_ref.primitive_name}});
        }
    }
    schema["oneOf"] = one_of;
    return schema;
}

json JsonSchemaSerializer::type_to_schema(const RegisteredType& rt,
                                          const std::map<size_t, std::string>& type_names) const {
    json schema;
    schema["type"] = "object";

    json properties = json::object();
    json required_arr = json::array();

    for (const auto& [field_id, fd] : rt.field_descriptors) {
        const std::string& field_name = intern_.resolve(field_id);
        json prop_schema = field_to_schema(fd, type_names);

        // Quality annotations as x-autoschema per-property extension
        if (config_.quality_annotations) {
            json qa;
            if (!fd.field_role.empty()) qa["field_role"] = fd.field_role;
            if (fd.empty_string_count > 0) {
                qa["empty_string_count"] = fd.empty_string_count;
                qa["empty_string_rate"] = fd.empty_string_rate;
            }
            if (fd.estimated_outlier_rate > 0.0) {
                qa["estimated_outlier_rate"] = fd.estimated_outlier_rate;
            }
            if (fd.is_sparse) qa["is_sparse"] = true;
            if (!qa.empty()) {
                prop_schema["x-autoschema"] = qa;
            }
        }

        properties[field_name] = std::move(prop_schema);

        if (fd.presence >= config_.required_threshold) {
            required_arr.push_back(field_name);
        }
    }

    schema["properties"] = properties;
    if (!required_arr.empty()) {
        schema["required"] = required_arr;
    }
    schema["additionalProperties"] = config_.additional_properties;

    if (config_.extensions) {
        json ext;
        ext["count"] = rt.count;

        json ctx_arr = json::array();
        for (const auto& ctx : rt.contexts) {
            ctx_arr.push_back(ctx.str());
        }
        ext["contexts"] = ctx_arr;
        ext["confidence"] = rt.confidence;

        if (rt.discriminator.has_value()) {
            ext["discriminator"] = {
                {"field", rt.discriminator->field},
                {"value", rt.discriminator->value}
            };
        }

        schema["x-autoschema"] = ext;
    }

    return schema;
}

std::string JsonSchemaSerializer::generate_description(const RegisteredType& rt) const {
    std::string desc = std::to_string(rt.count) + " records";

    if (rt.discriminator.has_value() && !rt.discriminator->value.empty()) {
        desc += " (" + rt.discriminator->field + "=" + rt.discriminator->value + ")";
    }

    // Collect field names sorted alphabetically
    std::vector<std::string> field_names;
    field_names.reserve(rt.field_descriptors.size());
    for (const auto& [field_id, fd] : rt.field_descriptors) {
        field_names.push_back(intern_.resolve(field_id));
    }
    std::sort(field_names.begin(), field_names.end());

    if (!field_names.empty()) {
        desc += ", fields: ";
        for (size_t i = 0; i < field_names.size(); ++i) {
            if (i > 0) desc += ", ";
            desc += field_names[i];
        }
    }

    return desc;
}

json JsonSchemaSerializer::serialize(const TypeRegistry& registry,
                                     size_t total_records,
                                     InputFormat format,
                                     const OutputFilter& filter) const {
    json output;
    output["$schema"] = "https://json-schema.org/draft/2020-12/schema";

    if (config_.extensions) {
        output["x-autoschema-meta"] = {
            {"total_records", total_records},
            {"input_format", format_string(format)}
        };
    }

    // Build list of included type indices
    std::vector<size_t> included_indices;
    for (size_t i = 0; i < registry.size(); ++i) {
        const auto& rt = registry.at(i);
        bool pass = true;
        if (filter.min_records > 0 && rt.count < filter.min_records) pass = false;
        if (!filter.type_filter.empty()) {
            bool match = false;
            for (const auto& ctx : rt.contexts) {
                if (ctx.str().substr(0, filter.type_filter.size()) == filter.type_filter) {
                    match = true;
                    break;
                }
            }
            if (!match) pass = false;
        }
        if (pass) included_indices.push_back(i);
    }

    // Compute type names and handle collisions
    // First pass: collect candidate names and count collisions
    std::map<std::string, size_t> name_counts;
    std::map<size_t, std::string> candidate_names;
    for (size_t i : included_indices) {
        const auto& rt = registry.at(i);
        std::string name;
        if (rt.discriminator.has_value() && !rt.discriminator->value.empty()) {
            name = rt.discriminator->value;
        } else if (!rt.contexts.empty()) {
            const std::string& ctx = rt.contexts[0].str();
            auto dot_pos = ctx.rfind('.');
            if (dot_pos != std::string::npos) {
                name = ctx.substr(dot_pos + 1);
            } else {
                name = ctx;
            }
            auto bracket_pos = name.find('[');
            if (bracket_pos != std::string::npos) {
                name = name.substr(0, bracket_pos);
            }
        }
        if (name.empty()) {
            name = "type_" + std::to_string(i);
        }
        candidate_names[i] = name;
        name_counts[name]++;
    }

    // Second pass: resolve collisions
    std::map<size_t, std::string> type_names;
    for (size_t i : included_indices) {
        std::string name = candidate_names[i];
        if (name_counts[name] > 1) {
            name = name + "_" + std::to_string(i);
        }
        type_names[i] = name;
    }

    // Build $defs
    json defs = json::object();
    for (size_t i : included_indices) {
        const auto& rt = registry.at(i);
        json type_schema = type_to_schema(rt, type_names);

        // Apply fields filter to properties
        if (!filter.fields_filter.empty() && type_schema.contains("properties")) {
            json filtered_props = json::object();
            json filtered_required = json::array();
            for (auto& [key, val] : type_schema["properties"].items()) {
                if (filter.fields_filter.count(key)) {
                    filtered_props[key] = val;
                }
            }
            type_schema["properties"] = filtered_props;
            if (type_schema.contains("required")) {
                for (const auto& r : type_schema["required"]) {
                    if (filter.fields_filter.count(r.get<std::string>())) {
                        filtered_required.push_back(r);
                    }
                }
                if (filtered_required.empty()) {
                    type_schema.erase("required");
                } else {
                    type_schema["required"] = filtered_required;
                }
            }
        }

        // Add title: capitalize first letter of the type name
        std::string title = type_names[i];
        if (!title.empty()) {
            title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
        }
        type_schema["title"] = title;
        type_schema["description"] = generate_description(rt);
        defs[type_names[i]] = std::move(type_schema);
    }
    if (!defs.empty()) {
        output["$defs"] = defs;
    }

    // Root schema
    std::vector<size_t> root_type_indices;
    for (size_t i : included_indices) {
        for (const auto& ctx : registry.at(i).contexts) {
            if (ctx.str() == "root") {
                root_type_indices.push_back(i);
                break;
            }
        }
    }

    if (root_type_indices.size() == 1) {
        output["$ref"] = "#/$defs/" + type_names[root_type_indices[0]];
    } else if (root_type_indices.size() > 1) {
        json one_of = json::array();
        for (size_t idx : root_type_indices) {
            one_of.push_back({{"$ref", "#/$defs/" + type_names[idx]}});
        }
        output["oneOf"] = one_of;

        // Check if all root types share a discriminator field
        std::string disc_field;
        bool all_have_disc = true;
        for (size_t idx : root_type_indices) {
            const auto& rt = registry.at(idx);
            if (!rt.discriminator.has_value()) {
                all_have_disc = false;
                break;
            }
            if (disc_field.empty()) {
                disc_field = rt.discriminator->field;
            } else if (rt.discriminator->field != disc_field) {
                all_have_disc = false;
                break;
            }
        }
        if (all_have_disc && !disc_field.empty()) {
            // Standard OpenAPI 3.1 discriminator
            json mapping = json::object();
            for (size_t idx : root_type_indices) {
                const auto& rt = registry.at(idx);
                mapping[rt.discriminator->value] = "#/$defs/" + type_names[idx];
            }
            output["discriminator"] = {
                {"propertyName", disc_field},
                {"mapping", mapping}
            };

            // Legacy extension (only when extensions enabled)
            if (config_.extensions) {
                output["x-autoschema-discriminator"] = {{"propertyName", disc_field}};
            }
        }
    }

    return output;
}

} // namespace autoschema
