// tests/test_codegen.cpp
#include "codegen.h"
#include "ir.h"
#include "regalloc.h"
#include "test_util.h"

DECLARE_TESTS();

// ── Helpers ──────────────────────────────────────────────────────

static IRFunction makeFunc(const std::string& name = "test", int numParams = 0) {
    IRFunction f;
    f.name = name;
    f.returnType = UNDEFINED;
    f.numParams = numParams;
    return f;
}

static int addVal(IRFunction& f, DataType type, const std::string& name) {
    SSAValue v;
    v.id = (int)f.values.size();
    v.name = name;
    v.type = type;
    v.isSpilled = false;
    f.values.push_back(v);
    return v.id;
}

static int addBlock(IRFunction& f, const std::string& label) {
    BasicBlock b;
    b.id = (int)f.blocks.size();
    b.label = label;
    f.blocks.push_back(b);
    return b.id;
}

static void addInst(IRFunction& f, int blockId, IRInstr instr) {
    f.blocks[blockId].instrs.push_back(instr);
}

static IRInstr mk(IROpcode op, int dst, std::vector<int> ops = {}, int imm = 0,
                  const std::string& label = "") {
    IRInstr i;
    i.op = op;
    i.dst = dst;
    i.operands = ops;
    i.imm = imm;
    i.label = label;
    i.phiBlocks.clear();
    i.trueBlock = -1;
    i.falseBlock = -1;
    i.targetBlock = -1;
    return i;
}

static IRInstr mkBranch(int targetBlock) {
    IRInstr i;
    i.op = BRANCH; i.dst = -1; i.operands = {};
    i.imm = 0; i.targetBlock = targetBlock;
    i.label.clear(); i.phiBlocks.clear();
    i.trueBlock = -1; i.falseBlock = -1;
    return i;
}

static IRInstr mkCBranch(int cond, int trueB, int falseB) {
    IRInstr i;
    i.op = CBRANCH; i.dst = -1;
    i.operands = {cond}; i.imm = 0;
    i.trueBlock = trueB; i.falseBlock = falseB;
    i.targetBlock = -1;
    i.label.clear(); i.phiBlocks.clear();
    return i;
}

static IRInstr mkReturn(int val) {
    IRInstr i;
    i.op = RETURN_VAL; i.dst = -1;
    i.operands = {val}; i.imm = 0;
    i.label.clear(); i.phiBlocks.clear();
    i.trueBlock = -1; i.falseBlock = -1;
    i.targetBlock = -1;
    return i;
}

static std::string generateSimple(IRFunction& f) {
    IRModule m;
    m.functions.push_back(std::move(f));
    CodeGenerator cg(m);
    return cg.generate();
}

// ── Tests ──────────────────────────────────────────────────────

static void test_emits_data_section() {
    IRFunction f = makeFunc("main");
    addBlock(f, "entry");
    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find(".section .data") != std::string::npos);
}

static void test_emits_format_strings() {
    IRFunction f = makeFunc("main");
    addBlock(f, "entry");
    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find(".Lfmt_int") != std::string::npos);
    ASSERT_TRUE(asm_.find(".Lfmt_str") != std::string::npos);
    ASSERT_TRUE(asm_.find(".Lfmt_nl") != std::string::npos);
    ASSERT_TRUE(asm_.find("\"%ld\"") != std::string::npos);
    ASSERT_TRUE(asm_.find("\"%s\"") != std::string::npos);
}

static void test_emits_str_concat() {
    IRFunction f = makeFunc("main");
    addBlock(f, "entry");
    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find("__str_concat:") != std::string::npos);
    ASSERT_TRUE(asm_.find("call strlen") != std::string::npos);
    ASSERT_TRUE(asm_.find("call malloc") != std::string::npos);
    ASSERT_TRUE(asm_.find("call strcpy") != std::string::npos);
    ASSERT_TRUE(asm_.find("call strcat") != std::string::npos);
}

static void test_emits_text_section_and_globl() {
    IRFunction f = makeFunc("main");
    addBlock(f, "entry");
    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find(".section .text") != std::string::npos);
    ASSERT_TRUE(asm_.find(".globl main") != std::string::npos);
}

