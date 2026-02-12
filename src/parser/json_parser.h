#pragma once

#include "parser/parse_result.h"
#include <string>

namespace autoschema {

// Parse JSON input into records. Tries strict first, lenient fallback on failure.
// Returns 0 on success, non-zero on failure.
int parse_json(const std::string& content, ParseResult& out_result, std::string& out_error);

// Strip // and /* */ comments from input. Preserves strings.
std::string strip_comments(const std::string& input);

// Remove trailing commas before } and ].
std::string remove_trailing_commas(const std::string& input);

} // namespace autoschema
