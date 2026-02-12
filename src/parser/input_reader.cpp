#include "parser/input_reader.h"
#include <fstream>
#include <sstream>
#include <iostream>

namespace autoschema {

int read_file(const std::string& path, std::string& out_content, std::string& out_error) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        out_error = "Cannot open file: " + path;
        out_content.clear();
        return 1;
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    if (file.bad()) {
        out_error = "Error reading file: " + path;
        out_content.clear();
        return 1;
    }
    out_content = ss.str();
    return 0;
}

int read_stdin(std::string& out_content, std::string& out_error) {
    std::ostringstream ss;
    ss << std::cin.rdbuf();
    if (std::cin.bad()) {
        out_error = "Error reading from stdin";
        out_content.clear();
        return 1;
    }
    out_content = ss.str();
    return 0;
}

bool strip_bom(std::string& content) {
    if (content.size() >= 3 &&
        static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB &&
        static_cast<unsigned char>(content[2]) == 0xBF) {
        content.erase(0, 3);
        return true;
    }
    return false;
}

} // namespace autoschema
