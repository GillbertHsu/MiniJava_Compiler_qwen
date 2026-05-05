// tests/test_symtab.cpp
#include "symtab.h"
#include "lexer.h"
#include "parser.h"
#include "test_util.h"

DECLARE_TESTS();

// --- SymbolTable unit tests ---

static void test_scope_chain_lookup() {
    // Parent scope has "x", child can lookup "x" via chain
    SymbolTable parent;
    SymbolInfo x;
    x.name = "x";
    x.type = INT;
    parent.insert("x", x);

    SymbolTable child(&parent);
    SymbolInfo y;
    y.name = "y";
    y.type = BOOLEAN;
    child.insert("y", y);

    // Child should find "y" (local) and "x" (via parent)
    SymbolInfo found;
    ASSERT_TRUE(child.lookup("y", found));
    ASSERT_EQ(found.name, "y");
    ASSERT_EQ(found.type, BOOLEAN);

    ASSERT_TRUE(child.lookup("x", found));
    ASSERT_EQ(found.name, "x");
    ASSERT_EQ(found.type, INT);

    // Parent should NOT find "y"
    ASSERT_EQ(parent.lookup("y", found), false);
}

static void test_lookup_local_only() {
    SymbolTable parent;
    SymbolInfo x;
    x.name = "x";
    x.type = INT;
    parent.insert("x", x);

    SymbolTable child(&parent);
    SymbolInfo y;
    y.name = "y";
    y.type = BOOLEAN;
    child.insert("y", y);

    SymbolInfo found;
    // lookupLocal on child finds "y" but not "x"
    ASSERT_TRUE(child.lookupLocal("y", found));
    ASSERT_EQ(found.name, "y");
    ASSERT_EQ(child.lookupLocal("x", found), false);

    // lookupLocal on parent finds "x" but not "y"
    ASSERT_TRUE(parent.lookupLocal("x", found));
    ASSERT_EQ(parent.lookupLocal("y", found), false);
}

static void test_duplicate_insert_returns_false() {
    SymbolTable st;
    SymbolInfo a;
    a.name = "a";
    a.type = INT;
    ASSERT_TRUE(st.insert("a", a));

    SymbolInfo a2;
    a2.name = "a";
    a2.type = BOOLEAN;
    ASSERT_EQ(st.insert("a", a2), false);

    // Original value should be unchanged
    SymbolInfo found;
    st.lookupLocal("a", found);
    ASSERT_EQ(found.type, INT);
}

static void test_method_table_lookup() {
    MethodTable mt;
    SymbolInfo mi;
    mi.name = "foo";
    mi.type = INT;
    mi.is_method = true;
    mi.num_params = 2;
    ASSERT_TRUE(mt.insert("foo", mi));

    SymbolInfo found;
    ASSERT_TRUE(mt.lookup("foo", found));
    ASSERT_EQ(found.name, "foo");
    ASSERT_EQ(found.is_method, true);
    ASSERT_EQ(found.num_params, 2);

    // Duplicate returns false
    SymbolInfo mi2;
    mi2.name = "foo";
    mi2.type = BOOLEAN;
    ASSERT_EQ(mt.insert("foo", mi2), false);

    // Unknown method
    ASSERT_EQ(mt.lookup("bar", found), false);
}

static void test_three_level_scope_chain() {
    SymbolTable grandparent;
    SymbolInfo g;
    g.name = "g";
    g.type = INT;
    grandparent.insert("g", g);

    SymbolTable parent(&grandparent);
    SymbolInfo p;
    p.name = "p";
    p.type = BOOLEAN;
    parent.insert("p", p);

    SymbolTable child(&parent);
    SymbolInfo c;
    c.name = "c";
    c.type = STRING;
    child.insert("c", c);

    SymbolInfo found;
    // Child can see all three
    ASSERT_TRUE(child.lookup("g", found));
    ASSERT_TRUE(child.lookup("p", found));
    ASSERT_TRUE(child.lookup("c", found));

    // Parent cannot see child's
    ASSERT_TRUE(parent.lookup("g", found));
    ASSERT_TRUE(parent.lookup("p", found));
    ASSERT_EQ(parent.lookup("c", found), false);

    // Grandparent can only see its own
    ASSERT_TRUE(grandparent.lookup("g", found));
    ASSERT_EQ(grandparent.lookup("p", found), false);
}

// --- SymbolTableBuilder integration tests ---

