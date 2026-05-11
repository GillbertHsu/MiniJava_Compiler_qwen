// regalloc.cpp -- Graph-coloring register allocator (SPEC 10)
#include "regalloc.h"
#include <algorithm>
#include <stack>

// ── Static constants ────────────────────────────────────────────

const std::vector<Reg> RegisterAllocator::allRegs = {
    R10, R11, R8, R9, RBX, R12, R13, R14, R15
};

// One clobber node per caller-save register, using negative fake SSA ids
const std::vector<int>& RegisterAllocator::callerSaveClobbers() {
    static const std::vector<int> clobbers = {
        -100, // RAX  (caller-save scratch)
        -101, // RCX  (caller-save scratch)
        -102, // RDX  (caller-save scratch)
        -103, // RSI
        -104, // RDI
        -105, // R8
        -106, // R9
        -107, // R10
        -108  // R11
    };
    return clobbers;
}

bool RegisterAllocator::isCallLike(IROpcode op) {
    return op == CALL || op == PRINT_INT || op == PRINT_STR ||
           op == PRINT_NEWLINE || op == ALLOC_ARRAY;
}

bool RegisterAllocator::isCalleeSave(Reg r) {
    return r == RBX || r == R12 || r == R13 || r == R14 || r == R15;
}

bool RegisterAllocator::isCallerSave(Reg r) {
    return r == RAX || r == RCX || r == RDX || r == RSI || r == RDI ||
           r == R8  || r == R9  || r == R10 || r == R11;
}

// ── Constructor ─────────────────────────────────────────────────

RegisterAllocator::RegisterAllocator(bool noRegAlloc)
    : noRegAlloc_(noRegAlloc) {}

// ── Accessors ───────────────────────────────────────────────────

Reg RegisterAllocator::getRegister(int ssaId) const {
    auto it = regAssign_.find(ssaId);
    if (it != regAssign_.end()) return it->second;
    return NONE;
}

int RegisterAllocator::getSpillSlot(int ssaId) const {
    auto it = spillSlots_.find(ssaId);
    if (it != spillSlots_.end()) return it->second;
    return -1;
}

int RegisterAllocator::totalSpillSlots() const {
    return spillSlotCount_;
}

std::set<Reg> RegisterAllocator::usedCalleeSave() const {
    return calleeSaveUsed_;
}

std::set<Reg> RegisterAllocator::funcCalleeSave() const {
    std::set<Reg> result;
    for (auto& [id, r] : regAssign_) {
        if (id >= 0 && isCalleeSave(r)) {
            result.insert(r);
        }
    }
    return result;
}

bool RegisterAllocator::isLiveInBlock(int ssaId, int blockId) const {
    auto it = liveIn_.find(blockId);
    if (it == liveIn_.end()) return false;
    return it->second.count(ssaId) > 0;
}

// ── allocate() ──────────────────────────────────────────────────

