// src/analysis/collector.h
#pragma once

#include "analysis/collection_node.h"
#include <nlohmann/json.hpp>
#include <vector>

namespace autoschema {

// Pass 1 driver: walks parsed records recursively, building a tree of CollectionNodes.
class Collector {
public:
    Collector();

    // Collect observations from all records. Returns 0 on success.
    int collect(const std::vector<nlohmann::json>& records);

    // Access the root collection node after collection.
    const CollectionNode& root() const { return root_; }
    CollectionNode& root_mut() { return root_; }

private:
    void walk(const nlohmann::json& value, CollectionNode& node);
    CollectionNode root_;
};

} // namespace autoschema
