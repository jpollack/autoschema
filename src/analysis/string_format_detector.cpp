// src/analysis/string_format_detector.cpp
#include "analysis/string_format_detector.h"
#include <nlohmann/json.hpp>
#include <regex>
#include <set>

namespace autoschema {

namespace {

// Compiled regex patterns (lazily initialized via static locals).
const std::regex& uuid_regex() {
    static const std::regex r(
        "^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$");
    return r;
}

const std::regex& email_regex() {
    static const std::regex r(
        "^[a-zA-Z0-9._%+\\-]+@[a-zA-Z0-9.\\-]+\\.[a-zA-Z]{2,}$");
    return r;
}

const std::regex& ipv4_regex() {
    static const std::regex r(
        "^((25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)\\.){3}(25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)$");
    return r;
}

const std::regex& ipv6_regex() {
    static const std::regex r(
        "^([0-9a-fA-F]{1,4}:){7}[0-9a-fA-F]{1,4}$");
    return r;
}

const std::regex& datetime_regex() {
    static const std::regex r(
        "^\\d{4}-\\d{2}-\\d{2}[T ]\\d{2}:\\d{2}:\\d{2}(\\.\\d+)?(Z|[+\\-]\\d{2}:\\d{2})?$");
    return r;
}

const std::regex& date_regex() {
    static const std::regex r("^\\d{4}-\\d{2}-\\d{2}$");
    return r;
}

const std::regex& time_regex() {
    static const std::regex r(
        "^\\d{2}:\\d{2}:\\d{2}(\\.\\d+)?(Z|[+\\-]\\d{2}:\\d{2})?$");
    return r;
}

const std::regex& duration_regex() {
    // ISO 8601 duration: P followed by at least one date or time component.
    // We use alternation to require at least one component is present.
    static const std::regex r(
        "^P(\\d+Y(\\d+M)?(\\d+D)?(T(\\d+H)?(\\d+M)?(\\d+(\\.\\d+)?S)?)?|"
        "(\\d+M)(\\d+D)?(T(\\d+H)?(\\d+M)?(\\d+(\\.\\d+)?S)?)?|"
        "(\\d+D)(T(\\d+H)?(\\d+M)?(\\d+(\\.\\d+)?S)?)?|"
        "T(\\d+H(\\d+M)?(\\d+(\\.\\d+)?S)?|"
        "(\\d+M)(\\d+(\\.\\d+)?S)?|"
        "\\d+(\\.\\d+)?S))$");
    return r;
}

const std::regex& uri_regex() {
    static const std::regex r("^[a-zA-Z][a-zA-Z0-9+\\-.]*://[^\\s]+$");
    return r;
}

bool is_valid_json(const std::string& value) {
    // Must be a compound type (object or array) to count as JSON-in-string.
    // Plain strings, numbers, booleans, null are not interesting.
    if (value.empty()) return false;
    char first = value[0];
    if (first != '{' && first != '[') return false;
    return nlohmann::json::accept(value);
}

bool test_format(const std::string& value, const std::string& format) {
    if (format == "uuid") return std::regex_match(value, uuid_regex());
    if (format == "email") return std::regex_match(value, email_regex());
    if (format == "ipv4") return std::regex_match(value, ipv4_regex());
    if (format == "ipv6") return std::regex_match(value, ipv6_regex());
    if (format == "date-time") return std::regex_match(value, datetime_regex());
    if (format == "date") return std::regex_match(value, date_regex());
    if (format == "time") return std::regex_match(value, time_regex());
    if (format == "duration") return std::regex_match(value, duration_regex());
    if (format == "uri") return std::regex_match(value, uri_regex());
    if (format == "json") return is_valid_json(value);
    return false;
}

} // anonymous namespace

const std::vector<std::string>& StringFormatDetector::format_priority() {
    static const std::vector<std::string> formats = {
        "uuid", "email", "ipv4", "ipv6", "date-time",
        "date", "time", "duration", "uri", "json"
    };
    return formats;
}

bool StringFormatDetector::matches_format(const std::string& value,
                                           const std::string& format) {
    return test_format(value, format);
}

std::string StringFormatDetector::detect(const std::vector<std::string>& values) {
    if (values.empty()) return "";

    // Initialize candidate set with all formats
    std::set<std::string> candidates(format_priority().begin(),
                                      format_priority().end());

    for (const auto& value : values) {
        std::set<std::string> still_valid;
        for (const auto& format : candidates) {
            if (test_format(value, format)) {
                still_valid.insert(format);
            }
        }
        candidates = std::move(still_valid);
        if (candidates.empty()) return "";
    }

    // Return the most specific matching format (first in priority order)
    for (const auto& format : format_priority()) {
        if (candidates.count(format)) {
            return format;
        }
    }
    return "";
}

} // namespace autoschema
