#include <gtest/gtest.h>
#include <fstream>
#include <sstream>
#include <map>
#include "parser/json_parser.h"
#include "parser/simdjson_parser.h"
#include "analysis/collector.h"
#include "analysis/string_intern.h"

namespace {
const std::string kTestDataDir = TEST_DATA_DIR;

// Build a name→ExtractedValue map from an observation using the given intern table.
std::map<std::string, autoschema::ExtractedValue> resolve_field_values(
    const autoschema::ObjectObservation& obs,
    const autoschema::StringInternTable& intern) {
    std::map<std::string, autoschema::ExtractedValue> result;
    for (const auto& [id, val] : obs.field_values) {
        result[intern.resolve(id)] = val;
    }
    return result;
}

// Build a set of field names from an observation.
std::set<std::string> resolve_field_ids(
    const autoschema::ObjectObservation& obs,
    const autoschema::StringInternTable& intern) {
    std::set<std::string> result;
    for (uint32_t id : obs.field_ids) {
        result.insert(intern.resolve(id));
    }
    return result;
}

void compare_extracted_value(const autoschema::ExtractedValue& va,
                              const autoschema::ExtractedValue& vb,
                              const std::string& field_name) {
    SCOPED_TRACE("field: " + field_name);
    EXPECT_EQ(va.index(), vb.index());
    if (va.index() != vb.index()) return;
    if (autoschema::ev_is_string(va)) {
        EXPECT_EQ(autoschema::ev_get_string(va), autoschema::ev_get_string(vb));
    }
    if (autoschema::ev_is_number(va)) {
        EXPECT_DOUBLE_EQ(autoschema::ev_get_number(va), autoschema::ev_get_number(vb));
    }
    if (autoschema::ev_is_boolean(va)) {
        EXPECT_EQ(autoschema::ev_get_boolean(va), autoschema::ev_get_boolean(vb));
    }
}

// Compare two CollectionNode trees for equivalent observations.
// Uses separate intern tables to resolve field IDs to names.
void compare_nodes(const autoschema::CollectionNode& a,
                   const autoschema::StringInternTable& intern_a,
                   const autoschema::CollectionNode& b,
                   const autoschema::StringInternTable& intern_b,
                   const std::string& path) {
    SCOPED_TRACE(path);
    EXPECT_EQ(a.visit_count(), b.visit_count()) << "visit_count mismatch at " << path;
    EXPECT_EQ(a.null_count(), b.null_count()) << "null_count mismatch at " << path;
    EXPECT_EQ(a.objects().size(), b.objects().size()) << "objects count mismatch at " << path;

    // Compare scalar accumulator counts
    EXPECT_EQ(a.scalars().string_count(), b.scalars().string_count());
    EXPECT_EQ(a.scalars().number_count(), b.scalars().number_count());
    EXPECT_EQ(a.scalars().boolean_count(), b.scalars().boolean_count());
    EXPECT_EQ(a.scalars().null_count(), b.scalars().null_count());

    if (a.scalars().number_count() > 0) {
        EXPECT_DOUBLE_EQ(a.scalars().numeric_min(), b.scalars().numeric_min());
        EXPECT_DOUBLE_EQ(a.scalars().numeric_max(), b.scalars().numeric_max());
        EXPECT_DOUBLE_EQ(a.scalars().numeric_sum(), b.scalars().numeric_sum());
        EXPECT_EQ(a.scalars().all_integers(), b.scalars().all_integers());
    }

    // Compare each observation by resolving field names
    for (size_t i = 0; i < std::min(a.objects().size(), b.objects().size()); ++i) {
        SCOPED_TRACE("observation " + std::to_string(i));
        const auto& oa = a.objects()[i];
        const auto& ob = b.objects()[i];

        auto names_a = resolve_field_ids(oa, intern_a);
        auto names_b = resolve_field_ids(ob, intern_b);
        EXPECT_EQ(names_a, names_b);

        auto vals_a = resolve_field_values(oa, intern_a);
        auto vals_b = resolve_field_values(ob, intern_b);
        EXPECT_EQ(vals_a.size(), vals_b.size());
        for (const auto& [name, val_a] : vals_a) {
            auto it = vals_b.find(name);
            ASSERT_NE(it, vals_b.end()) << "Missing field value: " << name;
            compare_extracted_value(val_a, it->second, name);
        }
    }

    // Compare field children
    const auto& a_children = a.field_children();
    const auto& b_children = b.field_children();
    EXPECT_EQ(a_children.size(), b_children.size());
    for (const auto& [name, a_child] : a_children) {
        auto it = b_children.find(name);
        ASSERT_NE(it, b_children.end()) << "Missing child: " << name;
        compare_nodes(a_child, intern_a, it->second, intern_b, path + "." + name);
    }

    // Compare element children
    EXPECT_EQ(a.has_element_child(), b.has_element_child());
    if (a.has_element_child() && b.has_element_child()) {
        compare_nodes(a.element_child(), intern_a, b.element_child(), intern_b, path + "[]");
    }
}
}  // namespace

