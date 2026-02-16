#include "parser/input_reader.h"
#include <fstream>
#include <sstream>
#include <iostream>
#include <sys/stat.h>

namespace autoschema {

int read_file(const std::string& path, std::string& out_content, std::string& out_error) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) {
        out_error = "Cannot stat file: " + path;
        out_content.clear();
        return 1;
    }
    if (!S_ISREG(st.st_mode)) {
        out_error = "Not a regular file: " + path;
        out_content.clear();
        return 1;
    }
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        out_error = "Cannot open file: " + path;
        out_content.clear();
        return 1;
    }
    auto size = file.tellg();
    if (size < 0) {
        out_error = "Cannot determine file size: " + path;
        out_content.clear();
        return 1;
    }
    file.seekg(0, std::ios::beg);
    out_content.resize(static_cast<size_t>(size));
    if (!file.read(out_content.data(), size)) {
        auto bytes_read = file.gcount();
        if (bytes_read < size) {
            out_content.resize(static_cast<size_t>(bytes_read));
        }
        if (file.bad()) {
            out_error = "Error reading file: " + path;
            out_content.clear();
            return 1;
        }
    }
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
