// tests/test_ir.cpp
#include "ir.h"
#include "lexer.h"
#include "parser.h"
#include "typecheck.h"
#include "test_util.h"

DECLARE_TESTS();

static bool labelStartsWith(const std::string& label, const std::string& prefix) {
    return label.rfind(prefix, 0) == 0;
}

static int findBlockByPrefix(const std::vector<BasicBlock>& blocks, const std::string& prefix) {
    for (int i = 0; i < (int)blocks.size(); i++) {
        if (labelStartsWith(blocks[i].label, prefix)) return i;
    }
    return -1;
}

static IRModule generateIR(const std::string& src) {
    Lexer l(src);
    Parser p(l);
    ASTNode* root = p.parseProgram();
    TypeChecker tc(root);
    tc.check();
    IRGenerator ir(root, tc.methodTable());
    return ir.generate();
}

// --- Basic IR generation ---

static void test_simple_main_generates_function() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { } }");

    ASSERT_EQ(mod.functions.size(), 1u);
    ASSERT_EQ(mod.functions[0].name, "main");
    ASSERT_EQ(mod.functions[0].blocks.size(), 1u);
    ASSERT_TRUE(labelStartsWith(mod.functions[0].blocks[0].label, "entry"));
}

static void test_main_param_injection() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { } }");

    IRFunction& f = mod.functions[0];
    ASSERT_EQ(f.numParams, 2);
    ASSERT_EQ(f.paramNames[0], "argc");
    ASSERT_EQ(f.paramNames[1], "argv");

    // Entry block should contain CONST_INT 8, ADD (argv + 8), CONST_INT 0, RETURN_VAL
    bool hasAdd = false;
    bool hasReturnVal = false;
    bool hasConstInt8 = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == ADD) hasAdd = true;
        if (instr.op == RETURN_VAL) hasReturnVal = true;
        if (instr.op == CONST_INT && instr.imm == 8) hasConstInt8 = true;
    }
    ASSERT_TRUE(hasAdd);
    ASSERT_TRUE(hasReturnVal);
    ASSERT_TRUE(hasConstInt8);
}

// --- Constant emission ---

static void test_int_constant_emission() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int x = 42; } }");

    IRFunction& f = mod.functions[0];
    bool foundConst42 = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == CONST_INT && instr.imm == 42) {
            foundConst42 = true;
        }
    }
    ASSERT_TRUE(foundConst42);
}

static void test_string_constant_emission() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "System.out.println(\"hello\"); } }");

    ASSERT_EQ(mod.stringConstants.size(), 1u);
    ASSERT_EQ(mod.stringConstants[0], "hello");

    IRFunction& f = mod.functions[0];
    bool foundConstStr = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == CONST_STR) {
            foundConstStr = true;
        }
    }
    ASSERT_TRUE(foundConstStr);
}

static void test_bool_constant_emission() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "boolean x = true; } }");

    IRFunction& f = mod.functions[0];
    bool foundConstBool = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == CONST_BOOL && instr.imm == 1) {
            foundConstBool = true;
        }
    }
    ASSERT_TRUE(foundConstBool);
}

// --- If generates correct blocks ---

static void test_if_generates_blocks() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "if (true) { int x = 1; } else { int y = 2; } } }");

    IRFunction& f = mod.functions[0];
    ASSERT_TRUE(f.blocks.size() >= 4u); // entry, if_then, if_else, if_merge

    std::vector<std::string> labels;
    for (auto& b : f.blocks) {
        labels.push_back(b.label);
    }
    bool hasIfThen = false, hasIfElse = false, hasIfMerge = false;
    for (auto& l : labels) {
        if (labelStartsWith(l, "if_then")) hasIfThen = true;
        if (labelStartsWith(l, "if_else")) hasIfElse = true;
        if (labelStartsWith(l, "if_merge")) hasIfMerge = true;
    }
    ASSERT_TRUE(hasIfThen);
    ASSERT_TRUE(hasIfElse);
    ASSERT_TRUE(hasIfMerge);

    // Check for CBRANCH and BRANCH instructions
    bool hasCBranch = false, hasBranch = false;
    for (auto& b : f.blocks) {
        for (auto& instr : b.instrs) {
            if (instr.op == CBRANCH) hasCBranch = true;
            if (instr.op == BRANCH) hasBranch = true;
        }
    }
    ASSERT_TRUE(hasCBranch);
    ASSERT_TRUE(hasBranch);
}

