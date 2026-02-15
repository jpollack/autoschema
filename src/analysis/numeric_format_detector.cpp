// src/analysis/numeric_format_detector.cpp
#include "analysis/numeric_format_detector.h"

namespace autoschema {

namespace {

bool contains_ci(std::string_view haystack, std::string_view needle) {
    if (needle.size() > haystack.size()) return false;
    for (size_t i = 0; i <= haystack.size() - needle.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            char h = haystack[i + j];
            char n = needle[j];
            if (h >= 'A' && h <= 'Z') h += 32;
            if (n >= 'A' && n <= 'Z') n += 32;
            if (h != n) { match = false; break; }
        }
        if (match) return true;
    }
    return false;
}

bool ends_with_ci(std::string_view name, std::string_view suffix) {
    if (suffix.size() > name.size()) return false;
    for (size_t i = 0; i < suffix.size(); ++i) {
        char a = name[name.size() - suffix.size() + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return false;
    }
    return true;
}

} // anonymous namespace

bool NumericFormatDetector::has_epoch_name_hint(std::string_view name) {
    return contains_ci(name, "time") ||
           contains_ci(name, "timestamp") ||
           ends_with_ci(name, "_at") ||
           ends_with_ci(name, "_date") ||
           contains_ci(name, "created") ||
           contains_ci(name, "updated") ||
           contains_ci(name, "epoch") ||
           ends_with_ci(name, "_ts");
}

bool NumericFormatDetector::has_port_name_hint(std::string_view name) {
    return contains_ci(name, "port");
}

bool NumericFormatDetector::has_percentage_name_hint(std::string_view name) {
    return contains_ci(name, "percent") ||
           contains_ci(name, "pct") ||
           contains_ci(name, "ratio") ||
           contains_ci(name, "rate") ||
           contains_ci(name, "completion") ||
           contains_ci(name, "progress") ||
           contains_ci(name, "coverage");
}

std::string NumericFormatDetector::detect(double min, double max, bool is_integer,
                                           size_t count, std::string_view field_name) {
    if (count < 2) return "";

    // Epoch seconds: integers in [1e9, 2e9]
    if (is_integer && min >= 1e9 && max <= 2e9) {
        return "epoch_seconds";
    }

    // Epoch milliseconds: integers in [1e12, 2e12]
    if (is_integer && min >= 1e12 && max <= 2e12) {
        return "epoch_millis";
    }

    // Percentage fraction: non-integers in [0.0, 1.0]
    if (!is_integer && min >= 0.0 && max <= 1.0) {
        return "percentage_fraction";
    }

    // Percentage whole: integers in [0, 100] with name hint
    if (is_integer && min >= 0.0 && max <= 100.0 && has_percentage_name_hint(field_name)) {
        return "percentage_whole";
    }

    // Port number: integers in [0, 65535] with name hint
    if (is_integer && min >= 0.0 && max <= 65535.0 && has_port_name_hint(field_name)) {
        return "port";
    }

    return "";
}

} // namespace autoschema
