// ir.h
#pragma once
#include <string>
#include <vector>
#include <unordered_map>

#include "ast.h"
#include "symtab.h"

// ── IR Opcodes ──────────────────────────────────────────────

enum IROpcode {
    CONST_INT, CONST_BOOL, CONST_STR,
    ADD, SUB, MUL, DIV, NEG,
    CMP_LT, CMP_GT, CMP_LE, CMP_GE, CMP_EQ, CMP_NE,
    AND, OR, NOT,
    COPY,
    LOAD_STATIC, STORE_STATIC,
    ALLOC_ARRAY, ARRAY_LOAD, ARRAY_STORE, ARRAY_LENGTH,
    BRANCH, CBRANCH, PHI,
    PARAM, CALL,
    RETURN_VAL,
    PRINT_INT, PRINT_STR, PRINT_NEWLINE,
    NOP,
};

// ── IR Instruction ──────────────────────────────────────────

struct IRInstr {
    IROpcode op = NOP;
    int dst = -1;
    std::vector<int> operands;
    int imm = 0;
    std::string label;
    std::vector<int> phiBlocks;
    int trueBlock = -1;
    int falseBlock = -1;
    int targetBlock = -1;
};

// ── SSA Value ───────────────────────────────────────────────

struct SSAValue {
    int id = 0;
    std::string name;
    DataType type = UNDEFINED;
    bool isSpilled = false;
};

// ── Basic Block ─────────────────────────────────────────────

struct BasicBlock {
    int id = 0;
    std::string label;
    std::vector<IRInstr> instrs;
    std::vector<int> preds;
    std::vector<int> succs;
};

// ── IR Function ─────────────────────────────────────────────

struct IRFunction {
    std::string name;
    DataType returnType = UNDEFINED;
    std::vector<std::string> paramNames;
    std::vector<DataType> paramTypes;
    int numParams = 0;
    std::vector<BasicBlock> blocks;
    std::vector<SSAValue> values;
};

// ── IR Module ───────────────────────────────────────────────

struct IRModule {
    std::vector<IRFunction> functions;
    std::vector<std::string> stringConstants;
    std::vector<std::string> staticVars;
};

// ── IR Generator ────────────────────────────────────────────

class IRGenerator {
public:
    IRGenerator(ASTNode* ast, const MethodTable& methodTable);
    IRModule generate();

private:
    ASTNode* root_;
    const MethodTable& methodTable_;
    IRModule module_;
    std::unordered_map<std::string, int> varMap_;
    int curBlock_ = 0;
    IRFunction* curFunc_ = nullptr;
    std::unordered_map<std::string, int> savedVarMap_;
    std::unordered_map<std::string, DataType> varTypeMap_;
    std::unordered_map<std::string, DataType> savedVarTypeMap_;

    // Method generation
    void generateMethod(ASTNode* methodNode, const std::string& name, DataType retType);

    // Statement generation
    void genStatements(ASTNode* stmtList);
    void genStatement(ASTNode* stmt);
    void genIf(ASTNode* ifNode);
    void genWhile(ASTNode* whileNode);
    void genAssign(ASTNode* assign);
    void genReturn(ASTNode* retNode);

    // Expression generation
    int genExpression(ASTNode* expr);
    int genPrimary(ASTNode* node);

    // Helpers
    int newSSA(DataType type, const std::string& name = "");
    BasicBlock* newBlock(const std::string& role);
    BasicBlock* curBlock();
    void addInstr(IRInstr instr);
    int getIntConst(int val);
    int getBoolConst(bool val);
    int getStrConst(const std::string& val);
    void emitPhiMerge(int thenBlock, int elseBlock, int mergeBlock);
    std::vector<std::string> collectWrittenNames(ASTNode* stmtList);
    int readVar(const std::string& name);
    void writeVar(const std::string& name, int ssaId);

    // AST navigation helpers
    ASTNode* findMainClass();
    ASTNode* findMainMethod();
    ASTNode* findStaticVarDeclList();
    ASTNode* findStaticMethodDeclList();

    // Resolve DataType from a TYPE/PRIME_TYPE AST node
    DataType resolveType(ASTNode* typeNode);

    // Determine if an expression AST node represents a String value
    bool isStringExpr(ASTNode* node);
};
