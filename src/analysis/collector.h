// src/analysis/collector.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include <nlohmann/json.hpp>
#include <vector>

namespace autoschema {

// Pass 1 driver: walks parsed records recursively, building a tree of CollectionNodes.
class Collector {
public:
    explicit Collector(StringInternTable& intern_table);

    // Collect observations from all records. Returns 0 on success.
    // When do_finalize=false, caller must call finalize() separately.
    int collect(const std::vector<nlohmann::json>& records, bool do_finalize = true);

    // Access the root collection node after collection.
    const CollectionNode& root() const { return root_; }
    CollectionNode& root_mut() { return root_; }

    void set_max_depth(size_t depth) { max_depth_ = depth; }
    size_t max_depth() const { return max_depth_; }

    void set_max_string_length(size_t n) { max_string_length_ = n; }
    size_t max_string_length() const { return max_string_length_; }

    void set_recurse_json_strings(bool v) { recurse_json_strings_ = v; }
    bool recurse_json_strings() const { return recurse_json_strings_; }

    // Compute absent counts after collection is complete.
    // Called by simdjson_parse_and_collect after the walk loop.
    void finalize() { compute_absent_counts(root_); }

private:
    void walk(const nlohmann::json& value, CollectionNode& node, size_t depth,
              const std::string& parent_context = "");
    void compute_absent_counts(CollectionNode& node);
    CollectionNode root_;
    StringInternTable& intern_table_;
    size_t max_depth_ = 64;
    size_t max_string_length_ = 0;
    bool recurse_json_strings_ = false;
};

} // namespace autoschema
