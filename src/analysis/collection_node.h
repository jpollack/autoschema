// src/analysis/collection_node.h
#pragma once

#include "analysis/context_path.h"
#include "analysis/extracted_value.h"
#include "analysis/scalar_accumulator.h"
#include "analysis/string_intern.h"
#include <nlohmann/json.hpp>
#include <map>
#include <string>
#include <vector>
#include <memory>
#include <cassert>

namespace autoschema {

// An observation of a single object: its field IDs and raw field values.
struct ObjectObservation {
    std::vector<uint32_t> field_ids;  // sorted interned field name IDs
    std::vector<std::pair<uint32_t, ExtractedValue>> field_values;  // sorted by field ID
    std::string source_context;  // parent context path (for context splitting)
};

// Represents all observations at one tree location.
class CollectionNode {
public:
    explicit CollectionNode(ContextPath context);

    // Record that this location was visited with an object value.
    void observe_object(const nlohmann::json& obj, StringInternTable& intern,
                        const std::string& source_context = "",
                        size_t max_string_length = 0);

    // Record that this location was visited with a scalar value.
    void observe_scalar(const nlohmann::json& value);

    // Typed scalar observers (avoid nlohmann::json temporaries from simdjson path).
    void observe_scalar_string(std::string_view s) { scalars_.observe_string(s); }
    void observe_scalar_number(double v) { scalars_.observe_number(v); }
    void observe_scalar_boolean(bool v) { scalars_.observe_boolean(v); }

    // Record that this location was visited with a null value.
    void observe_null();

    // Add a pre-built observation directly (used by simdjson parser path).
    void add_observation(ObjectObservation&& obs) { objects_.push_back(std::move(obs)); }

    // Record that this location was visited (called for any visit, including null/absent).
    void increment_visit();

    // Get or create a child collection node for a named field.
    CollectionNode& get_field_child(const std::string& field_name);

    // Get or create the child collection node for array elements.
    CollectionNode& get_element_child();

    // Accessors
    const ContextPath& context() const { return context_; }
    size_t visit_count() const { return visit_count_; }
    size_t null_count() const { return null_count_; }
    size_t absent_count() const { return absent_count_; }
    void set_absent_count(size_t count) { absent_count_ = count; }
    const std::vector<ObjectObservation>& objects() const { return objects_; }
    const ScalarAccumulator& scalars() const { return scalars_; }
    const std::map<std::string, CollectionNode>& field_children() const { return field_children_; }
    std::map<std::string, CollectionNode>& field_children_mut() { return field_children_; }
    bool has_element_child() const { return element_child_ != nullptr; }
    const CollectionNode& element_child() const { assert(element_child_); return *element_child_; }
    CollectionNode& element_child_mut() { assert(element_child_); return *element_child_; }

private:
    ContextPath context_;
    size_t visit_count_ = 0;
    size_t null_count_ = 0;
    size_t absent_count_ = 0;

    std::vector<ObjectObservation> objects_;
    ScalarAccumulator scalars_;
    std::map<std::string, CollectionNode> field_children_;
    std::unique_ptr<CollectionNode> element_child_;
};

} // namespace autoschema
