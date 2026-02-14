#include "parser/json_parser.h"
#include "parser/input_reader.h"
#include "parser/format_detector.h"

namespace autoschema {

std::string strip_comments(const std::string& input) {
    std::string result;
    result.reserve(input.size());
    bool in_string = false;
    size_t i = 0;

    while (i < input.size()) {
        if (in_string) {
            if (input[i] == '\\' && i + 1 < input.size()) {
                result += input[i];
                result += input[i + 1];
                i += 2;
                continue;
            }
            if (input[i] == '"') {
                in_string = false;
            }
            result += input[i];
            ++i;
            continue;
        }

        if (input[i] == '"') {
            in_string = true;
            result += input[i];
            ++i;
            continue;
        }

        // Single-line comment
        if (i + 1 < input.size() && input[i] == '/' && input[i + 1] == '/') {
            while (i < input.size() && input[i] != '\n') ++i;
            continue;
        }

        // Multi-line comment
        if (i + 1 < input.size() && input[i] == '/' && input[i + 1] == '*') {
            i += 2;
            while (i + 1 < input.size() && !(input[i] == '*' && input[i + 1] == '/')) ++i;
            if (i + 1 < input.size()) {
                i += 2;  // skip past */
            } else {
                i = input.size();  // unterminated comment, consume rest of input
            }
            continue;
        }

        result += input[i];
        ++i;
    }

    return result;
}

std::string remove_trailing_commas(const std::string& input) {
    std::string result;
    result.reserve(input.size());
    bool in_string = false;

    for (size_t i = 0; i < input.size(); ++i) {
        if (in_string) {
            if (input[i] == '\\' && i + 1 < input.size()) {
                result += input[i];
                result += input[i + 1];
                ++i;
                continue;
            }
            if (input[i] == '"') {
                in_string = false;
            }
            result += input[i];
            continue;
        }

        if (input[i] == '"') {
            in_string = true;
            result += input[i];
            continue;
        }

        if (input[i] == ',') {
            // Look ahead past whitespace for } or ]
            size_t j = i + 1;
            while (j < input.size() && (input[j] == ' ' || input[j] == '\t' ||
                                         input[j] == '\n' || input[j] == '\r')) ++j;
            if (j < input.size() && (input[j] == '}' || input[j] == ']')) {
                continue; // skip trailing comma
            }
        }

        result += input[i];
    }

    return result;
}

static int parse_ndjson(const std::string& content, std::vector<nlohmann::json>& records,
                        std::string& error) {
    size_t pos = 0;
    int line_num = 0;

    while (pos < content.size()) {
        ++line_num;
        size_t end = content.find('\n', pos);
        if (end == std::string::npos) end = content.size();

        // Find start of non-whitespace content
        size_t start = pos;
        while (start < end && (content[start] == ' ' || content[start] == '\t' ||
                               content[start] == '\r')) {
            ++start;
        }

        // Find end of non-whitespace content
        size_t trimmed_end = end;
        while (trimmed_end > start && (content[trimmed_end - 1] == ' ' ||
                                        content[trimmed_end - 1] == '\t' ||
                                        content[trimmed_end - 1] == '\r')) {
            --trimmed_end;
        }

        pos = end + 1;

        if (start >= trimmed_end) continue;  // blank line

        auto parsed = nlohmann::json::parse(
            content.begin() + static_cast<std::ptrdiff_t>(start),
            content.begin() + static_cast<std::ptrdiff_t>(trimmed_end),
            nullptr, false);
        if (parsed.is_discarded()) {
            error = "Invalid JSON on line " + std::to_string(line_num);
            return 1;
        }
        records.push_back(std::move(parsed));
    }
    return 0;
}

static int parse_json_array(const std::string& content, std::vector<nlohmann::json>& records,
                            std::string& error) {
    auto parsed = nlohmann::json::parse(content, nullptr, false);
    if (parsed.is_discarded()) {
        error = "Invalid JSON";
        return 1;
    }
    if (!parsed.is_array()) {
        error = "Expected JSON array but got " + std::string(parsed.type_name());
        return 1;
    }
    for (auto& elem : parsed) {
        records.push_back(std::move(elem));
    }
    return 0;
}

static int parse_single(const std::string& content, std::vector<nlohmann::json>& records,
                        std::string& error) {
    auto parsed = nlohmann::json::parse(content, nullptr, false);
    if (parsed.is_discarded()) {
        error = "Invalid JSON";
        return 1;
    }
    records.push_back(std::move(parsed));
    return 0;
}

static int parse_by_format(const std::string& content, InputFormat format,
                           std::vector<nlohmann::json>& records, std::string& error) {
    switch (format) {
        case InputFormat::ndjson:        return parse_ndjson(content, records, error);
        case InputFormat::json_array:    return parse_json_array(content, records, error);
        case InputFormat::single_object: return parse_single(content, records, error);
        case InputFormat::empty:         return 0;
    }
    return 1;
}

int parse_json(std::string& content, ParseResult& out, std::string& out_error) {
    // Strip BOM
    if (strip_bom(content)) {
        out.warnings.push_back("Stripped UTF-8 BOM from input");
    }

    // Detect format
    out.format = detect_format(content);
    if (out.format == InputFormat::empty) {
        return 0;
    }

    // Try strict parsing
    int rc = parse_by_format(content, out.format, out.records, out_error);
    if (rc == 0) return 0;

    // Strict failed — try lenient
    std::string after_comments = strip_comments(content);
    std::string cleaned = remove_trailing_commas(after_comments);

    if (after_comments != content) {
        out.warnings.push_back("Removed comments from input");
    }
    if (cleaned != after_comments) {
        out.warnings.push_back("Removed trailing commas from input");
    }

    // Re-detect format on cleaned content
    InputFormat cleaned_format = detect_format(cleaned);
    if (cleaned_format != InputFormat::empty) {
        out.format = cleaned_format;
    }

    out_error.clear();
    out.records.clear();
    rc = parse_by_format(cleaned, out.format, out.records, out_error);
    if (rc != 0) {
        out_error = "Failed to parse JSON: " + out_error;
    }
    return rc;
}

} // namespace autoschema