// --- While generates correct blocks ---

static void test_while_generates_blocks() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int i = 0; while (i < 10) { i = i + 1; } } }");

    IRFunction& f = mod.functions[0];
    std::vector<std::string> labels;
    for (auto& b : f.blocks) {
        labels.push_back(b.label);
    }
    bool hasHeader = false, hasBody = false, hasExit = false;
    for (auto& l : labels) {
        if (labelStartsWith(l, "while_header")) hasHeader = true;
        if (labelStartsWith(l, "while_body")) hasBody = true;
        if (labelStartsWith(l, "while_exit")) hasExit = true;
    }
    ASSERT_TRUE(hasHeader);
    ASSERT_TRUE(hasBody);
    ASSERT_TRUE(hasExit);

    // Check for CBRANCH (condition) and BRANCH (back-edge)
    bool hasCBranch = false, hasBranch = false;
    for (auto& b : f.blocks) {
        for (auto& instr : b.instrs) {
            if (instr.op == CBRANCH) hasCBranch = true;
            if (instr.op == BRANCH) hasBranch = true;
        }
    }
    ASSERT_TRUE(hasCBranch);
    ASSERT_TRUE(hasBranch);
}

// --- String constants collected ---

static void test_string_constants_collected() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "System.out.println(\"hello\"); "
        "System.out.println(\"world\"); } }");

    ASSERT_EQ(mod.stringConstants.size(), 2u);
    ASSERT_EQ(mod.stringConstants[0], "hello");
    ASSERT_EQ(mod.stringConstants[1], "world");
}

// --- Method calls generate PARAM + CALL ---

static void test_method_call_generates_param_call() {
    IRModule mod = generateIR(
        "class C { public static int foo(int x) { return x; } "
        "public static void main(String[] args) { "
        "int y = foo(1); } }");

    // foo is the first function generated (static methods before main)
    ASSERT_TRUE(mod.functions.size() >= 2u);
    IRFunction& mainFunc = mod.functions.back();
    ASSERT_EQ(mainFunc.name, "main");

    bool hasParam = false, hasCall = false;
    for (auto& b : mainFunc.blocks) {
        for (auto& instr : b.instrs) {
            if (instr.op == PARAM) hasParam = true;
            if (instr.op == CALL && instr.label == "foo") hasCall = true;
        }
    }
    ASSERT_TRUE(hasParam);
    ASSERT_TRUE(hasCall);
}

// --- Array allocation generates ALLOC_ARRAY ---

static void test_array_alloc_generates_alloc_array() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int[] a = new int[10]; } }");

    IRFunction& f = mod.functions[0];
    bool hasAlloc = false;
    for (auto& b : f.blocks) {
        for (auto& instr : b.instrs) {
            if (instr.op == ALLOC_ARRAY) hasAlloc = true;
        }
    }
    ASSERT_TRUE(hasAlloc);
}

static void test_array_2d_generates_alloc_array() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int[][] a = new int[3][4]; } }");

    IRFunction& f = mod.functions[0];
    int allocCount = 0;
    for (auto& b : f.blocks) {
        for (auto& instr : b.instrs) {
            if (instr.op == ALLOC_ARRAY) allocCount++;
        }
    }
    // First ALLOC_ARRAY for outer array, second for row allocation in loop
    ASSERT_TRUE(allocCount >= 2);
}

// --- Print generates PRINT_INT/PRINT_STR ---

