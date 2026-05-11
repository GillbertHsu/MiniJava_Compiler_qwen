// codegen.cpp -- x86-64 Assembly Code Generator (SPEC 11)
#include "codegen.h"
#include <algorithm>
#include <sstream>
#include <iomanip>

// ── Constructor ────────────────────────────────────────────────

CodeGenerator::CodeGenerator(IRModule& module, bool noRegAlloc)
    : module_(module), noRegAlloc_(noRegAlloc) {}

// ── regName() ──────────────────────────────────────────────────

std::string CodeGenerator::regName(Reg r) const {
    switch (r) {
        case R10: return "%r10";
        case R11: return "%r11";
        case R8:  return "%r8";
        case R9:  return "%r9";
        case RBX: return "%rbx";
        case R12: return "%r12";
        case R13: return "%r13";
        case R14: return "%r14";
        case R15: return "%r15";
        case RSI: return "%rsi";
        case RDI: return "%rdi";
        case RAX: return "%rax";
        case RCX: return "%rcx";
        case RDX: return "%rdx";
        case RSP: return "%rsp";
        case RBP: return "%rbp";
        default: return "%rax";
    }
}

// ── Frame helpers ──────────────────────────────────────────────

int CodeGenerator::spillOffset(int slotIdx, int numCalleeSave) const {
    return -(numCalleeSave * 8 + (slotIdx + 1) * 8);
}

int CodeGenerator::frameAllocSize(int numSpill, int numCalleeSave) const {
    // After pushq %rbp (+ N callee-save pushes), stack offset is (N+1)*8.
    // subq $X must bring total to a multiple of 16 for ABI compliance.
    // X = ceil_to_16((N+P)*8) when (N+1)*8 is misaligned,
    // X = ceil_to_16((N+P)*8) when aligned (same formula works).
    int need = (numCalleeSave + numSpill) * 8;
    int rounded = ((need + 15) / 16) * 16;
    // If no spills and callee-saves already make (N+1)*8 ≡ 8 (mod 16),
    // we still need subq to fix alignment. Minimum is 8.
    if (rounded == 0 && numCalleeSave % 2 == 0) {
        rounded = 8;
    }
    return rounded;
}

// ── loadInto / storeFrom ───────────────────────────────────────

void CodeGenerator::loadInto(int ssaId, Reg scratch, IRFunction& func,
                              const RegisterAllocator& ra) {
    Reg r = ra.getRegister(ssaId);
    if (r != NONE) {
        if (r != scratch) {
            output_ << "  movq " << regName(r) << ", " << regName(scratch) << "\n";
        }
    } else {
        int slot = ra.getSpillSlot(ssaId);
        int off = spillOffset(slot, (int)ra.funcCalleeSave().size());
        output_ << "  movq " << off << "(%rbp), " << regName(scratch) << "\n";
    }
}

void CodeGenerator::storeFrom(Reg src, int dstSsaId, IRFunction& func,
                               const RegisterAllocator& ra) {
    if (dstSsaId < 0) return;
    Reg r = ra.getRegister(dstSsaId);
    if (r != NONE) {
        if (r != src) {
            output_ << "  movq " << regName(src) << ", " << regName(r) << "\n";
        }
    } else {
        int slot = ra.getSpillSlot(dstSsaId);
        int off = spillOffset(slot, (int)ra.funcCalleeSave().size());
        output_ << "  movq " << regName(src) << ", " << off << "(%rbp)\n";
    }
}

// ── blockHasPhi ────────────────────────────────────────────────

bool CodeGenerator::blockHasPhi(int blockId, const IRFunction& func) const {
    if (blockId < 0 || blockId >= (int)func.blocks.size()) return false;
    const auto& instrs = func.blocks[blockId].instrs;
    for (const auto& instr : instrs) {
        if (instr.op == PHI) return true;
        if (instr.op != PHI) break;
    }
    return false;
}

// ── blockLabel ─────────────────────────────────────────────────

std::string CodeGenerator::blockLabel(const IRFunction& func, int blockId) const {
    if (blockId < 0 || blockId >= (int)func.blocks.size()) return ".Lunknown";
    return ".L" + func.name + "_" + func.blocks[blockId].label;
}

