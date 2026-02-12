// src/analysis/collector.cpp
#include "analysis/collector.h"
#include <set>
#include <string>

namespace autoschema {

Collector::Collector() : root_(ContextPath()) {}

int Collector::collect(const std::vector<nlohmann::json>& records) {
    for (const auto& record : records) {
        walk(record, root_, 0);
    }
    return 0;
}

void Collector::walk(const nlohmann::json& value, CollectionNode& node, size_t depth,
                     const std::string& parent_context) {
    if (depth >= max_depth_) return;

    node.increment_visit();

    if (value.is_null()) {
        node.observe_null();
        return;
    }

    if (value.is_object()) {
        node.observe_object(value, parent_context);
        // Track which fields are present in this object
        std::set<std::string> present_fields;
        const std::string& this_context = node.context().str();
        for (auto& [key, val] : value.items()) {
            present_fields.insert(key);
            auto& child = node.get_field_child(key);
            walk(val, child, depth + 1, this_context);
        }
        // Mark absent fields: any field_children that exist but weren't in this object
        for (auto& [field_name, child_node] : node.field_children_mut()) {
            if (!present_fields.count(field_name)) {
                child_node.observe_absent();
            }
        }
        return;
    }

    if (value.is_array()) {
        if (!value.empty()) {
            auto& elem_node = node.get_element_child();
            const std::string& this_context = node.context().str();
            for (const auto& elem : value) {
                walk(elem, elem_node, depth + 1, this_context);
            }
        }
        return;
    }

    // Scalar (string, number, boolean)
    node.observe_scalar(value);
}

} // namespace autoschema