TEST(SimdjsonEquivalenceTest, DesignDocExample) {
    std::string content;
    {
        std::ifstream f(kTestDataDir + "/design_doc_example.ndjson");
        ASSERT_TRUE(f.is_open());
        std::ostringstream ss;
        ss << f.rdbuf();
        content = ss.str();
    }

    // Path A: nlohmann parse + nlohmann collect
    std::string content_a = content;
    autoschema::ParseResult parse_result;
    std::string error;
    ASSERT_EQ(autoschema::parse_json(content_a, parse_result, error), 0) << error;
    autoschema::StringInternTable intern_a;
    autoschema::Collector collector_a(intern_a);
    ASSERT_EQ(collector_a.collect(parse_result.records), 0);

    // Path B: simdjson fused parse+collect
    std::string content_b = content;
    autoschema::StringInternTable intern_b;
    autoschema::Collector collector_b(intern_b);
    autoschema::SimdjsonParseResult sim_result;
    std::string sim_error;
    ASSERT_EQ(autoschema::simdjson_parse_and_collect(content_b, collector_b, intern_b, sim_result, sim_error), 0) << sim_error;

    EXPECT_EQ(parse_result.records.size(), sim_result.record_count);
    compare_nodes(collector_a.root(), intern_a, collector_b.root(), intern_b, "root");
}

TEST(SimdjsonEquivalenceTest, SimpleNdjson) {
    std::string content;
    {
        std::ifstream f(kTestDataDir + "/simple.ndjson");
        ASSERT_TRUE(f.is_open());
        std::ostringstream ss;
        ss << f.rdbuf();
        content = ss.str();
    }

    std::string content_a = content;
    autoschema::ParseResult parse_result;
    std::string error;
    ASSERT_EQ(autoschema::parse_json(content_a, parse_result, error), 0) << error;
    autoschema::StringInternTable intern_a;
    autoschema::Collector collector_a(intern_a);
    ASSERT_EQ(collector_a.collect(parse_result.records), 0);

    std::string content_b = content;
    autoschema::StringInternTable intern_b;
    autoschema::Collector collector_b(intern_b);
    autoschema::SimdjsonParseResult sim_result;
    std::string sim_error;
    ASSERT_EQ(autoschema::simdjson_parse_and_collect(content_b, collector_b, intern_b, sim_result, sim_error), 0) << sim_error;

    EXPECT_EQ(parse_result.records.size(), sim_result.record_count);
    compare_nodes(collector_a.root(), intern_a, collector_b.root(), intern_b, "root");
}

TEST(SimdjsonEquivalenceTest, SimpleArray) {
    std::string content;
    {
        std::ifstream f(kTestDataDir + "/simple_array.json");
        ASSERT_TRUE(f.is_open());
        std::ostringstream ss;
        ss << f.rdbuf();
        content = ss.str();
    }

    std::string content_a = content;
    autoschema::ParseResult parse_result;
    std::string error;
    ASSERT_EQ(autoschema::parse_json(content_a, parse_result, error), 0) << error;
    autoschema::StringInternTable intern_a;
    autoschema::Collector collector_a(intern_a);
    ASSERT_EQ(collector_a.collect(parse_result.records), 0);

    std::string content_b = content;
    autoschema::StringInternTable intern_b;
    autoschema::Collector collector_b(intern_b);
    autoschema::SimdjsonParseResult sim_result;
    std::string sim_error;
    ASSERT_EQ(autoschema::simdjson_parse_and_collect(content_b, collector_b, intern_b, sim_result, sim_error), 0) << sim_error;

    EXPECT_EQ(parse_result.records.size(), sim_result.record_count);
    compare_nodes(collector_a.root(), intern_a, collector_b.root(), intern_b, "root");
}