// ── generate() ─────────────────────────────────────────────────

std::string CodeGenerator::generate() {
    emitDataSection();
    emitTextSection();
    emitStrConcat();
    for (auto& func : module_.functions) {
        emitFunction(func);
    }
    return output_.str();
}

// ── emitDataSection() ──────────────────────────────────────────

void CodeGenerator::emitDataSection() {
    output_ << ".section .data\n";

    for (size_t i = 0; i < module_.stringConstants.size(); i++) {
        output_ << ".Lstr" << i << ": .asciz \"";
        const std::string& s = module_.stringConstants[i];
        for (char c : s) {
            if (c == '"') output_ << "\\\"";
            else if (c == '\\') output_ << "\\\\";
            else output_ << c;
        }
        output_ << "\"\n";
    }

    for (const auto& name : module_.staticVars) {
        output_ << name << ": .quad 0\n";
    }

    output_ << ".Lfmt_int: .asciz \"%ld\"\n";
    output_ << ".Lfmt_str: .asciz \"%s\"\n";
    output_ << ".Lfmt_nl: .asciz \"\\n\"\n";
}

// ── emitTextSection() ──────────────────────────────────────────

void CodeGenerator::emitTextSection() {
    output_ << ".section .text\n";
    output_ << ".globl main\n";
}

// ── emitStrConcat() ────────────────────────────────────────────

void CodeGenerator::emitStrConcat() {
    output_ << "__str_concat:\n";
    output_ << "  pushq %rbp\n";
    output_ << "  movq %rsp, %rbp\n";
    output_ << "  pushq %rbx\n";
    output_ << "  pushq %r12\n";
    output_ << "  pushq %r13\n";
    output_ << "  subq $8, %rsp\n";

    // Save params: %rdi=str1 -> %rbx, %rsi=str2 -> %r12
    output_ << "  movq %rdi, %rbx\n";
    output_ << "  movq %rsi, %r12\n";

    // len1 = strlen(str1)
    output_ << "  movq %rbx, %rdi\n";
    output_ << "  call strlen\n";
    output_ << "  movq %rax, %r13\n";

    // len2 = strlen(str2)
    output_ << "  movq %r12, %rdi\n";
    output_ << "  call strlen\n";

    // malloc(len1 + len2 + 1)
    output_ << "  addq %r13, %rax\n";
    output_ << "  leaq 1(%rax), %rdi\n";
    output_ << "  call malloc\n";

    // strcpy(result, str1)
    output_ << "  movq %rax, %rdi\n";
    output_ << "  movq %rbx, %rsi\n";
    output_ << "  call strcpy\n";

    // strcat(result, str2)
    output_ << "  movq %rax, %rdi\n";
    output_ << "  movq %r12, %rsi\n";
    output_ << "  call strcat\n";

    output_ << "  addq $8, %rsp\n";
    output_ << "  popq %r13\n";
    output_ << "  popq %r12\n";
    output_ << "  popq %rbx\n";
    output_ << "  popq %rbp\n";
    output_ << "  ret\n";
}

// ── emitFunction() ─────────────────────────────────────────────

void CodeGenerator::emitFunction(IRFunction& func) {
    RegisterAllocator ra(noRegAlloc_);
    ra.allocate(func);

    output_ << func.name << ":\n";
    emitPrologue(func, ra);

    for (int i = 0; i < (int)func.blocks.size(); i++) {
        emitBlock(i, func, ra);
    }
}

// ── emitPrologue() ─────────────────────────────────────────────

void CodeGenerator::emitPrologue(IRFunction& func, const RegisterAllocator& ra) {
    int numSpill = ra.totalSpillSlots();
    int numCalleeSave = (int)ra.funcCalleeSave().size();
    int allocSize = frameAllocSize(numSpill, numCalleeSave);

    output_ << "  pushq %rbp\n";
    output_ << "  movq %rsp, %rbp\n";

    for (Reg r : ra.funcCalleeSave()) {
        output_ << "  pushq " << regName(r) << "\n";
    }

    if (allocSize > 0) {
        output_ << "  subq $" << allocSize << ", %rsp\n";
    }

    static const Reg abiRegs[] = {RDI, RSI, RDX, RCX, R8, R9};
    for (int i = 0; i < func.numParams && i < 6; i++) {
        // Skip params not live at block 0 (dead/injected but unused)
        if (!ra.isLiveInBlock(i, 0)) continue;
        Reg home = ra.getRegister(i);
        if (home != NONE && home != abiRegs[i]) {
            output_ << "  movq " << regName(abiRegs[i]) << ", " << regName(home) << "\n";
        } else if (home == NONE) {
            int slot = ra.getSpillSlot(i);
            int off = spillOffset(slot, numCalleeSave);
            output_ << "  movq " << regName(abiRegs[i]) << ", " << off << "(%rbp)\n";
        }
    }
}

