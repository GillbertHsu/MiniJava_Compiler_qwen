// symtab.h
#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "ast.h"

struct SymbolInfo {
    std::string name;
    DataType type = UNDEFINED;
    bool is_method = false;
    bool is_static = false;
    bool is_arg = false;
    int num_params = 0;
    int array_dim = 0;       // 0 = scalar, 1 = T[], 2 = T[][]
    int stack_slot = -1;
    SymbolTable* method_scope = nullptr;
};

class SymbolTable {
public:
    explicit SymbolTable(SymbolTable* parent = nullptr);

    SymbolTable* parent() const { return parent_; }

    bool insert(const std::string& name, SymbolInfo info);
    bool lookupLocal(const std::string& name, SymbolInfo& out) const;
    bool lookup(const std::string& name, SymbolInfo& out) const;

private:
    std::unordered_map<std::string, SymbolInfo> entries_;
    SymbolTable* parent_ = nullptr;
};

class MethodTable {
public:
    bool insert(const std::string& name, SymbolInfo info);
    bool lookup(const std::string& name, SymbolInfo& out) const;

private:
    std::unordered_map<std::string, SymbolInfo> entries_;
};

class SymbolTableBuilder {
public:
    explicit SymbolTableBuilder(ASTNode* root);

    void build();

    MethodTable& methodTable() { return methodTable_; }
    const MethodTable& methodTable() const { return methodTable_; }

    // Transfer ownership of tables to caller (for TypeChecker)
    std::vector<std::unique_ptr<SymbolTable>> releaseTables() { return std::move(tables_); }

private:
    ASTNode* root_;
    std::vector<std::unique_ptr<SymbolTable>> tables_;
    MethodTable methodTable_;
    SymbolTable* currentScope_ = nullptr;
    int nextStackSlot_ = 0;

    void visit(ASTNode* node);
    void insertVarDecl(ASTNode* vd);
    void insertFormalParams(ASTNode* fl);
    int countFormalParams(ASTNode* fl);

    static DataType resolveType(ASTNode* typeNode);
    static int resolveDim(ASTNode* typeNode);
};
