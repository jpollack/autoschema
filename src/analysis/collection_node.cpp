// src/analysis/collection_node.cpp
#include "analysis/collection_node.h"
#include <algorithm>

namespace autoschema {

CollectionNode::CollectionNode(ContextPath context) : context_(std::move(context)) {}

void CollectionNode::observe_object(const nlohmann::json& obj, StringInternTable& intern,
                                     const std::string& source_context) {
    ObjectObservation obs;
    for (auto& [key, val] : obj.items()) {
        uint32_t id = intern.intern(key);
        obs.field_ids.push_back(id);
        obs.field_values[id] = val;
    }
    std::sort(obs.field_ids.begin(), obs.field_ids.end());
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
