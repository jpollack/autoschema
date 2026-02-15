// src/analysis/collector.cpp
#include "analysis/collector.h"
#include <string>

namespace autoschema {

Collector::Collector(StringInternTable& intern_table)
    : root_(ContextPath()), intern_table_(intern_table) {}

int Collector::collect(const std::vector<nlohmann::json>& records, bool do_finalize) {
    for (const auto& record : records) {
        walk(record, root_, 0);
    }
    if (do_finalize) compute_absent_counts(root_);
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
        node.observe_object(value, intern_table_, parent_context, max_string_length_);
        const std::string& this_context = node.context().str();
        for (auto& [key, val] : value.items()) {
            auto& child = node.get_field_child(key);
            walk(val, child, depth + 1, this_context);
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

    // JSON-in-string recursion
    if (recurse_json_strings_ && value.is_string()) {
        const std::string& sv = value.get_ref<const std::string&>();
        if (!sv.empty() && (sv[0] == '{' || sv[0] == '[')) {
            auto parsed = nlohmann::json::parse(sv, nullptr, false);
            if (!parsed.is_discarded()) {
                auto& json_child = node.get_field_child("$json");
                walk(parsed, json_child, depth + 1, node.context().str());
            }
        }
    }
}

void Collector::compute_absent_counts(CollectionNode& node) {
    size_t parent_objects = node.objects().size();
    for (auto& [field_name, child] : node.field_children_mut()) {
        child.set_absent_count(parent_objects > child.visit_count()
                               ? parent_objects - child.visit_count()
                               : 0);
        compute_absent_counts(child);
    }
    if (node.has_element_child()) {
        compute_absent_counts(node.element_child_mut());
    }
}

} // namespace autoschema
