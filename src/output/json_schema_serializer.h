// src/output/json_schema_serializer.h
#pragma once

#include "analysis/type_registry.h"
#include "parser/parse_result.h"
#include <nlohmann/json.hpp>
#include <string>

namespace autoschema {

struct JsonSchemaConfig {
    double required_threshold = 0.95;
    bool extensions = true;
    bool additional_properties = true;
};

class JsonSchemaSerializer {
public:
    explicit JsonSchemaSerializer(const JsonSchemaConfig& config = {});

    nlohmann::json serialize(const TypeRegistry& registry,
                             size_t total_records,
                             InputFormat format) const;

private:
    // Generate a name for a type to use in $defs
    std::string type_name(const RegisteredType& rt, size_t index,
                          const std::map<std::string, size_t>& name_counts) const;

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

    // Map autoschema format strings to JSON Schema format strings
    static std::string map_format(const std::string& format);

    // Convert InputFormat to string
    static std::string format_string(InputFormat format);

    JsonSchemaConfig config_;
};

} // namespace autoschema
