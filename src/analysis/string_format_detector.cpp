// src/analysis/string_format_detector.cpp
#include "analysis/string_format_detector.h"
#include <nlohmann/json.hpp>
#include <set>

namespace autoschema {

namespace {

// Format matchers: hand-rolled for high-frequency formats, regex for the rest.
bool is_uuid(const std::string& s) {
    // UUID format: 8-4-4-4-12 hex chars with hyphens at positions 8,13,18,23
    if (s.size() != 36) return false;
    for (size_t i = 0; i < 36; ++i) {
        char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
        } else {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
                return false;
        }
    }
    return true;
}

bool is_email(const std::string& s) {
    // Email: local@domain.tld
    // Local: [a-zA-Z0-9._%+-]+
    // Domain: [a-zA-Z0-9.-]+ with at least one dot
    // TLD: [a-zA-Z]{2,}
    if (s.empty()) return false;

    // Find the @ sign (must be exactly one)
    size_t at_pos = std::string::npos;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '@') {
            if (at_pos != std::string::npos) return false; // multiple @
            at_pos = i;
        }
    }
    if (at_pos == std::string::npos || at_pos == 0) return false;

    // Validate local part: [a-zA-Z0-9._%+-]+
    for (size_t i = 0; i < at_pos; ++i) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' ||
              c == '%' || c == '+' || c == '-'))
            return false;
    }

    // Validate domain part
    size_t domain_start = at_pos + 1;
    if (domain_start >= s.size()) return false;

    // Find last dot for TLD check
    size_t last_dot = std::string::npos;
    for (size_t i = domain_start; i < s.size(); ++i) {
        char c = s[i];
        if (c == '.') {
            last_dot = i;
        } else if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     (c >= '0' && c <= '9') || c == '-')) {
            return false;
        }
    }

    // Must have at least one dot in domain
    if (last_dot == std::string::npos || last_dot <= domain_start) return false;

    // TLD must be >= 2 alpha characters
    size_t tld_start = last_dot + 1;
    size_t tld_len = s.size() - tld_start;
    if (tld_len < 2) return false;
    for (size_t i = tld_start; i < s.size(); ++i) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')))
            return false;
    }

    return true;
}

bool is_ipv4(const std::string& s) {
    // IPv4: four dot-separated decimal octets, each 0-255
    if (s.empty()) return false;

    int octet_count = 0;
    int current_octet = 0;
    int digit_count = 0;

    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            current_octet = current_octet * 10 + (c - '0');
            digit_count++;
            if (digit_count > 3) return false;
        } else if (c == '.') {
            if (digit_count == 0) return false;
            if (current_octet > 255) return false;
            octet_count++;
            if (octet_count > 3) return false;
            current_octet = 0;
            digit_count = 0;
        } else {
            return false;
        }
    }

    // Check final octet
    if (digit_count == 0) return false;
    if (current_octet > 255) return false;
    octet_count++;

    return octet_count == 4;
}

bool is_hex_char(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool is_ipv4_substr(const std::string& s, size_t start) {
    // Validate a dotted-decimal IPv4 address from s[start] to end of string.
    int octet_count = 0;
    int current = 0;
    int digits = 0;
    for (size_t i = start; i < s.size(); ++i) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            current = current * 10 + (c - '0');
            digits++;
            if (digits > 3) return false;
        } else if (c == '.') {
            if (digits == 0 || current > 255) return false;
            octet_count++;
            if (octet_count > 3) return false;
            current = 0;
            digits = 0;
        } else {
            return false;
        }
    }
    if (digits == 0 || current > 255) return false;
    octet_count++;
    return octet_count == 4;
}