// ── emitEpilogue() ─────────────────────────────────────────────

void CodeGenerator::emitEpilogue(IRFunction& func, const RegisterAllocator& ra) {
    int numSpill = ra.totalSpillSlots();
    int numCalleeSave = (int)ra.funcCalleeSave().size();
    int allocSize = frameAllocSize(numSpill, numCalleeSave);

    if (allocSize > 0) {
        output_ << "  addq $" << allocSize << ", %rsp\n";
    }

    // Pop callee-saved in reverse order (set is sorted by enum value)
    auto csSet = ra.funcCalleeSave();
    for (auto it = csSet.rbegin(); it != csSet.rend(); ++it) {
        output_ << "  popq " << regName(*it) << "\n";
    }

    output_ << "  popq %rbp\n";
    output_ << "  ret\n";
}

// ── emitBlock() ────────────────────────────────────────────────

void CodeGenerator::emitBlock(int blockId, IRFunction& func,
                               const RegisterAllocator& ra) {
    if (blockId > 0) {
        output_ << blockLabel(func, blockId) << ":\n";
    }

    for (const auto& instr : func.blocks[blockId].instrs) {
        emitInstr(instr, func, ra, blockId);
    }
}

// ── emitPhiMoves() ─────────────────────────────────────────────

void CodeGenerator::emitPhiMoves(int blockId, int predBlockId, IRFunction& func,
                                  const RegisterAllocator& ra) {
    if (blockId < 0 || blockId >= (int)func.blocks.size()) return;

    for (const auto& instr : func.blocks[blockId].instrs) {
        if (instr.op != PHI) break;

        for (size_t i = 0; i < instr.operands.size(); i++) {
            if (instr.phiBlocks[i] == predBlockId) {
                int src = instr.operands[i];
                int dst = instr.dst;

                Reg srcReg = ra.getRegister(src);
                Reg dstReg = ra.getRegister(dst);

                if (srcReg != NONE && dstReg != NONE) {
                    output_ << "  movq " << regName(srcReg) << ", " << regName(dstReg) << "\n";
                } else if (srcReg != NONE) {
                    int dstSlot = ra.getSpillSlot(dst);
                    int off = spillOffset(dstSlot, (int)ra.funcCalleeSave().size());
                    output_ << "  movq " << regName(srcReg) << ", " << off << "(%rbp)\n";
                } else if (dstReg != NONE) {
                    int srcSlot = ra.getSpillSlot(src);
                    int srcOff = spillOffset(srcSlot, (int)ra.funcCalleeSave().size());
                    output_ << "  movq " << srcOff << "(%rbp), " << regName(dstReg) << "\n";
                } else {
                    int srcSlot = ra.getSpillSlot(src);
                    int dstSlot = ra.getSpillSlot(dst);
                    int srcOff = spillOffset(srcSlot, (int)ra.funcCalleeSave().size());
                    int dstOff = spillOffset(dstSlot, (int)ra.funcCalleeSave().size());
                    output_ << "  movq " << srcOff << "(%rbp), %rax\n";
                    output_ << "  movq %rax, " << dstOff << "(%rbp)\n";
                }
                break;
            }
        }
    }
}

// ── emitInstr() ────────────────────────────────────────────────

