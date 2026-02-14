// src/analysis/refiner.cpp
#include "analysis/refiner.h"
#include "analysis/extracted_value.h"
#include "analysis/type_equivalence.h"
#include <numeric>
#include <map>
#include <set>
#include <cmath>
#include <algorithm>

namespace autoschema {

Refiner::Refiner(const StringInternTable& intern) : intern_(intern) {}

// Build a mapping from context path string to the node's objects vector.
static void build_objects_map(const CollectionNode& node,
                               std::map<std::string, const std::vector<ObjectObservation>*>& out) {
    if (!node.objects().empty()) {
        out[node.context().str()] = &node.objects();
    }
    for (const auto& [field_name, child] : node.field_children()) {
        build_objects_map(child, out);
    }
    if (node.has_element_child()) {
        build_objects_map(node.element_child(), out);
    }
}

int Refiner::refine(const std::vector<NodeVariants>& node_variants,
                    const CollectionNode& root) {
    registry_ = TypeRegistry{};

    // Build context -> objects mapping
    std::map<std::string, const std::vector<ObjectObservation>*> objects_map;
    build_objects_map(root, objects_map);

    // Collect all clusters with their context paths and objects source
    struct ContextualCluster {
        ContextPath context;
        IndexCluster cluster;
        const std::vector<ObjectObservation>* objects_ptr;
    };
    std::vector<ContextualCluster> all_clusters;

    for (const auto& nv : node_variants) {
        auto map_it = objects_map.find(nv.context.str());
        const std::vector<ObjectObservation>* obj_ptr = nullptr;
        if (map_it != objects_map.end()) {
            obj_ptr = map_it->second;
        }
        for (const auto& cluster : nv.clusters) {
            all_clusters.push_back({nv.context, cluster, obj_ptr});
        }
    }

    // Union-find for order-independent transitive equivalence.
    std::vector<size_t> parent(all_clusters.size());
    std::iota(parent.begin(), parent.end(), size_t{0});

    auto find = [&](size_t x) -> size_t {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    };

    auto unite = [&](size_t x, size_t y) {
        size_t rx = find(x), ry = find(y);
        if (rx != ry) parent[rx] = ry;
    };

    for (size_t i = 0; i < all_clusters.size(); ++i) {
        for (size_t j = i + 1; j < all_clusters.size(); ++j) {
            if (all_clusters[i].context == all_clusters[j].context) continue;

            if (types_are_equivalent(all_clusters[i].cluster,
                                     all_clusters[j].cluster,
                                     equivalence_threshold_)) {
                unite(i, j);
            }
        }
    }

    std::map<size_t, std::vector<size_t>> root_to_group;
    for (size_t i = 0; i < all_clusters.size(); ++i) {
        root_to_group[find(i)].push_back(i);
    }

    std::vector<std::vector<size_t>> groups;
    groups.reserve(root_to_group.size());
    for (auto& [root_val, members] : root_to_group) {
        groups.push_back(std::move(members));
    }

    // Build registered types — store pointers to ObjectObservation (no copy)
    for (const auto& group : groups) {
        RegisteredType rt;
        rt.index = 0;

        std::set<std::string> seen_contexts;
        for (size_t idx : group) {
            const auto& ctx = all_clusters[idx].context;
            if (seen_contexts.insert(ctx.str()).second) {
                rt.contexts.push_back(ctx);
            }
        }

        // Build field_union from all clusters in the group
        std::set<uint32_t> field_ids;
        for (size_t idx : group) {
            const auto& cc = all_clusters[idx];
            if (cc.objects_ptr) {
                for (size_t oi : cc.cluster.object_indices) {
                    rt.object_ptrs.push_back(&(*cc.objects_ptr)[oi]);
                }
            }
            field_ids.insert(cc.cluster.field_union.begin(),
                             cc.cluster.field_union.end());
        }
        rt.field_union.assign(field_ids.begin(), field_ids.end());

        rt.count = rt.object_ptrs.size();

        for (size_t idx : group) {
            if (all_clusters[idx].cluster.discriminator.has_value()) {
                rt.discriminator = all_clusters[idx].cluster.discriminator;
                break;
            }
        }

        double min_confidence = 1.0;
        for (size_t idx : group) {
            if (all_clusters[idx].cluster.confidence < min_confidence) {
                min_confidence = all_clusters[idx].cluster.confidence;
            }
        }
        rt.confidence = min_confidence;

        registry_.add_type(std::move(rt));
    }

    // Context-based type splitting
    split_by_context();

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

    auto it = context_to_types.find(node.context().str());
    if (it != context_to_types.end()) {
        for (size_t type_idx : it->second) {
            auto& rt = registry_.at_mut(type_idx);

            for (const auto& [field_name, child] : node.field_children()) {
                uint32_t field_id = intern_.find(field_name);
                if (field_id == UINT32_MAX) continue;

                auto child_it = context_to_types.find(child.context().str());
                if (child_it != context_to_types.end() && !child_it->second.empty()) {
                    if (child_it->second.size() == 1) {
                        rt.field_type_refs[field_id] = child_it->second[0];
                    }
                }

                if (child.has_element_child()) {
                    const auto& elem = child.element_child();
                    auto elem_it = context_to_types.find(elem.context().str());
                    if (elem_it != context_to_types.end() && !elem_it->second.empty()) {
                        rt.array_element_type_refs[field_id] = elem_it->second;
                    }
                }
            }
        }
    }

    for (const auto& [field_name, child] : node.field_children()) {
        detect_structural_refs(child, context_to_types, depth + 1);
    }
    if (node.has_element_child()) {
        detect_structural_refs(node.element_child(), context_to_types, depth + 1);
    }
}

void Refiner::split_by_context() {
    struct SplitCandidate {
        size_t original_index;
        std::map<std::string, std::vector<const ObjectObservation*>> groups;
    };
    std::vector<SplitCandidate> to_split;

    for (size_t i = 0; i < registry_.size(); ++i) {
        const auto& rt = registry_.at(i);

        if (rt.discriminator.has_value()) continue;

        std::map<std::string, std::vector<const ObjectObservation*>> groups;
        for (const auto* obs_ptr : rt.object_ptrs) {
            groups[obs_ptr->source_context].push_back(obs_ptr);
        }

        if (groups.size() <= 1) continue;

        {
            bool too_small = false;
            for (const auto& [ctx, obs_vec] : groups) {
                if (obs_vec.size() < 3) { too_small = true; break; }
            }
            if (too_small) continue;
        }

        bool divergent = false;

        for (uint32_t field_id : rt.field_union) {
            if (divergent) break;

            // Numeric means check
            std::vector<double> group_means;
            bool has_numbers = false;
            for (const auto& [ctx, obs_vec] : groups) {
                double sum = 0.0;
                size_t count = 0;
                for (const auto* obs_ptr : obs_vec) {
                    auto vit = ev_find(obs_ptr->field_values, field_id);
                    if (vit == obs_ptr->field_values.end()) continue;
                    if (ev_is_number(vit->second)) {
                        sum += ev_get_number(vit->second);
                        count++;
                        has_numbers = true;
                    }
                }
                if (count > 0) {
                    group_means.push_back(sum / static_cast<double>(count));
                }
            }

            if (has_numbers && group_means.size() >= 2) {
                double gmin = *std::min_element(group_means.begin(), group_means.end());
                double gmax = *std::max_element(group_means.begin(), group_means.end());
                if (gmin < 0.0 && gmax > 0.0) {
                    divergent = true;
                    break;
                }
                double abs_min = std::abs(gmin);
                double abs_max = std::abs(gmax);
                if (abs_min > 0.0 && abs_max / abs_min > 5.0) {
                    divergent = true;
                    break;
                }
            }

            // String Jaccard check
            std::vector<std::set<std::string>> group_value_sets;
            bool has_strings = false;
            for (const auto& [ctx, obs_vec] : groups) {
                std::set<std::string> values;
                for (const auto* obs_ptr : obs_vec) {
                    auto vit = ev_find(obs_ptr->field_values, field_id);
                    if (vit == obs_ptr->field_values.end()) continue;
                    if (ev_is_string(vit->second)) {
                        values.insert(std::string(ev_get_string(vit->second)));
                        has_strings = true;
                    }
                }
                if (!values.empty()) {
                    group_value_sets.push_back(std::move(values));
                }
            }

            if (has_strings && group_value_sets.size() >= 2) {
                std::set<std::string> all_values;
                for (const auto& vs : group_value_sets) {
                    all_values.insert(vs.begin(), vs.end());
                }
                if (all_values.size() <= 50) {
                    for (size_t a = 0; a < group_value_sets.size() && !divergent; ++a) {
                        for (size_t b = a + 1; b < group_value_sets.size() && !divergent; ++b) {
                            size_t intersection = 0;
                            for (const auto& v : group_value_sets[a]) {
                                if (group_value_sets[b].count(v)) intersection++;
                            }
                            size_t union_size = group_value_sets[a].size() +
                                                group_value_sets[b].size() - intersection;
                            double jaccard = union_size > 0
                                ? static_cast<double>(intersection) / static_cast<double>(union_size)
                                : 1.0;
                            if (jaccard < 0.3) {
                                divergent = true;
                            }
                        }
                    }
                }
            }
        }

        if (divergent) {
            to_split.push_back({i, std::move(groups)});
        }
    }

    if (to_split.empty()) return;

    std::set<size_t> split_indices;
    for (const auto& sc : to_split) {
        split_indices.insert(sc.original_index);
    }

    std::vector<RegisteredType> new_types;
    for (size_t i = 0; i < registry_.size(); ++i) {
        if (split_indices.count(i)) continue;
        new_types.push_back(std::move(registry_.types_mut()[i]));
    }

    for (const auto& sc : to_split) {
        const auto& orig = registry_.at(sc.original_index);
        for (const auto& [ctx, obs_vec] : sc.groups) {
            RegisteredType new_rt;
            new_rt.object_ptrs = obs_vec;
            new_rt.count = obs_vec.size();
            new_rt.confidence = orig.confidence;

            // Compute field union from this group's objects
            std::set<uint32_t> field_ids;
            for (const auto* obs_ptr : obs_vec) {
                field_ids.insert(obs_ptr->field_ids.begin(), obs_ptr->field_ids.end());
            }
            new_rt.field_union.assign(field_ids.begin(), field_ids.end());

            for (const auto& orig_ctx : orig.contexts) {
                const auto& cstr = orig_ctx.str();
                if (ctx.empty() || cstr.find(ctx) == 0) {
                    new_rt.contexts.push_back(orig_ctx);
                }
            }
            if (new_rt.contexts.empty()) {
                for (const auto& orig_ctx : orig.contexts) {
                    new_rt.contexts.push_back(orig_ctx);
                }
            }

            new_types.push_back(std::move(new_rt));
        }
    }

    TypeRegistry new_registry;
    for (auto& rt : new_types) {
        rt.field_type_refs.clear();
        rt.array_element_type_refs.clear();
        new_registry.add_type(std::move(rt));
    }
    registry_ = std::move(new_registry);
}

} // namespace autoschema
