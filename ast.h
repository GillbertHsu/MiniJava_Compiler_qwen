// ast.h
#pragma once
#include <memory>
#include <string>
#include <vector>

class SymbolTable;

enum DataType {
    UNDEFINED,
    STRING,
    INT,
    BOOLEAN
};

enum NodeType {
    // program structure
    PROGRAM, MAINCLASS, MAINMETHOD,
    STATIC_VAR_DECL_LIST, STATIC_VAR_DECL,
    STATIC_METHOD_DECL_LIST, STATIC_METHOD_DECL,
    VAR_DECL, INIT, ID_EXP_LIST,
    FORMAL_LIST,
    PRIME_TYPE, TYPE_ONE_ARR, TYPE_TWO_ARR,
    // statements
    STATEMENT_LIST, STATEMENT,
    IF, WHILE, ASSIGN, RETURN,
    PRINT, PRINTLN,
    STATEMENT_METHOD_CALL,
    // calls
    METHOD_CALL, CALL_MAIN, PARSE_INT,
    EXP_METHOD_CALL,
    COMMA_EXP_LIST,
    // expressions
    EXP, EXP_TYPE, EXP_LEFT,
    EXP_PLUS, EXP_OPERATION, EXP_OPERATION_COMP, EXP_COMP, EXP_LOGIC,
    EXP_LOGIC_NOT, EXP_NEG, EXP_POS,
    EXP_ONE_ARR, EXP_TWO_ARR,
    EXP_LENGTH,
    // left values
    LEFTVALUE_ID, LEFTVALUE_ONE_ARR, LEFTVALUE_TWO_ARR,
};

struct ASTNode {
    NodeType node_type = PROGRAM;
    int line = 0;
    DataType data_type = UNDEFINED;
    std::string str_val;
    int int_val = 0;
    bool bool_val = false;
    std::vector<std::unique_ptr<ASTNode>> children;
    ASTNode* parent = nullptr;
    SymbolTable* scope = nullptr;
    bool is_static = false;
    bool has_curly_braces = false;

    ASTNode() = default;
    ASTNode(const ASTNode&) = delete;
    ASTNode& operator=(const ASTNode&) = delete;
    ASTNode(ASTNode&&) = delete;
    ASTNode& operator=(ASTNode&&) = delete;

    ASTNode* addChild(std::unique_ptr<ASTNode> child);
    std::string nodeTypeName() const;
};

// Free helpers
ASTNode* unwrapExp(ASTNode* node);
std::string dataTypeName(DataType dt);
