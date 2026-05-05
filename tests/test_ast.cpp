// tests/test_ast.cpp
#include "ast.h"
#include "test_util.h"

DECLARE_TESTS();

static void test_default_values() {
    ASTNode node;
    ASSERT_EQ(node.node_type, PROGRAM);
    ASSERT_EQ(node.line, 0);
    ASSERT_EQ(node.data_type, UNDEFINED);
    ASSERT_EQ(node.str_val, std::string(""));
    ASSERT_EQ(node.int_val, 0);
    ASSERT_EQ(node.bool_val, false);
    ASSERT_TRUE(node.children.empty());
    ASSERT_TRUE(node.parent == nullptr);
    ASSERT_TRUE(node.scope == nullptr);
    ASSERT_EQ(node.is_static, false);
    ASSERT_EQ(node.has_curly_braces, false);
}

static void test_addChild_sets_parent() {
    ASTNode parent;
    parent.node_type = PROGRAM;
    auto child = std::make_unique<ASTNode>();
    child->node_type = MAINCLASS;
    ASTNode* raw = parent.addChild(std::move(child));
    ASSERT_TRUE(raw != nullptr);
    ASSERT_TRUE(raw->parent == &parent);
}

static void test_addChild_appends_to_children() {
    ASTNode parent;
    parent.node_type = PROGRAM;
    auto c1 = std::make_unique<ASTNode>();
    c1->node_type = MAINCLASS;
    auto c2 = std::make_unique<ASTNode>();
    c2->node_type = MAINMETHOD;
    parent.addChild(std::move(c1));
    parent.addChild(std::move(c2));
    ASSERT_EQ(parent.children.size(), 2u);
    ASSERT_EQ(parent.children[0]->node_type, MAINCLASS);
    ASSERT_EQ(parent.children[1]->node_type, MAINMETHOD);
    ASSERT_TRUE(parent.children[0]->parent == &parent);
    ASSERT_TRUE(parent.children[1]->parent == &parent);
}

static void test_data_type_name() {
    ASSERT_EQ(dataTypeName(UNDEFINED), std::string("undefined"));
    ASSERT_EQ(dataTypeName(STRING), std::string("String"));
    ASSERT_EQ(dataTypeName(INT), std::string("int"));
    ASSERT_EQ(dataTypeName(BOOLEAN), std::string("boolean"));
}

static void test_node_type_name() {
    ASTNode n;
    n.node_type = PROGRAM;
    ASSERT_EQ(n.nodeTypeName(), std::string("PROGRAM"));

    n.node_type = MAINCLASS;
    ASSERT_EQ(n.nodeTypeName(), std::string("MAINCLASS"));

    n.node_type = IF;
    ASSERT_EQ(n.nodeTypeName(), std::string("IF"));

    n.node_type = WHILE;
    ASSERT_EQ(n.nodeTypeName(), std::string("WHILE"));

    n.node_type = EXP_PLUS;
    ASSERT_EQ(n.nodeTypeName(), std::string("EXP_PLUS"));

    n.node_type = LEFTVALUE_ID;
    ASSERT_EQ(n.nodeTypeName(), std::string("LEFTVALUE_ID"));

    n.node_type = EXP_OPERATION_COMP;
    ASSERT_EQ(n.nodeTypeName(), std::string("EXP_OPERATION_COMP"));
}

static void test_unwrapExp_peels_wrappers() {
    // Build: EXP -> EXP -> MAINCLASS (two layers of wrapper)
    auto inner = std::make_unique<ASTNode>();
    inner->node_type = MAINCLASS;

    auto mid = std::make_unique<ASTNode>();
    mid->node_type = EXP;
    mid->addChild(std::move(inner));

    auto outer = std::make_unique<ASTNode>();
    outer->node_type = EXP;
    outer->addChild(std::move(mid));

    ASTNode* result = unwrapExp(outer.get());
    ASSERT_EQ(result->node_type, MAINCLASS);
}

static void test_unwrapExp_no_wrappers() {
    ASTNode node;
    node.node_type = IF;
    ASSERT_EQ(unwrapExp(&node), &node);
}

static void test_unwrapExp_null() {
    ASSERT_TRUE(unwrapExp(nullptr) == nullptr);
}

static void test_unwrapExp_empty_exp() {
    // An EXP node with no children should not be peeled
    ASTNode node;
    node.node_type = EXP;
    ASSERT_EQ(unwrapExp(&node), &node);
}

static void test_unwrapExp_multiple_children() {
    // An EXP node with multiple children should not be peeled
    ASTNode node;
    node.node_type = EXP;
    node.addChild(std::make_unique<ASTNode>());
    node.addChild(std::make_unique<ASTNode>());
    ASSERT_EQ(unwrapExp(&node), &node);
}

REGISTER_TEST(test_default_values);
REGISTER_TEST(test_addChild_sets_parent);
REGISTER_TEST(test_addChild_appends_to_children);
REGISTER_TEST(test_data_type_name);
REGISTER_TEST(test_node_type_name);
REGISTER_TEST(test_unwrapExp_peels_wrappers);
REGISTER_TEST(test_unwrapExp_no_wrappers);
REGISTER_TEST(test_unwrapExp_null);
REGISTER_TEST(test_unwrapExp_empty_exp);
REGISTER_TEST(test_unwrapExp_multiple_children);

TEST_MAIN()
