// tests/test_typecheck.cpp
#include "typecheck.h"
#include "lexer.h"
#include "parser.h"
#include "test_util.h"

DECLARE_TESTS();

// Helper: parse source, type-check, return (root, hasErrors)
static bool typecheck(const std::string& src) {
    Lexer l(src);
    Parser p(l);
    ASTNode* root = p.parseProgram();
    TypeChecker tc(root);
    return tc.check();
}

// --- Valid programs (should pass) ---

static void test_valid_program_passes() {
    // class C { public static void main(String[] args) { } }
    ASSERT_TRUE(typecheck(
        "class C { public static void main(String[] args) { } }"));
}

static void test_valid_int_plus_passes() {
    // int + int is valid
    ASSERT_TRUE(typecheck(
        "class C { public static void main(String[] args) { "
        "int x = 1 + 2; } }"));
}

static void test_valid_string_plus_passes() {
    // String + String is valid
    ASSERT_TRUE(typecheck(
        "class C { public static void main(String[] args) { "
        "String x = \"hello\" + \" world\"; } }"));
}

// --- Type errors ---

static void test_int_plus_bool_error() {
    // (1 < 2) produces BOOLEAN; BOOLEAN + INT is invalid
    ASSERT_TRUE(!typecheck(
        "class C { public static void main(String[] args) { "
        "int x = (1 < 2) + 1; } }"));
}

static void test_string_eq_error() {
    // == on String is not allowed
    ASSERT_TRUE(!typecheck(
        "class C { public static void main(String[] args) { "
        "boolean b = \"hello\" == \"world\"; } }"));
}

static void test_length_on_non_array() {
    // .length on a non-array variable
    ASSERT_TRUE(!typecheck(
        "class C { public static void main(String[] args) { "
        "int x = 1; "
        "int y = x.length; } }"));
}

static void test_valid_boolean_ops_pass() {
    // !a && b  -- parses as (!a) && b  -- all boolean, should pass
    ASSERT_TRUE(typecheck(
        "class C { public static void main(String[] args) { "
        "boolean a = true; boolean b = false; "
        "boolean c = !a && b; } }"));
}

static void test_valid_array_access_passes() {
    // a[i] on a 1D array, a[i][j] on a 2D array
    ASSERT_TRUE(typecheck(
        "class C { public static void main(String[] args) { "
        "int[] a = new int[5]; "
        "int[][] b = new int[5][5]; "
        "int x = a[0]; "
        "int y = b[0][0]; } }"));
}

static void test_array_access_on_non_array_fails() {
    // a[i] where a is not an array
    ASSERT_TRUE(!typecheck(
        "class C { public static void main(String[] args) { "
        "int a = 1; "
        "int x = a[0]; } }"));
}

static void test_valid_if_condition_int() {
    // if with INT condition is valid in MiniJava
    ASSERT_TRUE(typecheck(
        "class C { public static void main(String[] args) { "
        "if(1) { int x = 1; } else { int y = 2; } } }"));
}

static void test_valid_if_condition_boolean() {
    // if with BOOLEAN condition is valid
    ASSERT_TRUE(typecheck(
        "class C { public static void main(String[] args) { "
        "if(true) { int x = 1; } else { int y = 2; } } }"));
}

static void test_type_mismatch_in_var_init() {
    // int x = true;  -- BOOLEAN assigned to INT
    ASSERT_TRUE(!typecheck(
        "class C { public static void main(String[] args) { "
        "int x = true; } }"));
}

static void test_unknown_method_call() {
    // foo is declared, bar is not -- bar() should error
    ASSERT_TRUE(!typecheck(
        "class C { public static int foo(int x) { return x; } "
        "public static void main(String[] args) { "
        "int y = bar(); } }"));
}

static void test_known_method_call_passes() {
    // foo is declared and called -- should pass
    ASSERT_TRUE(typecheck(
        "class C { public static int foo(int x) { return x; } "
        "public static void main(String[] args) { "
        "int y = foo(1); } }"));
}

static void test_parseint_always_passes() {
    // Integer.parseInt is always valid in type checking
    ASSERT_TRUE(typecheck(
        "class C { public static void main(String[] args) { "
        "int x = Integer.parseInt(args[0]); } }"));
}

REGISTER_TEST(test_valid_program_passes);
REGISTER_TEST(test_valid_int_plus_passes);
REGISTER_TEST(test_valid_string_plus_passes);
REGISTER_TEST(test_int_plus_bool_error);
REGISTER_TEST(test_string_eq_error);
REGISTER_TEST(test_length_on_non_array);
REGISTER_TEST(test_valid_boolean_ops_pass);
REGISTER_TEST(test_valid_array_access_passes);
REGISTER_TEST(test_array_access_on_non_array_fails);
REGISTER_TEST(test_valid_if_condition_int);
REGISTER_TEST(test_valid_if_condition_boolean);
REGISTER_TEST(test_type_mismatch_in_var_init);
REGISTER_TEST(test_unknown_method_call);
REGISTER_TEST(test_known_method_call_passes);
REGISTER_TEST(test_parseint_always_passes);

TEST_MAIN()
