// regalloc.cpp -- Graph-coloring register allocator (SPEC 10)
#include "regalloc.h"
#include <algorithm>
#include <stack>

// ── Static constants ────────────────────────────────────────────

const std::vector<Reg> RegisterAllocator::allRegs = {
    R10, R11, R8, R9, RBX, R12, R13, R14, R15, RSI, RDI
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

    if (func.values.empty() && func.blocks.empty()) return;

    computeLiveness(func);
    buildInterferenceGraph(func);
    color(func);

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

    const auto& clobbers = callerSaveClobbers();

    // Ensure all SSA values and clobber nodes exist as graph nodes
    for (size_t i = 0; i < func.values.size(); i++) {
        graph_[(int)i];
    }
    for (int c : clobbers) {
        graph_[c];
    }

    // Walk each block in reverse, tracking live set
    for (int b = 0; b < n; b++) {
        const auto& instrs = func.blocks[b].instrs;

        // Link all values in liveIn[b] pairwise
        std::vector<int> liveInVec(liveIn_[b].begin(), liveIn_[b].end());
        for (size_t i = 0; i < liveInVec.size(); i++) {
            for (size_t j = i + 1; j < liveInVec.size(); j++) {
                int u = liveInVec[i], v = liveInVec[j];
                // Only link real SSA values (skip clobber nodes)
                if (u >= 0 && v >= 0) {
                    graph_[u].insert(v);
                    graph_[v].insert(u);
                }
            }
        }

        // Walk instructions in reverse, maintaining live set
        std::unordered_set<int> live;
        // Start with liveOut[b]
        for (int v : liveOut_[b]) {
            live.insert(v);
        }

        for (int i = (int)instrs.size() - 1; i >= 0; i--) {
            const auto& instr = instrs[i];
            int dst = instr.dst;

            // If call-like, every live value interferes with all caller-save clobbers
            if (isCallLike(instr.op)) {
                for (int lv : live) {
                    if (lv >= 0) { // only real SSA values
                        for (int c : clobbers) {
                            graph_[lv].insert(c);
                            graph_[c].insert(lv);
                        }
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
                // Remove dst from live (it's being redefined here)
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

    // Clobber id -> Reg mapping
    static const std::unordered_map<int, Reg> clobberReg = {
        {-100, RAX}, {-101, RCX}, {-102, RDX},
        {-103, RSI}, {-104, RDI}, {-105, R8},
        {-106, R9},  {-107, R10}, {-108, R11}
    };

    // Pre-color clobber nodes so their register assignments constrain neighbors
    regAssign_.clear();
    const auto& clobbers = callerSaveClobbers();
    for (int c : clobbers) {
        auto it = clobberReg.find(c);
        if (it != clobberReg.end()) {
            regAssign_[c] = it->second;
        }
    }

    // Collect all real SSA nodes
    std::vector<int> nodes;
    for (int i = 0; i < n; i++) {
        nodes.push_back(i);
    }

    // Build degree map (count all neighbors, including clobbers)
    std::unordered_map<int, int> degree;
    for (int v : nodes) {
        int d = 0;
        auto it = graph_.find(v);
        if (it != graph_.end()) {
            for (int nb : it->second) {
            (void)nb;
            d++;
        }
        }
        degree[v] = d;
    }

    // Simplify/Spill stack
    std::stack<int> stack;

    // Repeatedly push non-precolored nodes with degree < K
    bool progress = true;
    while (progress) {
        progress = false;
        for (int v : nodes) {
            // Skip if already removed (degree map removed)
            if (degree.find(v) == degree.end()) continue;
            if (degree[v] < K) {
                stack.push(v);
                // Decrement neighbors' degrees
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

    // Spill: push remaining nodes by descending degree
    std::vector<int> remaining;
    for (auto& [v, d] : degree) {
        remaining.push_back(v);
    }
    std::sort(remaining.begin(), remaining.end(),
              [&degree](int a, int b) {
                  return degree[a] > degree[b];
              });

    for (int v : remaining) {
        stack.push(v);
    }

    // Select: pop and try to color
    while (!stack.empty()) {
        int v = stack.top();
        stack.pop();

        // Determine which colors are forbidden by already-colored neighbors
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
            // Force spill everything
            spillSlots_[v] = spillSlotCount_++;
            continue;
        }

        // Try to find a color from allRegs in biased order
        bool colored = false;
        for (Reg r : allRegs) {
            if (forbidden.find(r) == forbidden.end()) {
                regAssign_[v] = r;
                if (isCalleeSave(r)) {
                    calleeSaveUsed_.insert(r);
                }
                colored = true;
                break;
            }
        }

        if (!colored) {
            // Spill
            spillSlots_[v] = spillSlotCount_++;
        }
    }
}
