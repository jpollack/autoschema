#pragma once

#include "parser/parse_result.h"
#include <string>

namespace autoschema {

// Detect input format by peeking at content.
InputFormat detect_format(const std::string& content);

} // namespace autoschema
