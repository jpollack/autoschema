// src/analysis/field_role_detector.cpp
#include "analysis/field_role_detector.h"
#include "analysis/cardinality_classifier.h"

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

bool starts_with_ci(std::string_view name, std::string_view prefix) {
    if (prefix.size() > name.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        char a = name[i];
        char b = prefix[i];
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return false;
    }
    return true;
}

bool equals_ci(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    return starts_with_ci(a, b);
}

} // anonymous namespace

bool FieldRoleDetector::has_identifier_name(std::string_view name) {
    if (equals_ci(name, "id")) return true;
    if (equals_ci(name, "pk")) return true;
    if (equals_ci(name, "key")) return true;
    if (ends_with_ci(name, "_id")) return true;
    if (ends_with_ci(name, "Id")) return true;
    if (ends_with_ci(name, "_key")) return true;
    return false;
}

bool FieldRoleDetector::has_timestamp_name(std::string_view name) {
    if (contains_ci(name, "timestamp")) return true;
    if (contains_ci(name, "time")) return true;
    if (ends_with_ci(name, "_at")) return true;
    if (ends_with_ci(name, "_date")) return true;
    if (ends_with_ci(name, "_ts")) return true;
    if (starts_with_ci(name, "created")) return true;
    if (starts_with_ci(name, "updated")) return true;
    return false;
}

std::string FieldRoleDetector::detect(std::string_view field_name, const FieldDescriptor& fd) {
    // Check identifier: name match + (unique string cardinality OR all-integer continuous)
    if (has_identifier_name(field_name)) {
        bool is_unique_string = fd.has_string_stats && fd.cardinality == Cardinality::unique;
        bool is_continuous_int = fd.has_number_stats && fd.is_integer &&
                                 fd.num_cardinality == "continuous";
        if (is_unique_string || is_continuous_int) {
            return "identifier";
        }
    }

    // Check timestamp: name match + (epoch numeric format OR date-time/date/time string format)
    if (has_timestamp_name(field_name)) {
        bool has_epoch = fd.has_number_stats &&
                         (fd.num_format == "epoch_seconds" || fd.num_format == "epoch_millis");
        bool has_date_format = fd.has_string_stats &&
                               (fd.format == "date-time" || fd.format == "date" || fd.format == "time");
        if (has_epoch || has_date_format) {
            return "timestamp";
        }
    }

    return "";
}

} // namespace autoschema