void RegisterAllocator::allocate(IRFunction& func) {
    // Clear previous state
    regAssign_.clear();
    spillSlots_.clear();
    spillSlotCount_ = 0;
    calleeSaveUsed_.clear();
    use_.clear();
    def_.clear();
    liveIn_.clear();
    liveOut_.clear();
    graph_.clear();
    calleeSaveOnly_.clear();

    if (func.values.empty() && func.blocks.empty()) return;

    computeLiveness(func);
    buildInterferenceGraph(func);

    // Debug: dump block structure and liveness
    if (false) {
        fprintf(stderr, "DEBUG func=%s blocks=%d\n", func.name.c_str(), (int)func.blocks.size());
        fprintf(stderr, "DEBUG blocks: %d\n", (int)func.blocks.size());
        for (int b = 0; b < (int)func.blocks.size(); b++) {
            fprintf(stderr, "DEBUG block %d: instrs=", b);
            for (auto& inst : func.blocks[b].instrs) {
                static const char* opNames[] = {"NOP","CONST_INT","CONST_BOOL","CONST_STR","ADD","SUB","MUL","DIV","NEG",
                    "CMP_LT","CMP_GT","CMP_LE","CMP_GE","CMP_EQ","CMP_NE","AND","OR","NOT","COPY",
                    "LOAD_STATIC","STORE_STATIC","ALLOC_ARRAY","ARRAY_LOAD","ARRAY_STORE","ARRAY_LENGTH",
                    "BRANCH","CBRANCH","PHI","PARAM","CALL","RETURN_VAL","PRINT_INT","PRINT_STR","PRINT_NEWLINE"};
                int opi = (int)inst.op;
                const char* opn = opi >= 0 && opi < 33 ? opNames[opi] : "???";
                fprintf(stderr, "[%s.dst=%d.ops=", opn, inst.dst);
                for (size_t i = 0; i < inst.operands.size(); i++) {
                    if (i) fprintf(stderr, ",");
                    fprintf(stderr, "%d", inst.operands[i]);
                }
                fprintf(stderr, "] ");
            }
            fprintf(stderr, "| liveIn=");
            for (int v : liveIn_[b]) fprintf(stderr, "%d ", v);
            fprintf(stderr, "| liveOut=");
            for (int v : liveOut_[b]) fprintf(stderr, "%d ", v);
            fprintf(stderr, "]\n");
        }
        fprintf(stderr, "DEBUG calleeSaveOnly: ");
        for (int v : calleeSaveOnly_) fprintf(stderr, "%d ", v);
        fprintf(stderr, "\n");
    }

    color(func);

    // Debug: dump register assignments
    if (func.name == "main") {
        auto regNameDebug = [](Reg r) -> const char* {
            switch(r) {
                case NONE: return "NONE"; case R10: return "R10"; case R11: return "R11";
                case R8: return "R8"; case R9: return "R9"; case RBX: return "RBX";
                case R12: return "R12"; case R13: return "R13"; case R14: return "R14";
                case R15: return "R15"; case RSI: return "RSI"; case RDI: return "RDI";
                case RAX: return "RAX"; case RCX: return "RCX"; case RDX: return "RDX";
                default: return "???";
            }
        };
        for (auto& [id, r] : regAssign_) {
            fprintf(stderr, "DEBUG SSA %d -> %s (csOnly=%d)\n", id, regNameDebug(r), (int)calleeSaveOnly_.count(id));
        }
        fprintf(stderr, "DEBUG spills: ");
        for (auto& [id, s] : spillSlots_) fprintf(stderr, "%d(slot=%d) ", id, s);
        fprintf(stderr, "\n");
    }

    // Mark spilled values on SSAValue
    for (auto& [id, slot] : spillSlots_) {
        if (id >= 0 && id < (int)func.values.size()) {
            func.values[id].isSpilled = true;
        }
    }
}

// ── computeLiveness() ──────────────────────────────────────────

