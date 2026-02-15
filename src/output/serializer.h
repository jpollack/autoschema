// src/output/serializer.h
#pragma once

#include "analysis/type_registry.h"
#include "analysis/string_intern.h"
#include "parser/parse_result.h"
#include <nlohmann/json.hpp>
#include <string>
#include <vector>
#include <set>

namespace autoschema {

struct OutputFilter {
    std::string type_filter;            // only types with context starting with this prefix
    std::set<std::string> fields_filter; // only include these fields (empty = all)
    size_t min_records = 0;             // omit types with count < N
};

class Serializer {
public:
    explicit Serializer(const StringInternTable& intern);

    void set_quality_annotations(bool v) { quality_annotations_ = v; }

    // Serialize analysis results to the output JSON format.
    nlohmann::json serialize(const TypeRegistry& registry,
                             size_t total_records,
                             InputFormat format,
                             const OutputFilter& filter = {}) const;

private:
    nlohmann::json serialize_field(const FieldDescriptor& fd) const;
    static nlohmann::json serialize_type_ref(const TypeRef& ref,
                                              const std::map<size_t, size_t>& index_map);
    bool type_passes_filter(const RegisteredType& rt, const OutputFilter& filter) const;
    const StringInternTable& intern_;
    bool quality_annotations_ = false;
};

} // namespace autoschema