static void test_println_generates_print() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "System.out.println(42); } }");

    IRFunction& f = mod.functions[0];
    bool hasPrintInt = false, hasPrintNewline = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == PRINT_INT) hasPrintInt = true;
        if (instr.op == PRINT_NEWLINE) hasPrintNewline = true;
    }
    ASSERT_TRUE(hasPrintInt);
    ASSERT_TRUE(hasPrintNewline);
}

static void test_println_string_generates_print_str() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "System.out.println(\"hi\"); } }");

    IRFunction& f = mod.functions[0];
    bool hasPrintStr = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == PRINT_STR) hasPrintStr = true;
    }
    ASSERT_TRUE(hasPrintStr);
}

// --- Static variables ---

static void test_static_var_init_generates_store() {
    IRModule mod = generateIR(
        "class C { private static int x = 5; "
        "public static void main(String[] args) { } }");

    ASSERT_EQ(mod.staticVars.size(), 1u);
    ASSERT_EQ(mod.staticVars[0], "x");

    IRFunction& f = mod.functions[0];
    bool hasStoreStatic = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == STORE_STATIC && instr.label == "x") {
            hasStoreStatic = true;
        }
    }
    ASSERT_TRUE(hasStoreStatic);
}

// --- SSA values created ---

static void test_ssa_values_created() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int x = 1 + 2; } }");

    IRFunction& f = mod.functions[0];
    // Should have: argc(0), argv(1), const 8(2), args(3), const 1(4), const 2(5), add(6)
    ASSERT_TRUE(f.values.size() >= 7u);
}

// --- Arithmetic operations ---

static void test_arithmetic_generates_add() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int x = 1 + 2; } }");

    IRFunction& f = mod.functions[0];
    bool hasAdd = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == ADD && instr.dst >= 0) hasAdd = true;
    }
    ASSERT_TRUE(hasAdd);
}

static void test_arithmetic_generates_sub() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int x = 5 - 3; } }");

    IRFunction& f = mod.functions[0];
    bool hasSub = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == SUB) hasSub = true;
    }
    ASSERT_TRUE(hasSub);
}

// --- Comparison operations ---

static void test_comparison_generates_cmp() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "boolean b = 1 < 2; } }");

    IRFunction& f = mod.functions[0];
    bool hasCmpLT = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == CMP_LT) hasCmpLT = true;
    }
    ASSERT_TRUE(hasCmpLT);
}

// --- Logical operations ---

static void test_logical_not_generates_not() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "boolean x = !true; } }");

    IRFunction& f = mod.functions[0];
    bool hasNot = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == NOT) hasNot = true;
    }
    ASSERT_TRUE(hasNot);
}

// --- Integer.parseInt generates CALL atoi ---

static void test_parseint_generates_call_atoi() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int x = Integer.parseInt(args[0]); } }");

    IRFunction& f = mod.functions[0];
    bool hasCallAtoi = false;
    for (auto& b : f.blocks) {
        for (auto& instr : b.instrs) {
            if (instr.op == CALL && instr.label == "atoi") hasCallAtoi = true;
        }
    }
    ASSERT_TRUE(hasCallAtoi);
}

// --- Return statement ---

static void test_return_in_method() {
    IRModule mod = generateIR(
        "class C { public static int foo() { return 42; } "
        "public static void main(String[] args) { } }");

    IRFunction& foo = mod.functions[0];
    ASSERT_EQ(foo.name, "foo");
    bool hasReturnVal = false;
    for (auto& b : foo.blocks) {
        for (auto& instr : b.instrs) {
            if (instr.op == RETURN_VAL) hasReturnVal = true;
        }
    }
    ASSERT_TRUE(hasReturnVal);
}

// --- Method parameters ---