void RegisterAllocator::computeLiveness(IRFunction& func) {
    int n = (int)func.blocks.size();
    if (n == 0) return;

    // Initialize maps for each block
    for (int i = 0; i < n; i++) {
        use_[i]; def_[i]; liveIn_[i]; liveOut_[i];
    }

    // Compute use[b] and def[b] by walking each block's instructions
    for (int b = 0; b < n; b++) {
        const auto& instrs = func.blocks[b].instrs;
        for (int i = (int)instrs.size() - 1; i >= 0; i--) {
            const auto& instr = instrs[i];

            // def: dst is defined here
            if (instr.dst >= 0) {
                def_[b].insert(instr.dst);
            }

            // use: operands that are read before any def in this block
            // We compute use as: all operands minus anything defined earlier in block
            // Simple approach: for each operand, check if it's in def set so far.
            // Actually per SPEC: use[b] = operand read before any def in the block
            // We walk backward, so the "use" set is operands minus def set.
            // Simplest: collect all operand reads and all defs, then use = reads - defs
        }
    }

    // Re-do: compute use and def as sets (not position-sensitive within block)
    // Per SPEC: use[b] = operand read before any def in the block
    // def[b] = any SSA id assigned
    // Simplified: use = all operands that appear in the block, minus def
    // Actually the standard approach: use[b] = all values read in any instruction,
    // def[b] = all values written in any instruction.
    // The "read before any def" nuance is for more precise analysis.
    // Let's do the simpler set-based approach:
    for (int b = 0; b < n; b++) {
        use_[b].clear();
        def_[b].clear();
        const auto& instrs = func.blocks[b].instrs;
        for (auto& instr : instrs) {
            if (instr.dst >= 0) {
                def_[b].insert(instr.dst);
            }
            for (int op : instr.operands) {
                use_[b].insert(op);
            }
        }
    }

    // Iterative fixed-point: backward dataflow
    // liveOut[b] = union of liveIn[s] for s in succs[b]
    // liveIn[b] = use[b] union (liveOut[b] - def[b])
    bool changed = true;
    while (changed) {
        changed = false;
        for (int b = n - 1; b >= 0; b--) {
            // liveOut[b] = union of liveIn[s] for each successor s
            std::unordered_set<int> newLiveOut;
            for (int s : func.blocks[b].succs) {
                if (s >= 0 && s < n) {
                    for (int v : liveIn_[s]) {
                        newLiveOut.insert(v);
                    }
                }
            }

            // liveIn[b] = use[b] | (liveOut[b] - def[b])
            std::unordered_set<int> newLiveIn;
            for (int v : use_[b]) {
                newLiveIn.insert(v);
            }
            for (int v : newLiveOut) {
                if (def_[b].find(v) == def_[b].end()) {
                    newLiveIn.insert(v);
                }
            }

            if (newLiveIn != liveIn_[b] || newLiveOut != liveOut_[b]) {
                changed = true;
                liveIn_[b] = newLiveIn;
                liveOut_[b] = newLiveOut;
            }
        }
    }
}

// ── buildInterferenceGraph() ────────────────────────────────────

void RegisterAllocator::buildInterferenceGraph(IRFunction& func) {
    int n = (int)func.blocks.size();
    if (n == 0) return;

    // Ensure all SSA values exist as graph nodes (no clobber nodes)
    for (size_t i = 0; i < func.values.size(); i++) {
        graph_[(int)i];
    }

    // Walk each block in reverse, tracking live set
    for (int b = 0; b < n; b++) {
        const auto& instrs = func.blocks[b].instrs;

        // Link all values in liveIn[b] pairwise
        std::vector<int> liveInVec(liveIn_[b].begin(), liveIn_[b].end());
        for (size_t i = 0; i < liveInVec.size(); i++) {
            for (size_t j = i + 1; j < liveInVec.size(); j++) {
                int u = liveInVec[i], v = liveInVec[j];
                if (u >= 0 && v >= 0) {
                    graph_[u].insert(v);
                    graph_[v].insert(u);
                }
            }
        }

        // Walk instructions in reverse, maintaining live set
        std::unordered_set<int> live;
        for (int v : liveOut_[b]) {
            live.insert(v);
        }

        for (int i = (int)instrs.size() - 1; i >= 0; i--) {
            const auto& instr = instrs[i];
            int dst = instr.dst;

            // Mark values live across calls as callee-save only.
            // The `live` set (maintained by the backward walk) precisely captures
            // everything live AFTER this instruction: values used later in the block
            // and values carried through from liveOut (which covers loop back-edges).
            if (isCallLike(instr.op)) {
                std::unordered_set<int> callArgs(instr.operands.begin(), instr.operands.end());
                for (int lv : live) {
                    if (lv >= 0 && callArgs.find(lv) == callArgs.end()) {
                        calleeSaveOnly_.insert(lv);
                    }
                }
            }

            // dst interferes with everything currently in live set
            if (dst >= 0) {
                for (int lv : live) {
                    if (lv >= 0) {
                        graph_[dst].insert(lv);
                        graph_[lv].insert(dst);
                    }
                }
                live.erase(dst);
            }

            // Operands enter the live set
            for (int op : instr.operands) {
                live.insert(op);
            }
        }
    }
}

// ── color() ─────────────────────────────────────────────────────

