// tests/analysis/collector_integration_test.cpp
#include <gtest/gtest.h>
#include <fstream>
#include <sstream>
#include "parser/json_parser.h"
#include "analysis/collector.h"
#include "analysis/string_intern.h"
#include <nlohmann/json.hpp>

namespace {
const std::string kTestDataDir = TEST_DATA_DIR;
}

using autoschema::Collector;
using autoschema::ParseResult;
using json = nlohmann::json;

TEST(CollectorIntegrationTest, DesignDocExample) {
    // Read and parse the design doc example
    std::ifstream file(kTestDataDir + "/design_doc_example.ndjson");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(parse_result.records.size(), 4u);

    // Run collector
    autoschema::StringInternTable intern;
    Collector c(intern);
    rc = c.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    // Root: 4 objects
    EXPECT_EQ(c.root().visit_count(), 4u);
    EXPECT_EQ(c.root().objects().size(), 4u);

    // Root should have field children: type, id, name, email, age, phone, tax_id, employee_count
    auto& children = c.root().field_children();
    EXPECT_EQ(children.size(), 8u);

    // "type" field: present in all 4, values "user" and "org"
    auto& type_node = children.at("type");
    EXPECT_EQ(type_node.visit_count(), 4u);
    EXPECT_EQ(type_node.absent_count(), 0u);
    EXPECT_EQ(type_node.scalars().string_count(), 4u);
    EXPECT_EQ(type_node.scalars().string_values().size(), 2u);
    EXPECT_TRUE(type_node.scalars().string_values().count("user"));
    EXPECT_TRUE(type_node.scalars().string_values().count("org"));

    // "id" field: present in all 4
    auto& id_node = children.at("id");
    EXPECT_EQ(id_node.visit_count(), 4u);
    EXPECT_EQ(id_node.scalars().string_count(), 4u);

    // "name" field: present in all 4
    auto& name_node = children.at("name");
    EXPECT_EQ(name_node.visit_count(), 4u);
    EXPECT_EQ(name_node.scalars().string_count(), 4u);

    // "email" field: present in 2 users only
    auto& email_node = children.at("email");
    EXPECT_EQ(email_node.visit_count(), 2u);
    EXPECT_EQ(email_node.scalars().string_count(), 2u);

    // "age" field: present in 2 users only
    auto& age_node = children.at("age");
    EXPECT_EQ(age_node.visit_count(), 2u);
    EXPECT_EQ(age_node.scalars().number_count(), 2u);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_min(), 25.0);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_max(), 30.0);
    EXPECT_TRUE(age_node.scalars().all_integers());

    // "phone" field: present in 1 user only
    auto& phone_node = children.at("phone");
    EXPECT_EQ(phone_node.visit_count(), 1u);
    EXPECT_EQ(phone_node.scalars().string_count(), 1u);

    // "tax_id" field: present in 2 orgs only
    auto& tax_id_node = children.at("tax_id");
    EXPECT_EQ(tax_id_node.visit_count(), 2u);
    EXPECT_EQ(tax_id_node.scalars().string_count(), 2u);

    // "employee_count" field: present in 2 orgs only
    auto& emp_node = children.at("employee_count");
    EXPECT_EQ(emp_node.visit_count(), 2u);
    EXPECT_EQ(emp_node.scalars().number_count(), 2u);
    EXPECT_DOUBLE_EQ(emp_node.scalars().numeric_min(), 50.0);
    EXPECT_DOUBLE_EQ(emp_node.scalars().numeric_max(), 500.0);
    EXPECT_TRUE(emp_node.scalars().all_integers());
}

TEST(CollectorIntegrationTest, SimpleNdjson) {
    // Use simple.ndjson: 5 records, some with optional "email" field
    std::ifstream file(kTestDataDir + "/simple.ndjson");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(parse_result.records.size(), 5u);

    autoschema::StringInternTable intern;
    Collector c(intern);
    rc = c.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    EXPECT_EQ(c.root().visit_count(), 5u);
    EXPECT_EQ(c.root().objects().size(), 5u);

    // "name": present in all 5
    auto& name_node = c.root().field_children().at("name");
    EXPECT_EQ(name_node.visit_count(), 5u);
    EXPECT_EQ(name_node.scalars().string_count(), 5u);

    // "email": present in 2 of 5
    auto& email_node = c.root().field_children().at("email");
    EXPECT_EQ(email_node.visit_count(), 2u);
    EXPECT_EQ(email_node.scalars().string_count(), 2u);

    // "active": present in all 5, boolean type
    auto& active_node = c.root().field_children().at("active");
    EXPECT_EQ(active_node.visit_count(), 5u);
    EXPECT_EQ(active_node.scalars().boolean_count(), 5u);
    EXPECT_EQ(active_node.scalars().true_count(), 3u);  // Alice, Charlie, Diana

    // "age": present in all 5, numeric
    auto& age_node = c.root().field_children().at("age");
    EXPECT_EQ(age_node.visit_count(), 5u);
    EXPECT_EQ(age_node.scalars().number_count(), 5u);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_min(), 22.0);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_max(), 35.0);
}

TEST(CollectorIntegrationTest, NestedOrders) {
    std::ifstream file(kTestDataDir + "/nested_orders.json");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(parse_result.records.size(), 2u);

    autoschema::StringInternTable intern;
    Collector c(intern);
    rc = c.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    // Root: 2 customer records
    EXPECT_EQ(c.root().visit_count(), 2u);
    EXPECT_EQ(c.root().objects().size(), 2u);
    EXPECT_EQ(c.root().field_children().size(), 2u);  // customer, orders

    // orders: array visited twice (once per customer)
    auto& orders_node = c.root().field_children().at("orders");
    EXPECT_EQ(orders_node.visit_count(), 2u);
    EXPECT_TRUE(orders_node.has_element_child());

    // orders[]: 3 total order objects (2 from Alice, 1 from Bob)
    auto& order_elem = orders_node.element_child();
    EXPECT_EQ(order_elem.context().str(), "root.orders[]");
    EXPECT_EQ(order_elem.visit_count(), 3u);
    EXPECT_EQ(order_elem.objects().size(), 3u);

    // orders[].items: array visited 3 times
    auto& items_node = order_elem.field_children().at("items");
    EXPECT_EQ(items_node.visit_count(), 3u);
    EXPECT_TRUE(items_node.has_element_child());

    // orders[].items[]: 4 total line items
    auto& item_elem = items_node.element_child();
    EXPECT_EQ(item_elem.context().str(), "root.orders[].items[]");
    EXPECT_EQ(item_elem.visit_count(), 4u);
    EXPECT_EQ(item_elem.objects().size(), 4u);

    // orders[].items[].price: 4 numeric values
    auto& price_node = item_elem.field_children().at("price");
    EXPECT_EQ(price_node.scalars().number_count(), 4u);
    EXPECT_DOUBLE_EQ(price_node.scalars().numeric_min(), 9.99);
    EXPECT_DOUBLE_EQ(price_node.scalars().numeric_max(), 49.99);

    // orders[].shipping: nested object
    auto& shipping_node = order_elem.field_children().at("shipping");
    EXPECT_EQ(shipping_node.visit_count(), 3u);
    EXPECT_EQ(shipping_node.objects().size(), 3u);
    EXPECT_EQ(shipping_node.context().str(), "root.orders[].shipping");

    // orders[].shipping.city: 3 string values
    auto& city_node = shipping_node.field_children().at("city");
    EXPECT_EQ(city_node.scalars().string_count(), 3u);
    EXPECT_EQ(city_node.scalars().string_values().size(), 2u);  // NYC, LA
}