bool is_ipv6(const std::string& s) {
    if (s.empty() || s.size() > 45) return false;

    bool seen_double_colon = false;
    int group_count = 0;
    size_t i = 0;

    // Handle leading ::
    if (s.size() >= 2 && s[0] == ':' && s[1] == ':') {
        seen_double_colon = true;
        i = 2;
        if (i == s.size()) return true;  // "::" alone
    }

    while (i < s.size()) {
        size_t hex_start = i;
        while (i < s.size() && is_hex_char(s[i])) i++;
        size_t hex_len = i - hex_start;

        if (hex_len == 0) return false;

        if (hex_len > 4) {
            // Might be start of IPv4-mapped suffix — backtrack and try
            if (is_ipv4_substr(s, hex_start)) {
                group_count += 2;
                i = s.size();
                break;
            }
            return false;
        }

        group_count++;

        if (i == s.size()) break;

        if (s[i] == ':') {
            i++;
            if (i < s.size() && s[i] == ':') {
                if (seen_double_colon) return false;
                seen_double_colon = true;
                i++;
                if (i == s.size()) break;  // trailing ::
            }
        } else if (s[i] == '.') {
            // This hex group was actually the start of an IPv4 suffix
            if (is_ipv4_substr(s, hex_start)) {
                group_count += 1;  // already counted 1, IPv4 = 2 groups total
                i = s.size();
                break;
            }
            return false;
        } else {
            return false;
        }
    }

    if (seen_double_colon) return group_count <= 7;
    return group_count == 8;
}

// Helper: check that N chars starting at pos are all digits
bool are_digits(const std::string& s, size_t pos, size_t count) {
    if (pos + count > s.size()) return false;
    for (size_t i = pos; i < pos + count; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
    }
    return true;
}

bool is_datetime(const std::string& s) {
    // Minimum: YYYY-MM-DDThh:mm:ss (19 chars)
    if (s.size() < 19) return false;

    // YYYY-MM-DD
    if (!are_digits(s, 0, 4)) return false;
    if (s[4] != '-') return false;
    if (!are_digits(s, 5, 2)) return false;
    if (s[7] != '-') return false;
    if (!are_digits(s, 8, 2)) return false;

    // T or space separator
    if (s[10] != 'T' && s[10] != ' ') return false;

    // hh:mm:ss
    if (!are_digits(s, 11, 2)) return false;
    if (s[13] != ':') return false;
    if (!are_digits(s, 14, 2)) return false;
    if (s[16] != ':') return false;
    if (!are_digits(s, 17, 2)) return false;

    size_t pos = 19;

    // Optional fractional seconds: .digits
    if (pos < s.size() && s[pos] == '.') {
        pos++;
        if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') return false;
        while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
            pos++;
        }
    }

    // Optional timezone: Z or +/-hh:mm
    if (pos < s.size()) {
        if (s[pos] == 'Z') {
            pos++;
        } else if (s[pos] == '+' || s[pos] == '-') {
            pos++;
            if (!are_digits(s, pos, 2)) return false;
            pos += 2;
            if (pos >= s.size() || s[pos] != ':') return false;
            pos++;
            if (!are_digits(s, pos, 2)) return false;
            pos += 2;
        } else {
            return false;
        }
    }

    return pos == s.size();
}

bool is_date(const std::string& s) {
    // Exactly YYYY-MM-DD (10 chars)
    if (s.size() != 10) return false;
    if (!are_digits(s, 0, 4)) return false;
    if (s[4] != '-') return false;
    if (!are_digits(s, 5, 2)) return false;
    if (s[7] != '-') return false;
    if (!are_digits(s, 8, 2)) return false;
    return true;
}

bool is_time(const std::string& s) {
    // Time format: HH:MM:SS with optional .fractional and optional Z or +/-HH:MM
    if (s.size() < 8) return false;

    // HH:MM:SS
    if (!are_digits(s, 0, 2)) return false;
    if (s[2] != ':') return false;
    if (!are_digits(s, 3, 2)) return false;
    if (s[5] != ':') return false;
    if (!are_digits(s, 6, 2)) return false;

    size_t pos = 8;

    // Optional fractional seconds: .digits
    if (pos < s.size() && s[pos] == '.') {
        pos++;
        if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') return false;
        while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
            pos++;
        }
    }

    // Optional timezone: Z or +/-HH:MM
    if (pos < s.size()) {
        if (s[pos] == 'Z') {
            pos++;
        } else if (s[pos] == '+' || s[pos] == '-') {
            pos++;
            if (!are_digits(s, pos, 2)) return false;
            pos += 2;
            if (pos >= s.size() || s[pos] != ':') return false;
            pos++;
            if (!are_digits(s, pos, 2)) return false;
            pos += 2;
        } else {
            return false;
        }
    }

    return pos == s.size();
}

