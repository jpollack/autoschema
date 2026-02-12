// src/analysis/refiner.cpp
#include "analysis/refiner.h"
#include "analysis/type_equivalence.h"

namespace autoschema {

int Refiner::refine(const std::vector<NodeVariants>& node_variants,
                    const CollectionNode& /*root*/) {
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

    // Pairwise equivalence: merge types from different contexts
    std::vector<bool> merged(all_clusters.size(), false);
    // Groups of equivalent clusters (indices into all_clusters)
    std::vector<std::vector<size_t>> groups;

    for (size_t i = 0; i < all_clusters.size(); ++i) {
        if (merged[i]) continue;

        std::vector<size_t> group = {i};

        for (size_t j = i + 1; j < all_clusters.size(); ++j) {
            if (merged[j]) continue;
            // Only merge across different contexts
            if (all_clusters[i].context == all_clusters[j].context) continue;

            if (types_are_equivalent(all_clusters[i].cluster, all_clusters[j].cluster)) {
                group.push_back(j);
                merged[j] = true;
            }
        }
        merged[i] = true;
        groups.push_back(std::move(group));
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

        registry_.add_type(std::move(rt));
    }

    return 0;
}

} // namespace autoschema