static void test_string_constants_in_data() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int s = addVal(f, INT, "str");
    addInst(f, entry, mk(CONST_STR, s, {}, 0));

    IRModule m;
    m.stringConstants.push_back("hello");
    m.functions.push_back(std::move(f));
    CodeGenerator cg(m);
    std::string asm_ = cg.generate();
    ASSERT_TRUE(asm_.find(".Lstr0: .asciz \"hello\"") != std::string::npos);
}

static void test_const_int() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int c = addVal(f, INT, "const");
    addInst(f, entry, mk(CONST_INT, c, {}, 42));
    addInst(f, entry, mkReturn(c));

    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find("movq $42") != std::string::npos);
}

static void test_add_lowering() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int a = addVal(f, INT, "a");
    int b = addVal(f, INT, "b");
    int c = addVal(f, INT, "c");
    addInst(f, entry, mk(CONST_INT, a, {}, 10));
    addInst(f, entry, mk(CONST_INT, b, {}, 20));
    addInst(f, entry, mk(ADD, c, {a, b}));
    addInst(f, entry, mkReturn(c));

    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find("addq %rcx, %rax") != std::string::npos);
}

static void test_prologue_and_epilogue() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int c = addVal(f, INT, "zero");
    addInst(f, entry, mk(CONST_INT, c, {}, 0));
    addInst(f, entry, mkReturn(c));

    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find("pushq %rbp") != std::string::npos);
    ASSERT_TRUE(asm_.find("movq %rsp, %rbp") != std::string::npos);
    ASSERT_TRUE(asm_.find("popq %rbp") != std::string::npos);
    ASSERT_TRUE(asm_.find("  ret") != std::string::npos);
}

static void test_sub_and_neg() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int a = addVal(f, INT, "a");
    int b = addVal(f, INT, "b");
    int d = addVal(f, INT, "d");
    int n = addVal(f, INT, "n");
    addInst(f, entry, mk(CONST_INT, a, {}, 100));
    addInst(f, entry, mk(CONST_INT, b, {}, 30));
    addInst(f, entry, mk(SUB, d, {a, b}));
    addInst(f, entry, mk(NEG, n, {d}));

    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find("subq %rcx, %rax") != std::string::npos);
    ASSERT_TRUE(asm_.find("negq %rax") != std::string::npos);
}

static void test_cmp_lowering() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int a = addVal(f, INT, "a");
    int b = addVal(f, INT, "b");
    int lt = addVal(f, BOOLEAN, "lt");
    int gt = addVal(f, BOOLEAN, "gt");
    int eq = addVal(f, BOOLEAN, "eq");
    addInst(f, entry, mk(CONST_INT, a, {}, 5));
    addInst(f, entry, mk(CONST_INT, b, {}, 10));
    addInst(f, entry, mk(CMP_LT, lt, {a, b}));
    addInst(f, entry, mk(CMP_GT, gt, {a, b}));
    addInst(f, entry, mk(CMP_EQ, eq, {a, b}));

    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find("setl %al") != std::string::npos);
    ASSERT_TRUE(asm_.find("setg %al") != std::string::npos);
    ASSERT_TRUE(asm_.find("sete %al") != std::string::npos);
    ASSERT_TRUE(asm_.find("movzbq %al, %rax") != std::string::npos);
}

static void test_branch_and_cbranch() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int thenB = addBlock(f, "if_then");
    int elseB = addBlock(f, "if_else");
    int merge = addBlock(f, "if_merge");

    int c = addVal(f, INT, "cond");
    int x = addVal(f, INT, "x");
    int y = addVal(f, INT, "y");

    addInst(f, entry, mk(CONST_INT, c, {}, 1));
    addInst(f, entry, mkCBranch(c, thenB, elseB));

    addInst(f, thenB, mk(CONST_INT, x, {}, 42));
    addInst(f, thenB, mkBranch(merge));

    addInst(f, elseB, mk(CONST_INT, y, {}, 0));
    addInst(f, elseB, mkBranch(merge));

    addInst(f, merge, mkReturn(x));

    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find("jmp ") != std::string::npos);
    ASSERT_TRUE(asm_.find("testq %rax, %rax") != std::string::npos);
    ASSERT_TRUE(asm_.find("jne ") != std::string::npos);
}