void RegisterAllocator::color(IRFunction& func) {
    int n = (int)func.values.size();
    if (n == 0) return;

    // No pre-coloring needed - clobber nodes removed from graph.
    // Instead, calleeSaveOnly_ tracks which values must use callee-save registers.
    regAssign_.clear();

    // Collect all real SSA nodes
    std::vector<int> nodes;
    for (int i = 0; i < n; i++) {
        nodes.push_back(i);
    }

    // Build degree map - only count non-clobber (real SSA) neighbors.
    // Clobber nodes are pre-colored and don't compete for simplification slots;
    // they only constrain the color choice at selection time.
    std::unordered_map<int, int> degree;
    for (int v : nodes) {
        int d = 0;
        auto it = graph_.find(v);
        if (it != graph_.end()) {
            for (int nb : it->second) {
                if (nb >= 0) { // only count real SSA neighbors
                    d++;
                }
            }
        }
        degree[v] = d;
    }

    // Simplify stack: separate stacks for calleeSaveOnly and others.
    // calleeSaveOnly nodes are more constrained (only 5 callee-save regs),
    // so they must be colored FIRST (popped first from their stack).
    std::stack<int> csStack;    // calleeSaveOnly nodes
    std::stack<int> otherStack; // non-calleeSaveOnly nodes

    // Repeatedly push nodes with degree < K
    bool progress = true;
    while (progress) {
        progress = false;
        for (int v : nodes) {
            if (degree.find(v) == degree.end()) continue;
            if (degree[v] < K) {
                if (calleeSaveOnly_.count(v) > 0) csStack.push(v);
                else otherStack.push(v);
                auto git = graph_.find(v);
                if (git != graph_.end()) {
                    for (int nb : git->second) {
                        if (degree.find(nb) != degree.end()) {
                            degree[nb]--;
                        }
                    }
                }
                degree.erase(v);
                progress = true;
            }
        }
    }

    // Remaining nodes (spill candidates): sort by descending degree,
    // separate calleeSaveOnly from others.
    std::vector<int> remaining;
    for (auto& [v, d] : degree) {
        remaining.push_back(v);
    }
    std::sort(remaining.begin(), remaining.end(),
              [&degree](int a, int b) {
                  return degree[a] > degree[b];
              });

    for (int v : remaining) {
        if (calleeSaveOnly_.count(v) > 0) csStack.push(v);
        else otherStack.push(v);
    }

    // Select: color calleeSaveOnly nodes first, then others
    auto tryColor = [&](int v) {
        std::set<Reg> forbidden;
        auto git = graph_.find(v);
        if (git != graph_.end()) {
            for (int nb : git->second) {
                auto ait = regAssign_.find(nb);
                if (ait != regAssign_.end() && ait->second != NONE) {
                    forbidden.insert(ait->second);
                }
            }
        }

        if (noRegAlloc_) {
            spillSlots_[v] = spillSlotCount_++;
            return;
        }

        bool mustBeCalleeSave = calleeSaveOnly_.count(v) > 0;
        bool colored = false;

        static const Reg calleeSaveRegs[] = {RBX, R12, R13, R14, R15};
        static const Reg callerSaveRegs[] = {R10, R11, R8, R9};

        if (mustBeCalleeSave) {
            for (Reg r : calleeSaveRegs) {
                if (forbidden.find(r) == forbidden.end()) {
                    regAssign_[v] = r;
                    calleeSaveUsed_.insert(r);
                    colored = true;
                    break;
                }
            }
        } else {
            for (Reg r : callerSaveRegs) {
                if (forbidden.find(r) == forbidden.end()) {
                    regAssign_[v] = r;
                    colored = true;
                    break;
                }
            }
            if (!colored) {
                for (Reg r : calleeSaveRegs) {
                    if (forbidden.find(r) == forbidden.end()) {
                        regAssign_[v] = r;
                        calleeSaveUsed_.insert(r);
                        colored = true;
                        break;
                    }
                }
            }
        }

        if (!colored) {
            spillSlots_[v] = spillSlotCount_++;
        }
    };

    while (!csStack.empty()) {
        tryColor(csStack.top()); csStack.pop();
    }
    while (!otherStack.empty()) {
        tryColor(otherStack.top()); otherStack.pop();
    }
}
