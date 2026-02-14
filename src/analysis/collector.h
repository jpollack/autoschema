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
    int collect(const std::vector<nlohmann::json>& records);

    // Access the root collection node after collection.
    const CollectionNode& root() const { return root_; }
    CollectionNode& root_mut() { return root_; }

    void set_max_depth(size_t depth) { max_depth_ = depth; }
    size_t max_depth() const { return max_depth_; }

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
};

} // namespace autoschema