static void test_method_params() {
    IRModule mod = generateIR(
        "class C { public static int foo(int x, int y) { return x; } "
        "public static void main(String[] args) { } }");

    IRFunction& foo = mod.functions[0];
    ASSERT_EQ(foo.numParams, 2);
    ASSERT_EQ(foo.paramNames[0], "x");
    ASSERT_EQ(foo.paramNames[1], "y");
}

// --- Assignment generates writeVar ---

static void test_assignment() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int x = 1; x = 2; } }");

    IRFunction& f = mod.functions[0];
    // Check for CONST_INT 2 (for the assignment x = 2)
    bool hasConst2 = false;
    for (auto& instr : f.blocks[0].instrs) {
        if (instr.op == CONST_INT && instr.imm == 2) hasConst2 = true;
    }
    ASSERT_TRUE(hasConst2);
}

// --- String concatenation with variables ---

static void test_string_var_concat_uses_str_concat() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "String s1 = \"hello\"; "
        "String s2 = \"world\"; "
        "String s3 = s1 + s2; } }");

    IRFunction& f = mod.functions[0];
    bool hasStrConcat = false;
    for (auto& b : f.blocks) {
        for (auto& instr : b.instrs) {
            if (instr.op == CALL && instr.label == "__str_concat") hasStrConcat = true;
        }
    }
    ASSERT_TRUE(hasStrConcat);
}

// --- While CFG predecessor correctness ---

static void test_while_cfg_pred_succ() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int i = 0; while (i < 10) { i = i + 1; } } }");

    IRFunction& f = mod.functions[0];
    int headerIdx = findBlockByPrefix(f.blocks, "while_header");
    int bodyIdx   = findBlockByPrefix(f.blocks, "while_body");
    int exitIdx   = findBlockByPrefix(f.blocks, "while_exit");
    ASSERT_TRUE(headerIdx >= 0);
    ASSERT_TRUE(bodyIdx >= 0);
    ASSERT_TRUE(exitIdx >= 0);

    // exit's preds should include header (CBANCH false-branch), not body
    bool headerInExitPreds = false;
    for (int p : f.blocks[exitIdx].preds) {
        if (p == headerIdx) headerInExitPreds = true;
    }
    ASSERT_TRUE(headerInExitPreds);

    // header's succs should include exit
    bool exitInHeaderSuccs = false;
    for (int s : f.blocks[headerIdx].succs) {
        if (s == exitIdx) exitInHeaderSuccs = true;
    }
    ASSERT_TRUE(exitInHeaderSuccs);
}

REGISTER_TEST(test_simple_main_generates_function);
REGISTER_TEST(test_main_param_injection);
REGISTER_TEST(test_int_constant_emission);
REGISTER_TEST(test_string_constant_emission);
REGISTER_TEST(test_bool_constant_emission);
REGISTER_TEST(test_if_generates_blocks);
REGISTER_TEST(test_while_generates_blocks);
REGISTER_TEST(test_string_constants_collected);
REGISTER_TEST(test_method_call_generates_param_call);
REGISTER_TEST(test_array_alloc_generates_alloc_array);
REGISTER_TEST(test_array_2d_generates_alloc_array);
REGISTER_TEST(test_println_generates_print);
REGISTER_TEST(test_println_string_generates_print_str);
REGISTER_TEST(test_static_var_init_generates_store);
REGISTER_TEST(test_ssa_values_created);
REGISTER_TEST(test_arithmetic_generates_add);
REGISTER_TEST(test_arithmetic_generates_sub);
REGISTER_TEST(test_comparison_generates_cmp);
REGISTER_TEST(test_logical_not_generates_not);
REGISTER_TEST(test_parseint_generates_call_atoi);
REGISTER_TEST(test_return_in_method);
REGISTER_TEST(test_method_params);
REGISTER_TEST(test_assignment);
REGISTER_TEST(test_string_var_concat_uses_str_concat);
REGISTER_TEST(test_while_cfg_pred_succ);

// --- While PHI node operand correctness ---

