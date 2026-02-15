// src/output/serializer.cpp
#include "output/serializer.h"

using json = nlohmann::json;

namespace autoschema {

Serializer::Serializer(const StringInternTable& intern) : intern_(intern) {}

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
        case InputFormat::multi_file:    format_str = "multi_file"; break;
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

    // Find all types that have "root" in their contexts
    std::vector<size_t> root_type_indices;
    for (size_t i = 0; i < registry.size(); ++i) {
        for (const auto& ctx : registry.at(i).contexts) {
            if (ctx.str() == "root") {
                root_type_indices.push_back(i);
                break;
            }
        }
    }

    if (root_type_indices.size() == 1) {
        root_obj["type"] = root_type_indices[0];
    } else if (root_type_indices.size() > 1) {
        json types_arr = json::array();
        size_t total_root_objects = 0;
        for (size_t idx : root_type_indices) {
            total_root_objects += registry.at(idx).count;
        }
        for (size_t idx : root_type_indices) {
            double freq = total_root_objects > 0
                ? static_cast<double>(registry.at(idx).count) /
                  static_cast<double>(total_root_objects)
                : 0.0;
            types_arr.push_back({{"type", idx}, {"frequency", freq}, {"count", registry.at(idx).count}});
        }
        root_obj["types"] = types_arr;
    }

    output["root"] = root_obj;

    return output;
}

json Serializer::serialize_type_ref(const TypeRef& ref) {
    if (ref.is_primitive) {
        return json(ref.primitive_name);
    }
    return json(ref.type_index);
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
        field["type"] = serialize_type_ref(fd.uniform_type);
    } else {
        json types_arr = json::array();
        for (const auto& tf : fd.mixed_types) {
            types_arr.push_back({
                {"type", serialize_type_ref(tf.type_ref)},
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
            field["element_type"] = serialize_type_ref(fd.uniform_element_type);
        } else {
            json elem_types = json::array();
            for (const auto& tf : fd.mixed_element_types) {
                elem_types.push_back({
                    {"type", serialize_type_ref(tf.type_ref)},
                    {"frequency", tf.frequency}
                });
            }
            field["element_types"] = elem_types;
        }
    }

    return field;
}

} // namespace autoschema
