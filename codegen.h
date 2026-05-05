// codegen.h -- x86-64 Assembly Code Generator (SPEC 11)
#pragma once
#include <string>
#include <sstream>
#include <set>
#include <vector>

#include "ir.h"
#include "regalloc.h"

class CodeGenerator {
public:
    CodeGenerator(IRModule& module, bool noRegAlloc = false);
    std::string generate();

private:
    IRModule& module_;
    bool noRegAlloc_;
    std::ostringstream output_;

    void emitDataSection();
    void emitTextSection();
    void emitStrConcat();
    void emitFunction(IRFunction& func);
    void emitPrologue(IRFunction& func, const RegisterAllocator& ra);
    void emitEpilogue(IRFunction& func, const RegisterAllocator& ra);
    void emitBlock(int blockId, IRFunction& func, const RegisterAllocator& ra);
    void emitInstr(const IRInstr& instr, IRFunction& func,
                   const RegisterAllocator& ra, int curBlockId);
    void emitPhiMoves(int blockId, int predBlockId, IRFunction& func,
                      const RegisterAllocator& ra);

    std::string regName(Reg r) const;
    void loadInto(int ssaId, Reg scratch, IRFunction& func,
                  const RegisterAllocator& ra);
    void storeFrom(Reg src, int dstSsaId, IRFunction& func,
                   const RegisterAllocator& ra);
    int spillOffset(int slotIdx, int numCalleeSave) const;
    int frameAllocSize(int numSpill, int numCalleeSave) const;
    bool blockHasPhi(int blockId, const IRFunction& func) const;
    std::string blockLabel(const IRFunction& func, int blockId) const;
};
