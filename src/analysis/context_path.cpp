// src/analysis/context_path.cpp
#include "analysis/context_path.h"

namespace autoschema {

ContextPath::ContextPath() : path_("root") {}

ContextPath::ContextPath(std::string path) : path_(std::move(path)) {}

ContextPath ContextPath::child_field(const std::string& field_name) const {
    return ContextPath(path_ + "." + field_name);
}

ContextPath ContextPath::child_element() const {
    return ContextPath(path_ + "[]");
}

} // namespace autoschema