void CodeGenerator::emitInstr(const IRInstr& instr, IRFunction& func,
                               const RegisterAllocator& ra, int curBlockId) {
    switch (instr.op) {
        case CONST_INT:
        case CONST_BOOL: {
            output_ << "  movq $" << instr.imm << ", %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case CONST_STR: {
            output_ << "  leaq .Lstr" << instr.imm << "(%rip), %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case ADD: {
            loadInto(instr.operands[0], RAX, func, ra);
            loadInto(instr.operands[1], RCX, func, ra);
            output_ << "  addq %rcx, %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case SUB: {
            loadInto(instr.operands[0], RAX, func, ra);
            loadInto(instr.operands[1], RCX, func, ra);
            output_ << "  subq %rcx, %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case MUL: {
            loadInto(instr.operands[0], RAX, func, ra);
            loadInto(instr.operands[1], RCX, func, ra);
            output_ << "  imulq %rcx, %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case DIV: {
            loadInto(instr.operands[0], RAX, func, ra);
            loadInto(instr.operands[1], RCX, func, ra);
            output_ << "  cqo\n";
            output_ << "  idivq %rcx\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case NEG: {
            loadInto(instr.operands[0], RAX, func, ra);
            output_ << "  negq %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case CMP_LT:
        case CMP_GT:
        case CMP_LE:
        case CMP_GE:
        case CMP_EQ:
        case CMP_NE: {
            loadInto(instr.operands[0], RAX, func, ra);
            loadInto(instr.operands[1], RCX, func, ra);
            output_ << "  cmpq %rcx, %rax\n";
            const char* setcc = nullptr;
            switch (instr.op) {
                case CMP_LT: setcc = "setl"; break;
                case CMP_GT: setcc = "setg"; break;
                case CMP_LE: setcc = "setle"; break;
                case CMP_GE: setcc = "setge"; break;
                case CMP_EQ: setcc = "sete"; break;
                case CMP_NE: setcc = "setne"; break;
                default: setcc = "sete"; break;
            }
            output_ << "  " << setcc << " %al\n";
            output_ << "  movzbq %al, %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case AND: {
            loadInto(instr.operands[0], RAX, func, ra);
            loadInto(instr.operands[1], RCX, func, ra);
            output_ << "  andq %rcx, %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case OR: {
            loadInto(instr.operands[0], RAX, func, ra);
            loadInto(instr.operands[1], RCX, func, ra);
            output_ << "  orq %rcx, %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case NOT: {
            loadInto(instr.operands[0], RAX, func, ra);
            output_ << "  xorq $1, %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case COPY: {
            loadInto(instr.operands[0], RAX, func, ra);
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case LOAD_STATIC: {
            output_ << "  movq " << instr.label << "(%rip), %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case STORE_STATIC: {
            loadInto(instr.operands[0], RAX, func, ra);
            output_ << "  movq %rax, " << instr.label << "(%rip)\n";
            break;
        }

        case ALLOC_ARRAY: {
            int sizeSsa = instr.operands[0];
            Reg sizeReg = ra.getRegister(sizeSsa);
            int numCS = (int)ra.funcCalleeSave().size();

            if (sizeReg != NONE) {
                if (sizeReg != RDI) {
                    output_ << "  movq " << regName(sizeReg) << ", %rdi\n";
                }
            } else {
                int slot = ra.getSpillSlot(sizeSsa);
                int off = spillOffset(slot, numCS);
                output_ << "  movq " << off << "(%rbp), %rdi\n";
            }

            // rdi = (size+1)*8  (bytes for malloc)
            output_ << "  addq $1, %rdi\n";
            output_ << "  shlq $3, %rdi\n";

            // Save caller-save allocatable registers, then byte size, align stack
            output_ << "  pushq %r10\n  pushq %r11\n  pushq %r8\n  pushq %r9\n";
            output_ << "  pushq %rdi\n";
            output_ << "  subq $8, %rsp\n";
            output_ << "  movq 8(%rsp), %rdi\n";
            output_ << "  call malloc\n";
            output_ << "  addq $8, %rsp\n";
            output_ << "  popq %rcx\n";
            output_ << "  popq %r9\n  popq %r8\n  popq %r11\n  popq %r10\n";

            // rcx = element count recovered from byte size: (bytes/8) - 1
            output_ << "  shrq $3, %rcx\n";
            output_ << "  decq %rcx\n";

            // Write length header
            output_ << "  movq %rcx, (%rax)\n";
            output_ << "  addq $8, %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case ARRAY_LOAD: {
            loadInto(instr.operands[0], RAX, func, ra);
            loadInto(instr.operands[1], RCX, func, ra);
            output_ << "  movq (%rax,%rcx,8), %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case ARRAY_STORE: {
            loadInto(instr.operands[2], RDX, func, ra);
            loadInto(instr.operands[0], RAX, func, ra);
            loadInto(instr.operands[1], RCX, func, ra);
            output_ << "  movq %rdx, (%rax,%rcx,8)\n";
            break;
        }

        case ARRAY_LENGTH: {
            loadInto(instr.operands[0], RAX, func, ra);
            output_ << "  movq -8(%rax), %rax\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case BRANCH: {
            // Emit phi edge saves before the jump if target has PHI nodes.
            if (blockHasPhi(instr.targetBlock, func)) {
                emitPhiMoves(instr.targetBlock, curBlockId, func, ra);
            }
            output_ << "  jmp " << blockLabel(func, instr.targetBlock) << "\n";
            break;
        }

        case CBRANCH: {
            loadInto(instr.operands[0], RAX, func, ra);
            output_ << "  testq %rax, %rax\n";

            // Emit phi edge saves inline before each branch.
            if (blockHasPhi(instr.trueBlock, func)) {
                emitPhiMoves(instr.trueBlock, curBlockId, func, ra);
            }
            output_ << "  jne " << blockLabel(func, instr.trueBlock) << "\n";

            if (blockHasPhi(instr.falseBlock, func)) {
                emitPhiMoves(instr.falseBlock, curBlockId, func, ra);
            }
            // False path falls through or jumps.
            output_ << "  jmp " << blockLabel(func, instr.falseBlock) << "\n";
            break;
        }

        case PHI: {
            break;
        }

        case PARAM: {
            int pos = instr.imm;
            static const Reg abiRegs[] = {RDI, RSI, RDX, RCX, R8, R9};
            if (pos < 6 && !instr.operands.empty()) {
                loadInto(instr.operands[0], abiRegs[pos], func, ra);
            }
            break;
        }

        case CALL: {
            output_ << "  xorl %eax, %eax\n";

            if (instr.label == "atoi" && !instr.operands.empty()) {
                loadInto(instr.operands[0], RDI, func, ra);
            }

            // Save caller-save allocatable registers around the call
            output_ << "  pushq %r10\n  pushq %r11\n  pushq %r8\n  pushq %r9\n";
            output_ << "  call " << instr.label << "\n";
            output_ << "  popq %r9\n  popq %r8\n  popq %r11\n  popq %r10\n";
            storeFrom(RAX, instr.dst, func, ra);
            break;
        }

        case RETURN_VAL: {
            if (!instr.operands.empty()) {
                loadInto(instr.operands[0], RAX, func, ra);
            }
            emitEpilogue(func, ra);
            break;
        }

        case PRINT_INT: {
            loadInto(instr.operands[0], RSI, func, ra);
            output_ << "  leaq .Lfmt_int(%rip), %rdi\n";
            output_ << "  xorl %eax, %eax\n";
            output_ << "  pushq %r10\n  pushq %r11\n  pushq %r8\n  pushq %r9\n";
            output_ << "  call printf\n";
            output_ << "  popq %r9\n  popq %r8\n  popq %r11\n  popq %r10\n";
            break;
        }

        case PRINT_STR: {
            loadInto(instr.operands[0], RSI, func, ra);
            output_ << "  leaq .Lfmt_str(%rip), %rdi\n";
            output_ << "  xorl %eax, %eax\n";
            output_ << "  pushq %r10\n  pushq %r11\n  pushq %r8\n  pushq %r9\n";
            output_ << "  call printf\n";
            output_ << "  popq %r9\n  popq %r8\n  popq %r11\n  popq %r10\n";
            break;
        }

        case PRINT_NEWLINE: {
            output_ << "  leaq .Lfmt_nl(%rip), %rdi\n";
            output_ << "  xorl %eax, %eax\n";
            output_ << "  pushq %r10\n  pushq %r11\n  pushq %r8\n  pushq %r9\n";
            output_ << "  call printf\n";
            output_ << "  popq %r9\n  popq %r8\n  popq %r11\n  popq %r10\n";
            break;
        }

        case NOP:
        default:
            break;
    }
}
