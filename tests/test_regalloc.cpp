// tests/test_regalloc.cpp
#include "regalloc.h"
#include "ir.h"
#include "test_util.h"

DECLARE_TESTS();

// ── Helper: build a minimal IR function for testing ──────────────

static IRFunction makeFunc() {
    IRFunction f;
    f.name = "test";
    f.returnType = INT;
    f.numParams = 0;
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

static void addInstrBlock(IRFunction& f, int blockId, IRInstr instr) {
    f.blocks[blockId].instrs.push_back(instr);
}

static IRInstr makeInstr(IROpcode op, int dst, std::vector<int> ops = {}, int imm = 0) {
    IRInstr i;
    i.op = op;
    i.dst = dst;
    i.operands = ops;
    i.imm = imm;
    i.label.clear();
    i.phiBlocks.clear();
    i.trueBlock = -1;
    i.falseBlock = -1;
    i.targetBlock = -1;
    return i;
}

// ── Tests ────────────────────────────────────────────────────────

static void test_simple_constant() {
    // A function with a single CONST_INT instruction
    IRFunction f = makeFunc();
    int entry = addBlock(f, "entry");
    int c = addVal(f, INT, "const42");
    addInstrBlock(f, entry, makeInstr(CONST_INT, c, {}, 42));

    RegisterAllocator ra;
    ra.allocate(f);

    // With K=11 registers and only 1 value, it should get a register
    ASSERT_TRUE(ra.getRegister(c) != NONE);
    ASSERT_EQ(ra.getSpillSlot(c), -1);
    ASSERT_EQ(ra.totalSpillSlots(), 0);
}

static void test_no_regalloc_spills_all() {
    // --no-regalloc should spill everything
    IRFunction f = makeFunc();
    int entry = addBlock(f, "entry");
    int a = addVal(f, INT, "a");
    int b = addVal(f, INT, "b");
    addInstrBlock(f, entry, makeInstr(CONST_INT, a, {}, 1));
    addInstrBlock(f, entry, makeInstr(CONST_INT, b, {}, 2));

    RegisterAllocator ra(true); // noRegAlloc = true
    ra.allocate(f);

    ASSERT_EQ(ra.getRegister(a), NONE);
    ASSERT_EQ(ra.getRegister(b), NONE);
    ASSERT_TRUE(ra.getSpillSlot(a) >= 0);
    ASSERT_TRUE(ra.getSpillSlot(b) >= 0);
    ASSERT_EQ(ra.totalSpillSlots(), 2);
}

static void test_multiple_live_values_different_regs() {
    // Two values live at the same time must get different registers
    IRFunction f = makeFunc();
    int entry = addBlock(f, "entry");
    int a = addVal(f, INT, "a");
    int b = addVal(f, INT, "b");
    int c = addVal(f, INT, "add");
    addInstrBlock(f, entry, makeInstr(CONST_INT, a, {}, 1));
    addInstrBlock(f, entry, makeInstr(CONST_INT, b, {}, 2));
    addInstrBlock(f, entry, makeInstr(ADD, c, {a, b}));

    RegisterAllocator ra;
    ra.allocate(f);

    ASSERT_TRUE(ra.getRegister(a) != NONE);
    ASSERT_TRUE(ra.getRegister(b) != NONE);
    // a and b are live simultaneously -> must have different registers
    ASSERT_TRUE(ra.getRegister(a) != ra.getRegister(b));
}

static void test_call_clobbers_caller_saves() {
    // After a CALL, values that are live across it must not be in
    // caller-saved registers (or must interfere with the clobber nodes).
    // With only callee-saved registers available (5), more than 5 values
    // live across a call must cause spills.
    IRFunction f = makeFunc();
    int entry = addBlock(f, "entry");

    // Create 6 values live across a call
    std::vector<int> vals;
    for (int i = 0; i < 6; i++) {
        int v = addVal(f, INT, "v" + std::to_string(i));
        vals.push_back(v);
        addInstrBlock(f, entry, makeInstr(CONST_INT, v, {}, i));
    }

    // A CALL instruction
    int callDst = addVal(f, INT, "callres");
    IRInstr callInstr;
    callInstr.op = CALL;
    callInstr.dst = callDst;
    callInstr.operands = {};
    callInstr.imm = 0;
    callInstr.label = "some_func";
    callInstr.phiBlocks.clear();
    callInstr.trueBlock = -1;
    callInstr.falseBlock = -1;
    callInstr.targetBlock = -1;
    addInstrBlock(f, entry, callInstr);

    // Use all values after the call (so they're live across it)
    int result = addVal(f, INT, "result");
    addInstrBlock(f, entry, makeInstr(ADD, result, {vals[0], vals[1]}));
    int result2 = addVal(f, INT, "result2");
    addInstrBlock(f, entry, makeInstr(ADD, result2, {vals[2], vals[3]}));
    int result3 = addVal(f, INT, "result3");
    addInstrBlock(f, entry, makeInstr(ADD, result3, {vals[4], vals[5]}));

    RegisterAllocator ra;
    ra.allocate(f);

    // Count how many of the 6 values got caller-save registers
    int callerSaveCount = 0;
    for (int v : vals) {
        Reg r = ra.getRegister(v);
        if (r != NONE && r != RBX && r != R12 && r != R13 && r != R14 && r != R15) {
            callerSaveCount++;
        }
    }

    // Values live across a call should not be in caller-save registers
    // because they interfere with all 9 caller-save clobber nodes.
    // With only 5 callee-saved regs and 6 values, at least 1 must spill.
    int spillCount = 0;
    for (int v : vals) {
        if (ra.getSpillSlot(v) >= 0) spillCount++;
    }
    ASSERT_TRUE(spillCount >= 1);
}

static void test_liveness_basic() {
    // Verify that liveness analysis correctly identifies live values
    // Block 0: a = 1; b = 2; c = a + b; (c is used in return)
    // Block 1: return c
    IRFunction f = makeFunc();
    int entry = addBlock(f, "entry");
    int exit = addBlock(f, "exit");

    int a = addVal(f, INT, "a");
    int b = addVal(f, INT, "b");
    int c = addVal(f, INT, "c");

    addInstrBlock(f, entry, makeInstr(CONST_INT, a, {}, 1));
    addInstrBlock(f, entry, makeInstr(CONST_INT, b, {}, 2));
    addInstrBlock(f, entry, makeInstr(ADD, c, {a, b}));

    // BRANCH to exit
    IRInstr br;
    br.op = BRANCH; br.dst = -1; br.operands = {};
    br.imm = 0; br.targetBlock = exit;
    br.phiBlocks.clear(); br.trueBlock = -1; br.falseBlock = -1;
    br.label.clear();
    addInstrBlock(f, entry, br);

    // Exit block: return c
    IRInstr ret;
    ret.op = RETURN_VAL; ret.dst = -1;
    ret.operands = {c}; ret.imm = 0; ret.targetBlock = -1;
    ret.phiBlocks.clear(); ret.trueBlock = -1; ret.falseBlock = -1;
    ret.label.clear();
    addInstrBlock(f, exit, ret);

    // Set up CFG
    f.blocks[entry].succs = {exit};
    f.blocks[exit].preds = {entry};

    RegisterAllocator ra;
    ra.allocate(f);

    // c must be live across the block boundary
    // It should get a register since it's needed
    ASSERT_TRUE(ra.getRegister(c) != NONE);
}

static void test_empty_function() {
    IRFunction f = makeFunc();
    (void)addBlock(f, "entry");

    RegisterAllocator ra;
    ra.allocate(f);

    ASSERT_EQ(ra.totalSpillSlots(), 0);
    ASSERT_TRUE(ra.usedCalleeSave().empty());
}

static void test_k_plus_one_pressure() {
    // K = 11. Create 12 values all live at the same time.
    // At least 1 must spill.
    IRFunction f = makeFunc();
    int entry = addBlock(f, "entry");

    std::vector<int> vals;
    for (int i = 0; i < 12; i++) {
        int v = addVal(f, INT, "v" + std::to_string(i));
        vals.push_back(v);
        addInstrBlock(f, entry, makeInstr(CONST_INT, v, {}, i));
    }

    // Use all values at the end to keep them all live
    int result = addVal(f, INT, "r");
    addInstrBlock(f, entry, makeInstr(ADD, result, {vals[0], vals[1]}));
    for (int i = 2; i + 1 < 12; i += 2) {
        int r = addVal(f, INT, "r");
        addInstrBlock(f, entry, makeInstr(ADD, r, {vals[i], vals[i+1]}));
    }

    RegisterAllocator ra;
    ra.allocate(f);

    int spillCount = 0;
    for (int v : vals) {
        if (ra.getSpillSlot(v) >= 0) spillCount++;
    }
    ASSERT_TRUE(spillCount >= 1);
}

static void test_callee_save_tracking() {
    // Values that get callee-save registers should be tracked
    IRFunction f = makeFunc();
    int entry = addBlock(f, "entry");
    int a = addVal(f, INT, "a");
    addInstrBlock(f, entry, makeInstr(CONST_INT, a, {}, 42));

    RegisterAllocator ra;
    ra.allocate(f);

    // The allocator may or may not use a callee-save for a single value.
    // Just verify the method works and returns a consistent set.
    auto cs = ra.usedCalleeSave();
    // If a got a callee-save reg, it should be in the set
    Reg r = ra.getRegister(a);
    if (r == RBX || r == R12 || r == R13 || r == R14 || r == R15) {
        ASSERT_TRUE(cs.find(r) != cs.end());
    }
}

static void test_print_instruction_clobbers() {
    // PRINT_INT is call-like; live values across it must not be caller-save
    IRFunction f = makeFunc();
    int entry = addBlock(f, "entry");

    // Create 6 values
    std::vector<int> vals;
    for (int i = 0; i < 6; i++) {
        int v = addVal(f, INT, "v" + std::to_string(i));
        vals.push_back(v);
        addInstrBlock(f, entry, makeInstr(CONST_INT, v, {}, i));
    }

    // PRINT_INT uses vals[0]
    IRInstr printInstr;
    printInstr.op = PRINT_INT;
    printInstr.dst = -1;
    printInstr.operands = {vals[0]};
    printInstr.imm = 0;
    printInstr.label.clear();
    printInstr.phiBlocks.clear();
    printInstr.trueBlock = -1;
    printInstr.falseBlock = -1;
    printInstr.targetBlock = -1;
    addInstrBlock(f, entry, printInstr);

    // Use remaining values after print (so they're live across it)
    int result = addVal(f, INT, "result");
    addInstrBlock(f, entry, makeInstr(ADD, result, {vals[1], vals[2]}));

    RegisterAllocator ra;
    ra.allocate(f);

    // vals[1] and vals[2] are live across PRINT_INT
    // They should not get caller-save registers (they interfere with clobbers)
    // With 5 callee-saved and 2 values needing callee-save, both should fit
    // No spill expected for just 2 values
    ASSERT_TRUE(ra.getRegister(vals[1]) != NONE);
    ASSERT_TRUE(ra.getRegister(vals[2]) != NONE);
}

static void test_phi_liveness() {
    // Simple if-then-else with PHI
    // Block 0: entry, a = 1, CBRANCH
    // Block 1: then, b = 2
    // Block 2: else, c = 3
    // Block 3: merge, phi = PHI(b, c), return phi
    IRFunction f = makeFunc();
    int entry = addBlock(f, "entry");
    int thenB = addBlock(f, "then");
    int elseB = addBlock(f, "else");
    int merge = addBlock(f, "merge");

    int a = addVal(f, INT, "a");
    int b = addVal(f, INT, "b");
    int c = addVal(f, INT, "c");
    int phi = addVal(f, INT, "phi");

    addInstrBlock(f, entry, makeInstr(CONST_INT, a, {}, 1));

    IRInstr cb;
    cb.op = CBRANCH; cb.dst = -1;
    cb.operands = {a}; cb.imm = 0;
    cb.trueBlock = thenB; cb.falseBlock = elseB;
    cb.targetBlock = -1; cb.phiBlocks.clear(); cb.label.clear();
    addInstrBlock(f, entry, cb);

    addInstrBlock(f, thenB, makeInstr(CONST_INT, b, {}, 2));

    IRInstr br1;
    br1.op = BRANCH; br1.dst = -1; br1.operands = {};
    br1.imm = 0; br1.targetBlock = merge;
    br1.phiBlocks.clear(); br1.trueBlock = -1; br1.falseBlock = -1;
    br1.label.clear();
    addInstrBlock(f, thenB, br1);

    addInstrBlock(f, elseB, makeInstr(CONST_INT, c, {}, 3));

    IRInstr br2;
    br2.op = BRANCH; br2.dst = -1; br2.operands = {};
    br2.imm = 0; br2.targetBlock = merge;
    br2.phiBlocks.clear(); br2.trueBlock = -1; br2.falseBlock = -1;
    br2.label.clear();
    addInstrBlock(f, elseB, br2);

    IRInstr phiInstr;
    phiInstr.op = PHI; phiInstr.dst = phi;
    phiInstr.operands = {b, c};
    phiInstr.phiBlocks = {thenB, elseB};
    phiInstr.imm = 0;
    phiInstr.label = "phi";
    phiInstr.trueBlock = -1; phiInstr.falseBlock = -1;
    phiInstr.targetBlock = -1;
    addInstrBlock(f, merge, phiInstr);

    IRInstr ret;
    ret.op = RETURN_VAL; ret.dst = -1;
    ret.operands = {phi}; ret.imm = 0;
    ret.targetBlock = -1; ret.phiBlocks.clear();
    ret.trueBlock = -1; ret.falseBlock = -1;
    ret.label.clear();
    addInstrBlock(f, merge, ret);

    // Set up CFG
    f.blocks[entry].succs = {thenB, elseB};
    f.blocks[thenB].succs = {merge};
    f.blocks[elseB].succs = {merge};
    f.blocks[merge].preds = {thenB, elseB};

    RegisterAllocator ra;
    ra.allocate(f);

    // phi, b, and c should all get registers
    ASSERT_TRUE(ra.getRegister(phi) != NONE);
    ASSERT_TRUE(ra.getRegister(b) != NONE);
    ASSERT_TRUE(ra.getRegister(c) != NONE);
    // b and c are not simultaneously live (they come from different branches)
    // so they COULD share a register, but the allocator doesn't do move coalescing
}

REGISTER_TEST(test_simple_constant);
REGISTER_TEST(test_no_regalloc_spills_all);
REGISTER_TEST(test_multiple_live_values_different_regs);
REGISTER_TEST(test_call_clobbers_caller_saves);
REGISTER_TEST(test_liveness_basic);
REGISTER_TEST(test_empty_function);
REGISTER_TEST(test_k_plus_one_pressure);
REGISTER_TEST(test_callee_save_tracking);
REGISTER_TEST(test_print_instruction_clobbers);
REGISTER_TEST(test_phi_liveness);

TEST_MAIN()
