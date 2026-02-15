// src/analysis/numeric_format_detector.h
#pragma once

#include <string>
#include <string_view>

namespace autoschema {

// Detects semantic numeric formats from computed statistics and field name.
// Returns format string or empty string if no format detected.
// Priority: epoch_seconds > epoch_millis > percentage_fraction > percentage_whole > port
class NumericFormatDetector {
public:
    static std::string detect(double min, double max, bool is_integer,
                              size_t count, std::string_view field_name);

private:
    static bool has_epoch_name_hint(std::string_view name);
    static bool has_port_name_hint(std::string_view name);
    static bool has_percentage_name_hint(std::string_view name);
};

} // namespace autoschema
