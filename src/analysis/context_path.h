// src/analysis/context_path.h
#pragma once

#include <string>
#include <vector>
#include <functional>

namespace autoschema {

// Represents a location in the data tree.
// Examples: "root", "root.orders[]", "root.orders[].line_items[].product"
class ContextPath {
public:
    ContextPath();  // creates "root"
    ContextPath child_field(const std::string& field_name) const;
    ContextPath child_element() const;  // appends "[]"

    const std::string& str() const { return path_; }

    bool operator==(const ContextPath& other) const { return path_ == other.path_; }
    bool operator!=(const ContextPath& other) const { return path_ != other.path_; }
    bool operator<(const ContextPath& other) const { return path_ < other.path_; }

    struct Hash {
        size_t operator()(const ContextPath& cp) const {
            return std::hash<std::string>{}(cp.path_);
        }
    };

private:
    explicit ContextPath(std::string path);
    std::string path_;
};

} // namespace autoschema