static void test_builder_simple_main() {
    // class C { public static void main(String[] args) { int x = 1; } }
    Lexer l("class C { public static void main(String[] args) { int x = 1; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    SymbolTableBuilder builder(root);
    builder.build();

    // main should be in MethodTable
    SymbolInfo found;
    ASSERT_TRUE(builder.methodTable().lookup("main", found));
    ASSERT_EQ(found.is_method, true);

    // Navigate to the STATEMENT_LIST inside MAINMETHOD
    ASTNode* mc = root->children[0].get();   // MAINCLASS
    ASTNode* mm = mc->children[2].get();     // MAINMETHOD
    ASTNode* sl = mm->children[0].get();     // STATEMENT_LIST

    // "args" should be in the STATEMENT_LIST scope (inserted as implicit param)
    ASSERT_TRUE(sl->scope);
    ASSERT_TRUE(sl->scope->lookupLocal("args", found));
    ASSERT_EQ(found.type, STRING);
    ASSERT_EQ(found.array_dim, 1);
    ASSERT_EQ(found.is_arg, true);

    // "x" should also be in the STATEMENT_LIST scope
    ASSERT_TRUE(sl->scope->lookupLocal("x", found));
    ASSERT_EQ(found.name, "x");
    ASSERT_EQ(found.type, INT);
    ASSERT_EQ(found.array_dim, 0);
}

static void test_builder_static_var() {
    // class C { private static int count = 0; public static void main(String[] args) { } }
    Lexer l("class C { private static int count = 0; public static void main(String[] args) { } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    SymbolTableBuilder builder(root);
    builder.build();

    ASTNode* mc = root->children[0].get();  // MAINCLASS
    SymbolInfo found;

    // "count" should be in the MAINCLASS scope (static var)
    ASSERT_TRUE(mc->scope);
    ASSERT_TRUE(mc->scope->lookupLocal("count", found));
    ASSERT_EQ(found.name, "count");
    ASSERT_EQ(found.type, INT);
    ASSERT_EQ(found.is_static, true);
}

static void test_builder_static_method() {
    // class C { public static int foo(int x) { return x; }
    //          public static void main(String[] args) { } }
    Lexer l("class C { public static int foo(int x) { return x; } "
            "public static void main(String[] args) { } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    SymbolTableBuilder builder(root);
    builder.build();

    // "foo" should be in MethodTable
    SymbolInfo found;
    ASSERT_TRUE(builder.methodTable().lookup("foo", found));
    ASSERT_EQ(found.name, "foo");
    ASSERT_EQ(found.is_method, true);
    ASSERT_EQ(found.type, INT);
    ASSERT_EQ(found.num_params, 1);

    // Navigate to STATIC_METHOD_DECL's STATEMENT_LIST scope
    ASTNode* mc = root->children[0].get();       // MAINCLASS
    ASTNode* smdl = mc->children[1].get();       // STATIC_METHOD_DECL_LIST
    ASTNode* smd = smdl->children[0].get();      // STATIC_METHOD_DECL
    // smd children: [ReturnType, FormalList, StatementList]
    ASTNode* sl = smd->children[2].get();        // STATEMENT_LIST

    // "x" (the param) should be in the method's statement list scope
    ASSERT_TRUE(sl->scope);
    ASSERT_TRUE(sl->scope->lookupLocal("x", found));
    ASSERT_EQ(found.name, "x");
    ASSERT_EQ(found.is_arg, true);
    ASSERT_EQ(found.type, INT);
}

static void test_builder_scope_chain_lookup() {
    // class C { private static int x = 5;
    //          public static void main(String[] args) { int y = x; } }
    // "x" declared in class scope should be visible in main body scope via chain
    Lexer l("class C { private static int x = 5; "
            "public static void main(String[] args) { int y = x; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    SymbolTableBuilder builder(root);
    builder.build();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();

    SymbolInfo found;
    // "x" is NOT local to sl, but should be found via lookup (parent chain)
    ASSERT_EQ(sl->scope->lookupLocal("x", found), false);
    ASSERT_TRUE(sl->scope->lookup("x", found));
    ASSERT_EQ(found.name, "x");
    ASSERT_EQ(found.type, INT);

    // "y" IS local to sl
    ASSERT_TRUE(sl->scope->lookupLocal("y", found));
}

static void test_builder_var_shadowing() {
    // class C { private static int x = 5;
    //          public static void main(String[] args) { int x = 10; } }
    // "x" in main body shadows the static "x"
    Lexer l("class C { private static int x = 5; "
            "public static void main(String[] args) { int x = 10; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    SymbolTableBuilder builder(root);
    builder.build();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();

    SymbolInfo found;
    // lookup should find the local "x" (shadowing)
    ASSERT_TRUE(sl->scope->lookup("x", found));
    // The local x should NOT be static
    ASSERT_EQ(found.is_static, false);
}

static void test_builder_assign_scope() {
    // class C { public static void main(String[] args) { int x = 1; x = 2; } }
    // The ASSIGN node's left-value should have scope set
    Lexer l("class C { public static void main(String[] args) { int x = 1; x = 2; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    SymbolTableBuilder builder(root);
    builder.build();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    // sl children: [VAR_DECL, ASSIGN]
    ASTNode* assign = sl->children[1].get();
    ASSERT_EQ(assign->node_type, ASSIGN);

    // Left-value should have scope set
    ASTNode* lv = assign->children[0].get();
    ASSERT_TRUE(lv->scope != nullptr);
    ASSERT_EQ(lv->str_val, "x");

    // Should be able to resolve "x" from that scope
    SymbolInfo found;
    ASSERT_TRUE(lv->scope->lookup("x", found));
    ASSERT_EQ(found.name, "x");
}

REGISTER_TEST(test_scope_chain_lookup);
REGISTER_TEST(test_lookup_local_only);
REGISTER_TEST(test_duplicate_insert_returns_false);
REGISTER_TEST(test_method_table_lookup);
REGISTER_TEST(test_three_level_scope_chain);
REGISTER_TEST(test_builder_simple_main);
REGISTER_TEST(test_builder_static_var);
REGISTER_TEST(test_builder_static_method);
REGISTER_TEST(test_builder_scope_chain_lookup);
REGISTER_TEST(test_builder_var_shadowing);
REGISTER_TEST(test_builder_assign_scope);

TEST_MAIN()
