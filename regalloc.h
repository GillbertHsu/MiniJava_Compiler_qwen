// regalloc.h -- Graph-coloring register allocator (SPEC 10)
#pragma once
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ir.h"

enum Reg {
    NONE = -1,
    R10, R11, R8, R9, RBX, R12, R13, R14, R15, RSI, RDI,
    RAX, RCX, RDX, RSP, RBP,
};

class RegisterAllocator {
public:
    explicit RegisterAllocator(bool noRegAlloc = false);
    void allocate(IRFunction& func);

    Reg getRegister(int ssaId) const;
    int getSpillSlot(int ssaId) const;
    int totalSpillSlots() const;
    std::set<Reg> usedCalleeSave() const;
    std::set<Reg> funcCalleeSave() const;
    bool isLiveInBlock(int ssaId, int blockId) const;

private:
    bool noRegAlloc_;
    std::unordered_map<int, Reg> regAssign_;
    std::unordered_map<int, int> spillSlots_;
    int spillSlotCount_ = 0;
    std::set<Reg> calleeSaveUsed_;
    static constexpr int K = 9;
    static const std::vector<Reg> allRegs;

    // Liveness
    std::unordered_map<int, std::unordered_set<int>> use_;
    std::unordered_map<int, std::unordered_set<int>> def_;
    std::unordered_map<int, std::unordered_set<int>> liveIn_;
    std::unordered_map<int, std::unordered_set<int>> liveOut_;
    void computeLiveness(IRFunction& func);

    // Interference graph (only real SSA nodes, no clobber nodes)
    std::unordered_map<int, std::set<int>> graph_;
    // SSA values that must use callee-save registers (live across a call)
    std::unordered_set<int> calleeSaveOnly_;
    void buildInterferenceGraph(IRFunction& func);

    // Coloring
    void color(IRFunction& func);

    // Helpers
    static bool isCallLike(IROpcode op);
    static const std::vector<int>& callerSaveClobbers();
    static bool isCalleeSave(Reg r);
    static bool isCallerSave(Reg r);
};
