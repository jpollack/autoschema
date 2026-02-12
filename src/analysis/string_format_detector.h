// src/analysis/string_format_detector.h
#pragma once

#include <string>
#include <vector>

namespace autoschema {

// Detects string formats by testing values against priority-ordered patterns.
// Returns the most specific matching format, or empty string if none matches all values.
// Priority: uuid, email, ipv4, ipv6, date-time, date, time, duration, uri, json.
class StringFormatDetector {
public:
    // Test all values against all format candidates with early elimination.
    // Returns format name or empty string.
    static std::string detect(const std::vector<std::string>& values);

    // Test a single value against a specific format.
    static bool matches_format(const std::string& value, const std::string& format);

    // All supported formats in priority order.
    static const std::vector<std::string>& format_priority();
};

} // namespace autoschema
