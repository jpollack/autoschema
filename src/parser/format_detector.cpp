#include "parser/format_detector.h"
#include <nlohmann/json.hpp>

namespace autoschema {

InputFormat detect_format(const std::string& content) {
    // Find first non-whitespace character
    size_t pos = content.find_first_not_of(" \t\n\r");
    if (pos == std::string::npos) {
        return InputFormat::empty;
    }

    // JSON array: first non-whitespace is '['
    if (content[pos] == '[') {
        return InputFormat::json_array;
    }

    // NDJSON check: extract first two non-blank lines, both must parse as JSON
    std::vector<std::string> lines;
    size_t i = pos;
    while (i < content.size() && lines.size() < 2) {
        // Find end of this line
        size_t eol = content.find('\n', i);
        size_t line_end = (eol != std::string::npos) ? eol : content.size();

        // Extract and trim the line
        std::string line = content.substr(i, line_end - i);
        // Trim trailing whitespace and CR
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        // Trim leading whitespace
        size_t first = line.find_first_not_of(" \t");
        if (first != std::string::npos) {
            line = line.substr(first);
            lines.push_back(line);
        }

        i = (eol != std::string::npos) ? eol + 1 : content.size();
    }

    if (lines.size() == 2 &&
        nlohmann::json::accept(lines[0]) && nlohmann::json::accept(lines[1])) {
        return InputFormat::ndjson;
    }

    // Default: single object/value
    return InputFormat::single_object;
}

} // namespace autoschema
