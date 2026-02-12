#pragma once

#include <string>

namespace autoschema {

// Read entire file into out_content. Returns 0 on success.
int read_file(const std::string& path, std::string& out_content, std::string& out_error);

// Read all of stdin into out_content. Returns 0 on success.
int read_stdin(std::string& out_content, std::string& out_error);

// Strip UTF-8 BOM if present. Returns true if BOM was found and stripped.
bool strip_bom(std::string& content);

} // namespace autoschema
