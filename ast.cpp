// ast.cpp
#include "ast.h"

ASTNode* ASTNode::addChild(std::unique_ptr<ASTNode> child) {
    child->parent = this;
    children.push_back(std::move(child));
    return children.back().get();
}

std::string ASTNode::nodeTypeName() const {
    switch (node_type) {
        case PROGRAM: return "PROGRAM";
        case MAINCLASS: return "MAINCLASS";
        case MAINMETHOD: return "MAINMETHOD";
        case STATIC_VAR_DECL_LIST: return "STATIC_VAR_DECL_LIST";
        case STATIC_VAR_DECL: return "STATIC_VAR_DECL";
        case STATIC_METHOD_DECL_LIST: return "STATIC_METHOD_DECL_LIST";
        case STATIC_METHOD_DECL: return "STATIC_METHOD_DECL";
        case VAR_DECL: return "VAR_DECL";
        case INIT: return "INIT";
        case ID_EXP_LIST: return "ID_EXP_LIST";
        case FORMAL_LIST: return "FORMAL_LIST";
        case PRIME_TYPE: return "PRIME_TYPE";
        case TYPE_ONE_ARR: return "TYPE_ONE_ARR";
        case TYPE_TWO_ARR: return "TYPE_TWO_ARR";
        case STATEMENT_LIST: return "STATEMENT_LIST";
        case STATEMENT: return "STATEMENT";
        case IF: return "IF";
        case WHILE: return "WHILE";
        case ASSIGN: return "ASSIGN";
        case RETURN: return "RETURN";
        case PRINT: return "PRINT";
        case PRINTLN: return "PRINTLN";
        case STATEMENT_METHOD_CALL: return "STATEMENT_METHOD_CALL";
        case METHOD_CALL: return "METHOD_CALL";
        case CALL_MAIN: return "CALL_MAIN";
        case PARSE_INT: return "PARSE_INT";
        case EXP_METHOD_CALL: return "EXP_METHOD_CALL";
        case COMMA_EXP_LIST: return "COMMA_EXP_LIST";
        case EXP: return "EXP";
        case EXP_TYPE: return "EXP_TYPE";
        case EXP_LEFT: return "EXP_LEFT";
        case EXP_PLUS: return "EXP_PLUS";
        case EXP_OPERATION: return "EXP_OPERATION";
        case EXP_OPERATION_COMP: return "EXP_OPERATION_COMP";
        case EXP_COMP: return "EXP_COMP";
        case EXP_LOGIC: return "EXP_LOGIC";
        case EXP_LOGIC_NOT: return "EXP_LOGIC_NOT";
        case EXP_NEG: return "EXP_NEG";
        case EXP_POS: return "EXP_POS";
        case EXP_ONE_ARR: return "EXP_ONE_ARR";
        case EXP_TWO_ARR: return "EXP_TWO_ARR";
        case EXP_LENGTH: return "EXP_LENGTH";
        case LEFTVALUE_ID: return "LEFTVALUE_ID";
        case LEFTVALUE_ONE_ARR: return "LEFTVALUE_ONE_ARR";
        case LEFTVALUE_TWO_ARR: return "LEFTVALUE_TWO_ARR";
    }
    return "UNKNOWN";
}

ASTNode* unwrapExp(ASTNode* node) {
    while (node && node->node_type == EXP && node->children.size() == 1) {
        node = node->children[0].get();
    }
    return node;
}

std::string dataTypeName(DataType dt) {
    switch (dt) {
        case UNDEFINED: return "undefined";
        case STRING: return "String";
        case INT: return "int";
        case BOOLEAN: return "boolean";
    }
    return "undefined";
}