bool is_duration(const std::string& s) {
    // ISO 8601 duration: P followed by date components and/or T + time components.
    // Date components: \d+Y, \d+M, \d+D (in order, each optional)
    // Time components: T then \d+H, \d+M, \d+(\.\d+)?S (in order, each optional)
    // Must have at least one date or time component (P alone or PT alone invalid).
    // Note: matches existing regex behavior where P1YT (T with no time components) is valid.
    if (s.size() < 2) return false;
    if (s[0] != 'P') return false;

    size_t pos = 1;
    bool has_any_component = false;

    // Helper: try to consume \d+<unit> at current pos. Returns true if consumed.
    auto try_component = [&](char unit) -> bool {
        size_t start = pos;
        while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
            pos++;
        }
        if (pos == start) return false; // no digits
        if (pos >= s.size() || s[pos] != unit) {
            pos = start; // backtrack
            return false;
        }
        pos++; // consume unit char
        return true;
    };

    // Date components: Y, M, D (in order)
    if (try_component('Y')) has_any_component = true;
    if (try_component('M')) has_any_component = true;
    if (try_component('D')) has_any_component = true;

    // Time section
    if (pos < s.size() && s[pos] == 'T') {
        pos++; // consume T

        bool has_time_component = false;

        // Time components: H, M
        if (try_component('H')) has_time_component = true;
        if (try_component('M')) has_time_component = true;

        // Seconds: \d+(\.\d+)?S
        {
            size_t start = pos;
            while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
                pos++;
            }
            if (pos > start) {
                // Got digits — check for optional fractional part
                if (pos < s.size() && s[pos] == '.') {
                    pos++;
                    size_t frac_start = pos;
                    while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
                        pos++;
                    }
                    if (pos == frac_start) {
                        pos = start; // backtrack: dot but no fractional digits
                    } else if (pos < s.size() && s[pos] == 'S') {
                        pos++;
                        has_time_component = true;
                    } else {
                        pos = start; // backtrack
                    }
                } else if (pos < s.size() && s[pos] == 'S') {
                    pos++;
                    has_time_component = true;
                } else {
                    pos = start; // backtrack: digits but no S
                }
            }
        }

        if (!has_any_component && !has_time_component) return false; // "PT" alone
        if (has_time_component) has_any_component = true;
    }

    if (!has_any_component) return false; // "P" alone

    return pos == s.size();
}

bool is_uri(const std::string& s) {
    // URI format: scheme://authority-and-path
    // Scheme: alpha followed by [a-zA-Z0-9+.-]*
    // Then ://
    // Then one or more non-whitespace characters
    if (s.empty()) return false;

    size_t pos = 0;

    // Scheme: first char must be alpha
    char c = s[pos];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return false;
    pos++;

    // Rest of scheme: [a-zA-Z0-9+.-]*
    while (pos < s.size()) {
        c = s[pos];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.') {
            pos++;
        } else {
            break;
        }
    }

    // Must have :// next
    if (pos + 3 > s.size()) return false;
    if (s[pos] != ':' || s[pos + 1] != '/' || s[pos + 2] != '/') return false;
    pos += 3;

    // Must have at least one non-whitespace character after ://
    if (pos >= s.size()) return false;

    // Remaining chars must all be non-whitespace
    for (size_t i = pos; i < s.size(); ++i) {
        c = s[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v')
            return false;
    }

    return true;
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
    if (format == "uuid") return is_uuid(value);
    if (format == "email") return is_email(value);
    if (format == "ipv4") return is_ipv4(value);
    if (format == "ipv6") return is_ipv6(value);
    if (format == "date-time") return is_datetime(value);
    if (format == "date") return is_date(value);
    if (format == "time") return is_time(value);
    if (format == "duration") return is_duration(value);
    if (format == "uri") return is_uri(value);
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