static void test_while_phi_body_edge_is_decrement_value() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int n = 2; "
        "while (n >= 0) { "
        "n = n - 1; } } }");

    IRFunction& f = mod.functions[0];
    int headerIdx = findBlockByPrefix(f.blocks, "while_header");
    ASSERT_TRUE(headerIdx >= 0);

    // Find the PHI node in while_header
    bool foundPhi = false;
    for (auto& instr : f.blocks[headerIdx].instrs) {
        if (instr.op == PHI) {
            foundPhi = true;

            // The PHI should have 2 operands: pre-loop value and body value
            ASSERT_EQ(instr.phiBlocks.size(), 2u);

            // Find which operand is from the body block
            int bodyOperandIdx = -1;
            for (size_t i = 0; i < instr.phiBlocks.size(); i++) {
                if (labelStartsWith(f.blocks[instr.phiBlocks[i]].label, "while_body")) {
                    bodyOperandIdx = (int)i;
                    break;
                }
            }
            ASSERT_TRUE(bodyOperandIdx >= 0);

            // The body-edge operand should be the SUB result (n - 1),
            // which is produced in the while_body block.
            // Find the SUB instruction in the body.
            int bodyIdx = findBlockByPrefix(f.blocks, "while_body");
            ASSERT_TRUE(bodyIdx >= 0);

            int subDst = -1;
            for (auto& bi : f.blocks[bodyIdx].instrs) {
                if (bi.op == SUB) subDst = bi.dst;
            }
            ASSERT_TRUE(subDst >= 0);

            // The PHI body-edge operand MUST be the SUB result.
            ASSERT_EQ(instr.operands[bodyOperandIdx], subDst);

            // The pre-loop edge operand must NOT be the same (it's the initial n=2).
            int preLoopOperandIdx = 1 - bodyOperandIdx;
            ASSERT_TRUE(instr.operands[preLoopOperandIdx] != instr.operands[bodyOperandIdx]);
        }
    }
    ASSERT_TRUE(foundPhi);
}

static void test_while_phi_multiple_vars_have_correct_body_edges() {
    IRModule mod = generateIR(
        "class C { public static void main(String[] args) { "
        "int sum = 0; "
        "int n = 3; "
        "while (n > 0) { "
        "sum = sum + n; "
        "n = n - 1; } } }");

    IRFunction& f = mod.functions[0];
    int headerIdx = findBlockByPrefix(f.blocks, "while_header");
    int bodyIdx   = findBlockByPrefix(f.blocks, "while_body");
    ASSERT_TRUE(headerIdx >= 0);
    ASSERT_TRUE(bodyIdx >= 0);

    // Collect all PHI nodes in header
    std::vector<const IRInstr*> phis;
    for (auto& instr : f.blocks[headerIdx].instrs) {
        if (instr.op == PHI) phis.push_back(&instr);
    }
    // We expect PHI nodes for 'sum' and 'n'
    ASSERT_EQ(phis.size(), 2u);

    // Collect ADD dst (sum + n) and SUB dst (n - 1) from body
    int addDst = -1, subDst = -1;
    for (auto& bi : f.blocks[bodyIdx].instrs) {
        if (bi.op == ADD) addDst = bi.dst;
        if (bi.op == SUB) subDst = bi.dst;
    }
    ASSERT_TRUE(addDst >= 0);
    ASSERT_TRUE(subDst >= 0);

    // Each body-edge operand of the PHIs should be either the ADD or SUB result.
    for (auto* phi : phis) {
        for (size_t i = 0; i < phi->phiBlocks.size(); i++) {
            if (labelStartsWith(f.blocks[phi->phiBlocks[i]].label, "while_body")) {
                ASSERT_TRUE(phi->operands[i] == addDst || phi->operands[i] == subDst);
            }
        }
    }
}

REGISTER_TEST(test_while_phi_body_edge_is_decrement_value);
REGISTER_TEST(test_while_phi_multiple_vars_have_correct_body_edges);

TEST_MAIN()