static void test_not_and_copy() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int a = addVal(f, BOOLEAN, "a");
    int n = addVal(f, BOOLEAN, "n");
    int c = addVal(f, BOOLEAN, "c");
    addInst(f, entry, mk(CONST_BOOL, a, {}, 1));
    addInst(f, entry, mk(NOT, n, {a}));
    addInst(f, entry, mk(COPY, c, {n}));

    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find("xorq $1, %rax") != std::string::npos);
}

static void test_no_regalloc_spills() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int c = addVal(f, INT, "c");
    addInst(f, entry, mk(CONST_INT, c, {}, 42));
    addInst(f, entry, mkReturn(c));

    IRModule m;
    m.functions.push_back(std::move(f));
    CodeGenerator cg(m, true); // noRegAlloc = true
    std::string asm_ = cg.generate();
    // With no reg alloc, values go to spill slots
    // The output should contain spill slot references
    ASSERT_TRUE(asm_.find("(%rbp)") != std::string::npos);
}

static void test_print_int() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int v = addVal(f, INT, "v");
    addInst(f, entry, mk(CONST_INT, v, {}, 99));
    IRInstr pi;
    pi.op = PRINT_INT; pi.dst = -1; pi.operands = {v};
    pi.imm = 0; pi.label.clear(); pi.phiBlocks.clear();
    pi.trueBlock = -1; pi.falseBlock = -1; pi.targetBlock = -1;
    addInst(f, entry, pi);

    IRModule m;
    m.functions.push_back(std::move(f));
    CodeGenerator cg(m);
    std::string asm_ = cg.generate();
    ASSERT_TRUE(asm_.find(".Lfmt_int") != std::string::npos);
    ASSERT_TRUE(asm_.find("call printf") != std::string::npos);
}

static void test_print_newline() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    IRInstr nl;
    nl.op = PRINT_NEWLINE; nl.dst = -1; nl.operands = {};
    nl.imm = 0; nl.label.clear(); nl.phiBlocks.clear();
    nl.trueBlock = -1; nl.falseBlock = -1; nl.targetBlock = -1;
    addInst(f, entry, nl);

    IRModule m;
    m.functions.push_back(std::move(f));
    CodeGenerator cg(m);
    std::string asm_ = cg.generate();
    ASSERT_TRUE(asm_.find(".Lfmt_nl") != std::string::npos);
    ASSERT_TRUE(asm_.find("call printf") != std::string::npos);
}

static void test_array_load() {
    IRFunction f = makeFunc("main");
    int entry = addBlock(f, "entry");
    int base = addVal(f, INT, "arr");
    int idx = addVal(f, INT, "i");
    int val = addVal(f, INT, "v");
    addInst(f, entry, mk(CONST_INT, base, {}, 1000));
    addInst(f, entry, mk(CONST_INT, idx, {}, 3));
    addInst(f, entry, mk(ARRAY_LOAD, val, {base, idx}));

    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find("movq (%rax,%rcx,8), %rax") != std::string::npos);
}

static void test_function_label() {
    IRFunction f = makeFunc("myfunc");
    int entry = addBlock(f, "entry");
    int c = addVal(f, INT, "c");
    addInst(f, entry, mk(CONST_INT, c, {}, 1));
    addInst(f, entry, mkReturn(c));

    std::string asm_ = generateSimple(f);
    ASSERT_TRUE(asm_.find("myfunc:") != std::string::npos);
}

REGISTER_TEST(test_emits_data_section);
REGISTER_TEST(test_emits_format_strings);
REGISTER_TEST(test_emits_str_concat);
REGISTER_TEST(test_emits_text_section_and_globl);
REGISTER_TEST(test_string_constants_in_data);
REGISTER_TEST(test_const_int);
REGISTER_TEST(test_add_lowering);
REGISTER_TEST(test_prologue_and_epilogue);
REGISTER_TEST(test_sub_and_neg);
REGISTER_TEST(test_cmp_lowering);
REGISTER_TEST(test_branch_and_cbranch);
REGISTER_TEST(test_not_and_copy);
REGISTER_TEST(test_no_regalloc_spills);
REGISTER_TEST(test_print_int);
REGISTER_TEST(test_print_newline);
REGISTER_TEST(test_array_load);
REGISTER_TEST(test_function_label);

TEST_MAIN()
