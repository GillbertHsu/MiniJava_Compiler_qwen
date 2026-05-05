// typecheck.h
#pragma once
#include <memory>
#include <vector>

#include "ast.h"
#include "symtab.h"

class TypeChecker {
public:
    explicit TypeChecker(ASTNode* root);
    bool check();

    // Expose MethodTable for IR generator
    const MethodTable& methodTable() const { return methodTable_; }

private:
    ASTNode* root_;
    std::vector<std::unique_ptr<SymbolTable>> tables_;
    MethodTable methodTable_;
    std::vector<int> errors_;

    DataType findExpType(ASTNode* expr);
    void checkNode(ASTNode* node);
};
