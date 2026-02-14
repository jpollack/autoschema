// src/analysis/collection_node.cpp
#include "analysis/collection_node.h"
#include <algorithm>

namespace autoschema {

CollectionNode::CollectionNode(ContextPath context) : context_(std::move(context)) {}

void CollectionNode::observe_object(const nlohmann::json& obj, StringInternTable& intern,
                                     const std::string& source_context,
                                     size_t max_string_length) {
    ObjectObservation obs;
    for (auto& [key, val] : obj.items()) {
        uint32_t id = intern.intern(key);
        obs.field_ids.push_back(id);
        if (val.is_string()) {
            std::string s = val.get<std::string>();
            if (max_string_length > 0 && s.size() > max_string_length) {
                s.resize(max_string_length);
            }
            obs.field_values.emplace_back(id, ExtractedValue{std::move(s)});
        } else if (val.is_number()) {
            obs.field_values.emplace_back(id, ExtractedValue{val.get<double>()});
        } else if (val.is_boolean()) {
            obs.field_values.emplace_back(id, ExtractedValue{val.get<bool>()});
        } else if (val.is_null()) {
            obs.field_values.emplace_back(id, ExtractedValue{std::monostate{}});
        } else if (val.is_array()) {
            ArrayInfo info;
            info.length = val.size();
            info.type_counts = {};
            for (const auto& elem : val) {
                if (elem.is_string()) info.type_counts[0]++;
                else if (elem.is_number()) info.type_counts[1]++;
                else if (elem.is_boolean()) info.type_counts[2]++;
                else if (elem.is_null()) info.type_counts[3]++;
                else if (elem.is_array()) info.type_counts[4]++;
                else if (elem.is_object()) info.type_counts[5]++;
            }
            obs.field_values.emplace_back(id, ExtractedValue{std::move(info)});
        } else if (val.is_object()) {
            obs.field_values.emplace_back(id, ExtractedValue{ObjectTag{}});
        }
    }
    std::sort(obs.field_ids.begin(), obs.field_ids.end());
    std::sort(obs.field_values.begin(), obs.field_values.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    obs.source_context = source_context;
    objects_.push_back(std::move(obs));
}

void CollectionNode::observe_scalar(const nlohmann::json& value) {
    scalars_.observe(value);
}

void CollectionNode::observe_null() {
    ++null_count_;
}

void CollectionNode::increment_visit() {
    ++visit_count_;
}

CollectionNode& CollectionNode::get_field_child(const std::string& field_name) {
    auto it = field_children_.find(field_name);
    if (it != field_children_.end()) {
        return it->second;
    }
    auto [inserted, _] = field_children_.emplace(
        field_name, CollectionNode(context_.child_field(field_name)));
    return inserted->second;
}

CollectionNode& CollectionNode::get_element_child() {
    if (!element_child_) {
        element_child_ = std::make_unique<CollectionNode>(context_.child_element());
    }
    return *element_child_;
}

} // namespace autoschema
