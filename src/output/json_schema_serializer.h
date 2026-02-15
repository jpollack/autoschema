// src/output/json_schema_serializer.h
#pragma once

#include "analysis/type_registry.h"
#include "analysis/string_intern.h"
#include "parser/parse_result.h"
#include "output/serializer.h"
#include <nlohmann/json.hpp>
#include <string>

namespace autoschema {

struct JsonSchemaConfig {
    double required_threshold = 0.95;
    bool extensions = true;
    bool additional_properties = true;
    bool quality_annotations = false;
};

class JsonSchemaSerializer {
public:
    explicit JsonSchemaSerializer(const StringInternTable& intern,
                                  const JsonSchemaConfig& config = {});

    nlohmann::json serialize(const TypeRegistry& registry,
                             size_t total_records,
                             InputFormat format,
                             const OutputFilter& filter = {}) const;

private:
    // Convert a RegisteredType to a JSON Schema object definition
    nlohmann::json type_to_schema(const RegisteredType& rt,
                                  const std::map<size_t, std::string>& type_names) const;

    // Convert a FieldDescriptor to a JSON Schema property
    nlohmann::json field_to_schema(const FieldDescriptor& fd,
                                   const std::map<size_t, std::string>& type_names) const;

    // Convert a primitive type name to a JSON Schema type
    nlohmann::json primitive_to_schema(const std::string& type_name,
                                       const FieldDescriptor& fd,
                                       const std::map<size_t, std::string>& type_names) const;

    // Generate a human-readable description for a type
    std::string generate_description(const RegisteredType& rt) const;

    // Map autoschema format strings to JSON Schema format strings
    static std::string map_format(const std::string& format);

    // Convert InputFormat to string
    static std::string format_string(InputFormat format);

    const StringInternTable& intern_;
    JsonSchemaConfig config_;
};

} // namespace autoschema
