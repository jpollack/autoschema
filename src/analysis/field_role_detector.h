// src/analysis/field_role_detector.h
#pragma once

#include "analysis/field_descriptor.h"
#include <string>
#include <string_view>

namespace autoschema {

// Detects field roles (identifier, timestamp) from field name and statistics.
class FieldRoleDetector {
public:
    // Returns "identifier", "timestamp", or empty string.
    static std::string detect(std::string_view field_name, const FieldDescriptor& fd);

private:
    static bool has_identifier_name(std::string_view name);
    static bool has_timestamp_name(std::string_view name);
};

} // namespace autoschema
