// src/output/serializer.cpp
#include "output/serializer.h"
#include <map>

using json = nlohmann::json;

namespace autoschema {

Serializer::Serializer(const StringInternTable& intern) : intern_(intern) {}

bool Serializer::type_passes_filter(const RegisteredType& rt, const OutputFilter& filter) const {
    if (filter.min_records > 0 && rt.count < filter.min_records) return false;
    if (!filter.type_filter.empty()) {
        bool match = false;
        for (const auto& ctx : rt.contexts) {
            if (ctx.str().substr(0, filter.type_filter.size()) == filter.type_filter) {
                match = true;
                break;
            }
        }
        if (!match) return false;
    }
    return true;
}

json Serializer::serialize_type_ref(const TypeRef& ref,
                                     const std::map<size_t, size_t>& index_map) {
    if (ref.is_primitive) {
        return json(ref.primitive_name);
    }
    auto it = index_map.find(ref.type_index);
    if (it != index_map.end()) {
        return json(it->second);
    }
    // Referenced type was filtered out — emit as generic "object"
    return json("object");
}

json Serializer::serialize(const TypeRegistry& registry,
                           size_t total_records,
                           InputFormat format,
                           const OutputFilter& filter) const {
    json output;

    // Meta
    std::string format_str;
    switch (format) {
        case InputFormat::ndjson:        format_str = "ndjson"; break;
        case InputFormat::json_array:    format_str = "json_array"; break;
        case InputFormat::single_object: format_str = "single_object"; break;
        case InputFormat::multi_file:    format_str = "multi_file"; break;
        case InputFormat::empty:         format_str = "empty"; break;
    }
    output["meta"] = {{"total_records", total_records}, {"input_format", format_str}};

    // Build list of included type indices and re-index map
    std::vector<size_t> included_indices;
    std::map<size_t, size_t> index_map;  // old index -> new index
    for (size_t i = 0; i < registry.size(); ++i) {
        if (type_passes_filter(registry.at(i), filter)) {
            index_map[i] = included_indices.size();
            included_indices.push_back(i);
        }
    }

    // Types
    json types_array = json::array();
    for (size_t new_idx = 0; new_idx < included_indices.size(); ++new_idx) {
        size_t orig_idx = included_indices[new_idx];
        const auto& rt = registry.at(orig_idx);
        json type_obj;

        // Contexts
        json ctx_arr = json::array();
        for (const auto& ctx : rt.contexts) {
            ctx_arr.push_back(ctx.str());
        }
        type_obj["contexts"] = ctx_arr;

        // Count
        type_obj["count"] = rt.count;

        // Signature
        if (!rt.signature.empty()) {
            type_obj["signature"] = rt.signature;
        }

        // Discriminator
        if (rt.discriminator.has_value()) {
            type_obj["discriminator"] = {
                {"field", rt.discriminator->field},
                {"value", rt.discriminator->value}
            };
        } else {
            type_obj["discriminator"] = nullptr;
        }

        // Resolve field IDs to strings for output
        json fields_obj = json::object();
        for (const auto& [field_id, fd] : rt.field_descriptors) {
            const std::string& field_name = intern_.resolve(field_id);
            if (!filter.fields_filter.empty() &&
                filter.fields_filter.find(field_name) == filter.fields_filter.end()) {
                continue;
            }
            fields_obj[field_name] = serialize_field(fd);
        }
        type_obj["fields"] = fields_obj;

        // Confidence (only include when < 1.0 to keep output clean)
        if (rt.confidence < 1.0) {
            type_obj["confidence"] = rt.confidence;
        }

        types_array.push_back(std::move(type_obj));
    }
    output["types"] = types_array;

    // Root descriptor
    json root_obj;
    root_obj["count"] = total_records;

    // Find all included types that have "root" in their contexts
    std::vector<size_t> root_type_new_indices;
    for (size_t new_idx = 0; new_idx < included_indices.size(); ++new_idx) {
        const auto& rt = registry.at(included_indices[new_idx]);
        for (const auto& ctx : rt.contexts) {
            if (ctx.str() == "root") {
                root_type_new_indices.push_back(new_idx);
                break;
            }
        }
    }

    if (root_type_new_indices.size() == 1) {
        root_obj["type"] = root_type_new_indices[0];
    } else if (root_type_new_indices.size() > 1) {
        json types_arr = json::array();
        size_t total_root_objects = 0;
        for (size_t new_idx : root_type_new_indices) {
            total_root_objects += registry.at(included_indices[new_idx]).count;
        }
        for (size_t new_idx : root_type_new_indices) {
            const auto& rt = registry.at(included_indices[new_idx]);
            double freq = total_root_objects > 0
                ? static_cast<double>(rt.count) /
                  static_cast<double>(total_root_objects)
                : 0.0;
            types_arr.push_back({{"type", new_idx}, {"frequency", freq}, {"count", rt.count}});
        }
        root_obj["types"] = types_arr;
    }

    output["root"] = root_obj;

    return output;
}

json Serializer::serialize_field(const FieldDescriptor& fd) const {
    json field;
    field["presence"] = fd.presence;
    field["count"] = fd.count;
    if (fd.null_count > 0) {
        field["null_count"] = fd.null_count;
        field["null_rate"] = fd.null_rate;
    }

    // Type information: singular vs plural
    if (fd.is_uniform_type) {
        // For type refs in fields, we don't re-index (they reference within the same output)
        if (fd.uniform_type.is_primitive) {
            field["type"] = fd.uniform_type.primitive_name;
        } else {
            field["type"] = fd.uniform_type.type_index;
        }
    } else {
        json types_arr = json::array();
        for (const auto& tf : fd.mixed_types) {
            json ref;
            if (tf.type_ref.is_primitive) {
                ref = tf.type_ref.primitive_name;
            } else {
                ref = tf.type_ref.type_index;
            }
            types_arr.push_back({
                {"type", ref},
                {"frequency", tf.frequency}
            });
        }
        field["types"] = types_arr;
    }

    // String stats
    if (fd.has_string_stats) {
        // Cardinality label
        switch (fd.cardinality) {
            case Cardinality::constant:    field["cardinality"] = "constant"; break;
            case Cardinality::categorical: field["cardinality"] = "categorical"; break;
            case Cardinality::unique:      field["cardinality"] = "unique"; break;
            case Cardinality::freeform:    field["cardinality"] = "freeform"; break;
            case Cardinality::empty:       break;  // omit if empty
        }
        field["unique_values"] = fd.unique_values;
        field["min_length"] = fd.min_length;
        field["max_length"] = fd.max_length;
        if (!fd.format.empty()) {
            field["format"] = fd.format;
        }
        if (fd.cardinality == Cardinality::constant ||
            fd.cardinality == Cardinality::categorical) {
            json dist = json::object();
            for (const auto& [val, freq] : fd.value_distribution) {
                dist[val] = freq;
            }
            field["value_distribution"] = dist;
        }
        if (!fd.sample_values.empty()) {
            field["sample_values"] = fd.sample_values;
        }
    }

    // Number stats
    if (fd.has_number_stats) {
        if (fd.is_integer) {
            field["min"] = static_cast<int64_t>(fd.num_min);
            field["max"] = static_cast<int64_t>(fd.num_max);
        } else {
            field["min"] = fd.num_min;
            field["max"] = fd.num_max;
        }
        field["mean"] = fd.num_mean;
        field["stddev"] = fd.stddev;
        field["is_integer"] = fd.is_integer;
        field["unique_values"] = fd.num_unique_values;
        if (!fd.num_cardinality.empty()) {
            field["num_cardinality"] = fd.num_cardinality;
        }
        if (!fd.num_format.empty()) {
            field["num_format"] = fd.num_format;
        }
        if (fd.has_percentiles) {
            if (fd.is_integer) {
                field["p50"] = static_cast<int64_t>(fd.p50);
                field["p95"] = static_cast<int64_t>(fd.p95);
                field["p99"] = static_cast<int64_t>(fd.p99);
            } else {
                field["p50"] = fd.p50;
                field["p95"] = fd.p95;
                field["p99"] = fd.p99;
            }
        }
    }

    // Boolean stats
    if (fd.has_boolean_stats) {
        field["true_rate"] = fd.true_rate;
    }

    // Array stats
    if (fd.has_array_stats) {
        field["length"] = {
            {"min", fd.length_min},
            {"max", fd.length_max},
            {"mean", fd.length_mean}
        };

        if (fd.has_uniform_element_type) {
            if (fd.uniform_element_type.is_primitive) {
                field["element_type"] = fd.uniform_element_type.primitive_name;
            } else {
                field["element_type"] = fd.uniform_element_type.type_index;
            }
        } else {
            json elem_types = json::array();
            for (const auto& tf : fd.mixed_element_types) {
                json ref;
                if (tf.type_ref.is_primitive) {
                    ref = tf.type_ref.primitive_name;
                } else {
                    ref = tf.type_ref.type_index;
                }
                elem_types.push_back({
                    {"type", ref},
                    {"frequency", tf.frequency}
                });
            }
            field["element_types"] = elem_types;
        }
    }

    // Quality annotations (gated)
    if (quality_annotations_) {
        if (!fd.field_role.empty()) {
            field["field_role"] = fd.field_role;
        }
        if (fd.empty_string_count > 0) {
            field["empty_string_count"] = fd.empty_string_count;
            field["empty_string_rate"] = fd.empty_string_rate;
        }
        if (fd.estimated_outlier_rate > 0.0) {
            field["estimated_outlier_rate"] = fd.estimated_outlier_rate;
        }
        if (fd.is_sparse) {
            field["is_sparse"] = true;
        }
    }

    return field;
}

} // namespace autoschema
