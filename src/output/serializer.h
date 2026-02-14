// src/output/serializer.h
#pragma once

#include "analysis/type_registry.h"
#include "analysis/string_intern.h"
#include "parser/parse_result.h"
#include <nlohmann/json.hpp>

namespace autoschema {

class Serializer {
public:
    explicit Serializer(const StringInternTable& intern);

    // Serialize analysis results to the output JSON format.
    // registry: the TypeRegistry after Pass 4 (with FieldDescriptors)
    // total_records: number of input records
    // format: detected input format
    nlohmann::json serialize(const TypeRegistry& registry,
                             size_t total_records,
                             InputFormat format) const;

private:
    nlohmann::json serialize_field(const FieldDescriptor& fd) const;
    static nlohmann::json serialize_type_ref(const TypeRef& ref);
    const StringInternTable& intern_;
};

} // namespace autoschema
