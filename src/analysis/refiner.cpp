// src/analysis/refiner.cpp
#include "analysis/refiner.h"
#include "analysis/type_equivalence.h"
#include <numeric>
#include <map>

namespace autoschema {

int Refiner::refine(const std::vector<NodeVariants>& node_variants,
                    const CollectionNode& root) {
    registry_ = TypeRegistry{};

    // Collect all clusters with their context paths
    struct ContextualCluster {
        ContextPath context;
        TypeCluster cluster;
    };
    std::vector<ContextualCluster> all_clusters;

    for (const auto& nv : node_variants) {
        for (const auto& cluster : nv.clusters) {
            all_clusters.push_back({nv.context, cluster});
        }
    }

    // Union-find for order-independent transitive equivalence.
    // parent[i] == i means i is a root.
    std::vector<size_t> parent(all_clusters.size());
    std::iota(parent.begin(), parent.end(), size_t{0});

    // Find with path splitting (iterative, no std::function overhead)
    auto find = [&](size_t x) -> size_t {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    };

    // Unite two elements
    auto unite = [&](size_t x, size_t y) {
        size_t rx = find(x), ry = find(y);
        if (rx != ry) parent[rx] = ry;
    };

    // All-pairs comparison: for every cross-context pair, if equivalent, unite
    for (size_t i = 0; i < all_clusters.size(); ++i) {
        for (size_t j = i + 1; j < all_clusters.size(); ++j) {
            // Only merge across different contexts
            if (all_clusters[i].context == all_clusters[j].context) continue;

            if (types_are_equivalent(all_clusters[i].cluster,
                                     all_clusters[j].cluster,
                                     equivalence_threshold_)) {
                unite(i, j);
            }
        }
    }

    // Collect groups from union-find roots
    std::map<size_t, std::vector<size_t>> root_to_group;
    for (size_t i = 0; i < all_clusters.size(); ++i) {
        root_to_group[find(i)].push_back(i);
    }

    std::vector<std::vector<size_t>> groups;
    groups.reserve(root_to_group.size());
    for (auto& [root, members] : root_to_group) {
        groups.push_back(std::move(members));
    }

    // Build registered types from groups
    for (const auto& group : groups) {
        RegisteredType rt;
        rt.index = 0;  // will be set by add_type

        // Collect unique contexts
        std::set<std::string> seen_contexts;
        for (size_t idx : group) {
            const auto& ctx = all_clusters[idx].context;
            if (seen_contexts.insert(ctx.str()).second) {
                rt.contexts.push_back(ctx);
            }
        }

        // Merge objects and field unions
        for (size_t idx : group) {
            const auto& cluster = all_clusters[idx].cluster;
            rt.objects.insert(rt.objects.end(),
                              cluster.objects.begin(),
                              cluster.objects.end());
            rt.field_union.insert(cluster.field_union.begin(),
                                  cluster.field_union.end());
        }

        rt.count = rt.objects.size();

        // Use the discriminator from the first cluster that has one
        for (size_t idx : group) {
            if (all_clusters[idx].cluster.discriminator.has_value()) {
                rt.discriminator = all_clusters[idx].cluster.discriminator;
                break;
            }
        }

        // Use minimum confidence from merged clusters (most uncertain)
        double min_confidence = 1.0;
        for (size_t idx : group) {
            if (all_clusters[idx].cluster.confidence < min_confidence) {
                min_confidence = all_clusters[idx].cluster.confidence;
            }
        }
        rt.confidence = min_confidence;

        registry_.add_type(std::move(rt));
    }

    // Build context-path to type-index mapping for structural relationships
    ContextTypeMap context_to_types;
    for (size_t i = 0; i < registry_.size(); ++i) {
        for (const auto& ctx : registry_.at(i).contexts) {
            context_to_types[ctx.str()].push_back(i);
        }
    }

    // Walk the collection tree to detect structural relationships
    detect_structural_refs(root, context_to_types);

    return 0;
}

void Refiner::detect_structural_refs(const CollectionNode& node,
                                      const ContextTypeMap& context_to_types,
                                      size_t depth) {
    if (depth >= max_depth_) return;
    // For each type registered at this context, check if its fields
    // point to other registered types (via field children)
    auto it = context_to_types.find(node.context().str());
    if (it != context_to_types.end()) {
        for (size_t type_idx : it->second) {
            auto& rt = registry_.at_mut(type_idx);

            // Check field children: if a field child has objects (and thus types
            // in the registry), record the mapping
            for (const auto& [field_name, child] : node.field_children()) {
                // Direct object field
                auto child_it = context_to_types.find(child.context().str());
                if (child_it != context_to_types.end() && !child_it->second.empty()) {
                    // If exactly one type at this child context, it's a direct ref
                    if (child_it->second.size() == 1) {
                        rt.field_type_refs[field_name] = child_it->second[0];
                    }
                    // Multiple types = polymorphic field, skip for now
                }

                // Array-of-objects: if this field child has an element_child
                // with registered types, record array element type refs
                if (child.has_element_child()) {
                    const auto& elem = child.element_child();
                    auto elem_it = context_to_types.find(elem.context().str());
                    if (elem_it != context_to_types.end() && !elem_it->second.empty()) {
                        rt.array_element_type_refs[field_name] = elem_it->second;
                    }
                }
            }
        }
    }

    // Recurse into children
    for (const auto& [field_name, child] : node.field_children()) {
        detect_structural_refs(child, context_to_types, depth + 1);
    }
    if (node.has_element_child()) {
        detect_structural_refs(node.element_child(), context_to_types, depth + 1);
    }
}

} // namespace autoschema
