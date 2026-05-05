// tests/test_parser.cpp
#include "parser.h"
#include "test_util.h"

DECLARE_TESTS();

static void test_empty_class_with_main() {
    // class Base { public static void main(String[] args) { } }
    Lexer l("class Base { public static void main(String[] args) { } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASSERT_EQ(root->node_type, PROGRAM);
    ASSERT_EQ(root->children.size(), 1u);
    ASTNode* mc = root->children[0].get();
    ASSERT_EQ(mc->node_type, MAINCLASS);
    ASSERT_EQ(mc->str_val, "Base");
    ASSERT_EQ(mc->has_curly_braces, true);
    ASSERT_EQ(mc->children.size(), 3u);
    ASSERT_EQ(mc->children[0]->node_type, STATIC_VAR_DECL_LIST);
    ASSERT_EQ(mc->children[1]->node_type, STATIC_METHOD_DECL_LIST);
    ASSERT_EQ(mc->children[2]->node_type, MAINMETHOD);

    ASTNode* mm = mc->children[2].get();
    ASSERT_EQ(mm->str_val, "args");
    ASSERT_EQ(mm->has_curly_braces, true);
    ASSERT_EQ(mm->children.size(), 1u);
    ASSERT_EQ(mm->children[0]->node_type, STATEMENT_LIST);
    ASSERT_EQ(mm->children[0]->has_curly_braces, true);
}

static void test_static_var_decl() {
    // class C { private static int x = 5; public static void main(String[] args) { } }
    Lexer l("class C { private static int x = 5; public static void main(String[] args) { } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* sdl = mc->children[0].get();
    ASSERT_EQ(sdl->node_type, STATIC_VAR_DECL_LIST);
    ASSERT_EQ(sdl->children.size(), 1u);

    ASTNode* svd = sdl->children[0].get();
    ASSERT_EQ(svd->node_type, STATIC_VAR_DECL);
    ASTNode* vd = svd->children[0].get();
    ASSERT_EQ(vd->node_type, VAR_DECL);
    ASSERT_EQ(vd->is_static, true);
    ASSERT_EQ(vd->str_val, "x");
    ASSERT_EQ(vd->children.size(), 2u); // Type, INIT
    ASSERT_EQ(vd->children[0]->node_type, PRIME_TYPE);
    ASSERT_EQ(vd->children[0]->data_type, INT);
    ASSERT_EQ(vd->children[1]->node_type, INIT);
    ASSERT_EQ(vd->children[1]->children[0]->node_type, EXP_TYPE);
    ASSERT_EQ(vd->children[1]->children[0]->int_val, 5);
}

static void test_static_method_decl() {
    // class C { public static int foo() { return 1; } public static void main(String[] args) { } }
    Lexer l("class C { public static int foo() { return 1; } public static void main(String[] args) { } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* smdl = mc->children[1].get();
    ASSERT_EQ(smdl->node_type, STATIC_METHOD_DECL_LIST);
    ASSERT_EQ(smdl->children.size(), 1u);

    ASTNode* smd = smdl->children[0].get();
    ASSERT_EQ(smd->node_type, STATIC_METHOD_DECL);
    ASSERT_EQ(smd->str_val, "foo");
    ASSERT_EQ(smd->has_curly_braces, true);
    ASSERT_EQ(smd->children.size(), 2u); // ReturnType, StatementList
    ASSERT_EQ(smd->children[0]->node_type, PRIME_TYPE);
    ASSERT_EQ(smd->children[0]->data_type, INT);
    ASSERT_EQ(smd->children[1]->node_type, STATEMENT_LIST);
}

static void test_operator_precedence() {
    // 1 + 2 * 3 => + at top level, * in right child (so * binds tighter)
    Lexer l("class C { public static void main(String[] args) { int x = 1 + 2 * 3; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    // Navigate to the INIT's expression
    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASSERT_EQ(vd->node_type, VAR_DECL);

    // vd children: Type, INIT
    ASTNode* init = vd->children[1].get();
    ASSERT_EQ(init->node_type, INIT);
    ASTNode* exp = init->children[0].get();
    ASSERT_EQ(exp->node_type, EXP_PLUS);

    // Left child of + should be 1 (EXP_TYPE)
    ASTNode* left = exp->children[0].get();
    ASSERT_EQ(left->node_type, EXP_TYPE);
    ASSERT_EQ(left->int_val, 1);

    // Right child of + should be * (EXP_OPERATION)
    ASTNode* right = exp->children[1].get();
    ASSERT_EQ(right->node_type, EXP_OPERATION);
    ASSERT_EQ(right->str_val, "*");
}

static void test_if_else() {
    Lexer l("class C { public static void main(String[] args) { "
            "if (true) { int x = 1; } else { int y = 2; } } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* iff = sl->children[0].get();
    ASSERT_EQ(iff->node_type, IF);

    // Condition is wrapped in EXP
    ASSERT_EQ(iff->children.size(), 3u);
    ASSERT_EQ(iff->children[0]->node_type, EXP);
    ASSERT_EQ(iff->children[0]->children[0]->node_type, EXP_TYPE);
    ASSERT_EQ(iff->children[0]->children[0]->bool_val, true);

    // Then branch is a STATEMENT block
    ASSERT_EQ(iff->children[1]->node_type, STATEMENT);
    ASSERT_EQ(iff->children[1]->has_curly_braces, true);

    // Else branch is a STATEMENT block
    ASSERT_EQ(iff->children[2]->node_type, STATEMENT);
    ASSERT_EQ(iff->children[2]->has_curly_braces, true);
}

static void test_while() {
    Lexer l("class C { public static void main(String[] args) { "
            "while (x < 10) { x = x + 1; } } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* wh = sl->children[0].get();
    ASSERT_EQ(wh->node_type, WHILE);
    ASSERT_EQ(wh->children.size(), 2u);

    // Condition wrapped in EXP
    ASSERT_EQ(wh->children[0]->node_type, EXP);
    ASSERT_EQ(wh->children[0]->children[0]->node_type, EXP_OPERATION_COMP);
    ASSERT_EQ(wh->children[0]->children[0]->str_val, "<");

    // Body
    ASSERT_EQ(wh->children[1]->node_type, STATEMENT);
    ASSERT_EQ(wh->children[1]->has_curly_braces, true);
}

static void test_array_1d_decl() {
    Lexer l("class C { public static void main(String[] args) { int[] a = new int[10]; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASSERT_EQ(vd->node_type, VAR_DECL);
    ASSERT_EQ(vd->children[0]->node_type, TYPE_ONE_ARR);
    ASSERT_EQ(vd->children[1]->node_type, INIT);
    ASSERT_EQ(vd->children[1]->children[0]->node_type, EXP_ONE_ARR);
}

static void test_array_2d_decl() {
    Lexer l("class C { public static void main(String[] args) { int[][] a = new int[10][20]; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASSERT_EQ(vd->node_type, VAR_DECL);
    ASSERT_EQ(vd->children[0]->node_type, TYPE_TWO_ARR);
    ASSERT_EQ(vd->children[1]->node_type, INIT);
    ASSERT_EQ(vd->children[1]->children[0]->node_type, EXP_TWO_ARR);
}

static void test_println() {
    Lexer l("class C { public static void main(String[] args) { "
            "System.out.println(42); } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* pln = sl->children[0].get();
    ASSERT_EQ(pln->node_type, PRINTLN);
    ASSERT_EQ(pln->children[0]->node_type, EXP_TYPE);
    ASSERT_EQ(pln->children[0]->int_val, 42);
}

static void test_base_java() {
    // class Base { public static void main(String[] args) { System.out.println(args[0]); } }
    Lexer l("class Base { public static void main(String[] args) { "
            "System.out.println(args[0]); } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASSERT_EQ(root->node_type, PROGRAM);
    ASTNode* mc = root->children[0].get();
    ASSERT_EQ(mc->str_val, "Base");

    ASTNode* mm = mc->children[2].get();
    ASSERT_EQ(mm->str_val, "args");

    ASTNode* sl = mm->children[0].get();
    ASTNode* pln = sl->children[0].get();
    ASSERT_EQ(pln->node_type, PRINTLN);

    // args[0] -> EXP_LEFT -> LEFTVALUE_ONE_ARR
    ASTNode* arg = pln->children[0].get();
    ASSERT_EQ(arg->node_type, EXP_LEFT);
    ASTNode* lv = arg->children[0].get();
    ASSERT_EQ(lv->node_type, LEFTVALUE_ONE_ARR);
    ASSERT_EQ(lv->str_val, "args");
    ASSERT_EQ(lv->children[0]->node_type, EXP_TYPE);
    ASSERT_EQ(lv->children[0]->int_val, 0);
}

static void test_method_call() {
    Lexer l("class C { public static int foo(int x) { return x; } "
            "public static void main(String[] args) { int y = foo(1); } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    // Check the method call in main
    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASSERT_EQ(vd->node_type, VAR_DECL);

    // vd -> children: Type, INIT -> children: EXP_METHOD_CALL
    ASTNode* init = vd->children[1].get();
    ASSERT_EQ(init->node_type, INIT);
    ASTNode* emc = init->children[0].get();
    ASSERT_EQ(emc->node_type, EXP_METHOD_CALL);
    ASTNode* mcall = emc->children[0].get();
    ASSERT_EQ(mcall->node_type, METHOD_CALL);
    ASSERT_EQ(mcall->str_val, "foo");
}

static void test_parse_int() {
    Lexer l("class C { public static void main(String[] args) { "
            "int x = Integer.parseInt(args[0]); } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASSERT_EQ(vd->node_type, VAR_DECL);

    ASTNode* init = vd->children[1].get();
    ASSERT_EQ(init->node_type, INIT);
    ASTNode* emc = init->children[0].get();
    ASSERT_EQ(emc->node_type, EXP_METHOD_CALL);
    ASTNode* pi = emc->children[0].get();
    ASSERT_EQ(pi->node_type, PARSE_INT);
    ASSERT_EQ(pi->children.size(), 1u);
    // args[0] -> EXP_LEFT
    ASTNode* arg = pi->children[0].get();
    ASSERT_EQ(arg->node_type, EXP_LEFT);
    ASSERT_EQ(arg->children[0]->node_type, LEFTVALUE_ONE_ARR);
}

static void test_nested_if() {
    Lexer l("class C { public static void main(String[] args) { "
            "if (x) { if (y) { int a = 1; } else { int b = 2; } } else { int c = 3; } } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* outer = sl->children[0].get();
    ASSERT_EQ(outer->node_type, IF);

    // Then branch of outer if is a block containing inner if
    ASTNode* thenBlock = outer->children[1].get();
    ASSERT_EQ(thenBlock->node_type, STATEMENT);
    ASSERT_EQ(thenBlock->children[0]->node_type, STATEMENT_LIST);
    ASSERT_EQ(thenBlock->children[0]->children[0]->node_type, IF);

    // Else branch of outer if
    ASTNode* elseBlock = outer->children[2].get();
    ASSERT_EQ(elseBlock->node_type, STATEMENT);
}

static void test_comma_var_decls() {
    Lexer l("class C { public static void main(String[] args) { int x, y = 5, z; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASSERT_EQ(vd->node_type, VAR_DECL);
    ASSERT_EQ(vd->str_val, "x");

    // vd children: Type, INIT (for y=5), ID_EXP_LIST (for z)
    // x has no init, so first child after type is INIT (for y)
    // Wait, x has no init. Let me think...
    // parseVarDeclStatement:
    //   parseType() -> Type
    //   expect(TOK_IDENT) -> "x"
    //   cur_ is now ',' (not OP_ASSIGN), so no INIT for x
    //   vd->children = [Type]
    //   cur_ is COMMA -> enter while loop
    //     advance() consume ','
    //     nextId = "y"
    //     expect(TOK_IDENT) -> cur_ is now '='
    //     cur_ == OP_ASSIGN -> create INIT, advance(), parseExp -> "5"
    //     idel->children = [INIT], str_val = "y"
    //     vd->addChild(idel) -> vd->children = [Type, ID_EXP_LIST(y,INIT)]
    //   cur_ is COMMA -> enter while loop
    //     advance() consume ','
    //     nextId = "z"
    //     expect(TOK_IDENT) -> cur_ is now ';'
    //     cur_ != OP_ASSIGN -> no INIT for z
    //     idel->children = [], str_val = "z"
    //     vd->addChild(idel) -> vd->children = [Type, ID_EXP_LIST(y), ID_EXP_LIST(z)]

    ASSERT_EQ(vd->children.size(), 3u);
    ASSERT_EQ(vd->children[0]->node_type, PRIME_TYPE);

    // First ID_EXP_LIST for y
    ASTNode* idel1 = vd->children[1].get();
    ASSERT_EQ(idel1->node_type, ID_EXP_LIST);
    ASSERT_EQ(idel1->str_val, "y");
    ASSERT_EQ(idel1->children.size(), 1u);
    ASSERT_EQ(idel1->children[0]->node_type, INIT);

    // Second ID_EXP_LIST for z
    ASTNode* idel2 = vd->children[2].get();
    ASSERT_EQ(idel2->node_type, ID_EXP_LIST);
    ASSERT_EQ(idel2->str_val, "z");
    ASSERT_EQ(idel2->children.size(), 0u);
}

static void test_2d_array_access() {
    Lexer l("class C { public static void main(String[] args) { int x = a[i][j]; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASTNode* init = vd->children[1].get();
    ASTNode* exp = init->children[0].get();
    ASSERT_EQ(exp->node_type, EXP_LEFT);
    ASTNode* lv = exp->children[0].get();
    ASSERT_EQ(lv->node_type, LEFTVALUE_TWO_ARR);
    ASSERT_EQ(lv->str_val, "a");
    ASSERT_EQ(lv->children.size(), 2u);
    ASSERT_EQ(lv->children[0]->node_type, EXP_LEFT); // i -> EXP_LEFT(LEFTVALUE_ID)
    ASSERT_EQ(lv->children[1]->node_type, EXP_LEFT); // j -> EXP_LEFT(LEFTVALUE_ID)
}

static void test_length() {
    Lexer l("class C { public static void main(String[] args) { int x = a.length; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASTNode* init = vd->children[1].get();
    ASTNode* exp = init->children[0].get();
    ASSERT_EQ(exp->node_type, EXP_LENGTH);
    ASTNode* lv = exp->children[0].get();
    ASSERT_EQ(lv->node_type, LEFTVALUE_ID);
    ASSERT_EQ(lv->str_val, "a");
}

static void test_method_call_statement() {
    Lexer l("class C { public static int foo(int x) { return x; } "
            "public static void main(String[] args) { foo(1); } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* smc = sl->children[0].get();
    ASSERT_EQ(smc->node_type, STATEMENT_METHOD_CALL);
    ASTNode* mcall = smc->children[0].get();
    ASSERT_EQ(mcall->node_type, METHOD_CALL);
    ASSERT_EQ(mcall->str_val, "foo");
}

static void test_unary_not() {
    Lexer l("class C { public static void main(String[] args) { boolean x = !true; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASTNode* init = vd->children[1].get();
    ASTNode* exp = init->children[0].get();
    ASSERT_EQ(exp->node_type, EXP_LOGIC_NOT);
    ASSERT_EQ(exp->children[0]->node_type, EXP_TYPE);
    ASSERT_EQ(exp->children[0]->bool_val, true);
}

static void test_assignment() {
    Lexer l("class C { public static void main(String[] args) { int x = 1; x = 2; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASSERT_EQ(sl->children.size(), 2u);
    ASSERT_EQ(sl->children[1]->node_type, ASSIGN);

    ASTNode* assign = sl->children[1].get();
    ASSERT_EQ(assign->children[0]->node_type, LEFTVALUE_ID);
    ASSERT_EQ(assign->children[0]->str_val, "x");
    // rhs is wrapped in EXP
    ASSERT_EQ(assign->children[1]->node_type, EXP);
    ASSERT_EQ(assign->children[1]->children[0]->node_type, EXP_TYPE);
    ASSERT_EQ(assign->children[1]->children[0]->int_val, 2);
}

static void test_return() {
    Lexer l("class C { public static int foo() { return 42; } "
            "public static void main(String[] args) { } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* smdl = mc->children[1].get();
    ASTNode* smd = smdl->children[0].get();
    ASTNode* sl = smd->children[2].get(); // StatementList (third child after Type, no FormalList)
    // Wait, let me check: STATIC_METHOD_DECL[ReturnType, FormalList?, StatementList]
    // foo() has no params, so no FormalList.
    // smd->children = [PRIME_TYPE(INT), STATEMENT_LIST]
    ASSERT_EQ(smdl->children.size(), 1u);
    smd = smdl->children[0].get();
    ASSERT_EQ(smd->children.size(), 2u); // Type, StatementList (no FormalList)
    ASSERT_EQ(smd->children[0]->node_type, PRIME_TYPE);
    sl = smd->children[1].get();
    ASSERT_EQ(sl->children[0]->node_type, RETURN);
}

static void test_string_concat() {
    Lexer l("class C { public static void main(String[] args) { "
            "System.out.println(\"hello\" + \" world\"); } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* pln = sl->children[0].get();
    ASSERT_EQ(pln->node_type, PRINTLN);
    ASTNode* exp = pln->children[0].get();
    ASSERT_EQ(exp->node_type, EXP_PLUS);
    ASSERT_EQ(exp->children[0]->node_type, EXP_TYPE);
    ASSERT_EQ(exp->children[0]->data_type, STRING);
}

static void test_print() {
    Lexer l("class C { public static void main(String[] args) { "
            "System.out.print(42); } }");
    Parser par(l);
    ASTNode* root = par.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* pn = sl->children[0].get();
    ASSERT_EQ(pn->node_type, PRINT);
    ASSERT_EQ(pn->children[0]->node_type, EXP_TYPE);
}

static void test_length_on_1d_array() {
    // a[i].length -> EXP_LENGTH wrapping LEFTVALUE_ONE_ARR
    Lexer l("class C { public static void main(String[] args) { int x = a[i].length; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASTNode* init = vd->children[1].get();
    ASTNode* exp = init->children[0].get();
    ASSERT_EQ(exp->node_type, EXP_LENGTH);
    ASTNode* lv = exp->children[0].get();
    ASSERT_EQ(lv->node_type, LEFTVALUE_ONE_ARR);
    ASSERT_EQ(lv->str_val, "a");
    ASSERT_EQ(lv->children[0]->node_type, EXP_LEFT); // index: i
}

static void test_length_on_2d_array() {
    // a[i][j].length -> EXP_LENGTH wrapping LEFTVALUE_TWO_ARR
    Lexer l("class C { public static void main(String[] args) { int x = a[i][j].length; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASTNode* init = vd->children[1].get();
    ASTNode* exp = init->children[0].get();
    ASSERT_EQ(exp->node_type, EXP_LENGTH);
    ASTNode* lv = exp->children[0].get();
    ASSERT_EQ(lv->node_type, LEFTVALUE_TWO_ARR);
    ASSERT_EQ(lv->str_val, "a");
    ASSERT_EQ(lv->children.size(), 2u); // two indices
}

static void test_logical_or_and() {
    Lexer l("class C { public static void main(String[] args) { "
            "boolean x = a || b && c; } }");
    Parser p(l);
    ASTNode* root = p.parseProgram();

    // || has lower precedence than &&, so: a || (b && c)
    ASTNode* mc = root->children[0].get();
    ASTNode* mm = mc->children[2].get();
    ASTNode* sl = mm->children[0].get();
    ASTNode* vd = sl->children[0].get();
    ASTNode* init = vd->children[1].get();
    ASTNode* exp = init->children[0].get();
    ASSERT_EQ(exp->node_type, EXP_LOGIC);
    ASSERT_EQ(exp->str_val, "||");

    // Left: a (EXP_LEFT)
    ASSERT_EQ(exp->children[0]->node_type, EXP_LEFT);
    // Right: b && c (EXP_LOGIC)
    ASSERT_EQ(exp->children[1]->node_type, EXP_LOGIC);
    ASSERT_EQ(exp->children[1]->str_val, "&&");
}

REGISTER_TEST(test_empty_class_with_main);
REGISTER_TEST(test_static_var_decl);
REGISTER_TEST(test_static_method_decl);
REGISTER_TEST(test_operator_precedence);
REGISTER_TEST(test_if_else);
REGISTER_TEST(test_while);
REGISTER_TEST(test_array_1d_decl);
REGISTER_TEST(test_array_2d_decl);
REGISTER_TEST(test_println);
REGISTER_TEST(test_base_java);
REGISTER_TEST(test_method_call);
REGISTER_TEST(test_parse_int);
REGISTER_TEST(test_nested_if);
REGISTER_TEST(test_comma_var_decls);
REGISTER_TEST(test_2d_array_access);
REGISTER_TEST(test_length);
REGISTER_TEST(test_method_call_statement);
REGISTER_TEST(test_unary_not);
REGISTER_TEST(test_assignment);
REGISTER_TEST(test_return);
REGISTER_TEST(test_string_concat);
REGISTER_TEST(test_print);
REGISTER_TEST(test_logical_or_and);
REGISTER_TEST(test_length_on_1d_array);
REGISTER_TEST(test_length_on_2d_array);

TEST_MAIN()
