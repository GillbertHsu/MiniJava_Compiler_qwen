// typecheck.cpp
#include "typecheck.h"
#include <algorithm>
#include <cstdio>

// ── Constructor ────────────────────────────────────────────────

TypeChecker::TypeChecker(ASTNode* root) : root_(root) {
    SymbolTableBuilder builder(root_);
    builder.build();
    tables_ = builder.releaseTables();
    methodTable_ = builder.methodTable();
}

// ── check() ─────────────────────────────────────────────────

bool TypeChecker::check() {
    if (!root_) return true;
    checkNode(root_);

    std::sort(errors_.begin(), errors_.end());
    for (int line : errors_) {
        std::fprintf(stderr, "Type violation in line %d\n", line);
    }
    return errors_.empty();
}

// ── findExpType() ───────────────────────────────────────────

DataType TypeChecker::findExpType(ASTNode* expr) {
    if (!expr) return UNDEFINED;

    // Unwrap EXP and INIT wrappers
    while (expr && (expr->node_type == EXP || expr->node_type == INIT)
           && expr->children.size() == 1) {
        expr = expr->children[0].get();
    }
    if (!expr) return UNDEFINED;

    switch (expr->node_type) {
        case EXP_TYPE:
            return expr->data_type;

        case EXP_ONE_ARR:
        case EXP_TWO_ARR:
            // Element type from inner PRIME_TYPE (child 0)
            if (!expr->children.empty()) {
                ASTNode* pt = expr->children[0].get();
                if (pt->node_type == PRIME_TYPE)
                    return pt->data_type;
            }
            return UNDEFINED;

        case EXP_LENGTH:
            return INT;

        case EXP_LEFT: {
            // child is a LEFTVALUE_* node
            ASTNode* leftVal = expr->children.empty() ? nullptr
                                                     : expr->children[0].get();
            if (!leftVal) return UNDEFINED;
            // Use the node's scope (set by SymbolTableBuilder)
            SymbolTable* scope = expr->scope;
            if (!scope && leftVal->scope) scope = leftVal->scope;
            if (!scope) return UNDEFINED;
            SymbolInfo info;
            if (scope->lookup(leftVal->str_val, info))
                return info.type;
            return UNDEFINED;
        }

        case EXP_METHOD_CALL: {
            ASTNode* inner = expr->children.empty() ? nullptr
                                                    : expr->children[0].get();
            if (!inner) return UNDEFINED;
            if (inner->node_type == PARSE_INT)
                return INT;
            if (inner->node_type == CALL_MAIN)
                return UNDEFINED;
            // METHOD_CALL: return method's return type from MethodTable
            SymbolInfo mi;
            if (methodTable_.lookup(inner->str_val, mi))
                return mi.type;
            return UNDEFINED;
        }

        case EXP_PLUS:
            // Type of the left operand
            if (!expr->children.empty())
                return findExpType(expr->children[0].get());
            return UNDEFINED;

        case EXP_OPERATION:
            return INT;

        case EXP_OPERATION_COMP:
        case EXP_COMP:
        case EXP_LOGIC:
        case EXP_LOGIC_NOT:
            return BOOLEAN;

        case EXP_POS:
        case EXP_NEG:
            return INT;

        default:
            return UNDEFINED;
    }
}

// ── checkNode() ─────────────────────────────────────────────

void TypeChecker::checkNode(ASTNode* node) {
    if (!node) return;

    // Bottom-up: visit children first
    for (auto& child : node->children) {
        checkNode(child.get());
    }

    switch (node->node_type) {
        case VAR_DECL: {
            // child[0] = Type (PRIME_TYPE, TYPE_ONE_ARR, TYPE_TWO_ARR)
            if (node->children.empty()) break;
            DataType dt = UNDEFINED;
            ASTNode* typeNode = node->children[0].get();
            if (typeNode->node_type == PRIME_TYPE) {
                dt = typeNode->data_type;
            } else {
                // Array type: element type is in the inner PRIME_TYPE
                if (!typeNode->children.empty()) {
                    ASTNode* pt = typeNode->children[0].get();
                    if (pt->node_type == PRIME_TYPE)
                        dt = pt->data_type;
                }
            }

            // Check INIT child (init for first variable)
            for (auto& child : node->children) {
                if (child->node_type == INIT && !child->children.empty()) {
                    DataType et = findExpType(child->children[0].get());
                    if (et != UNDEFINED && dt != UNDEFINED && et != dt) {
                        errors_.push_back(node->line);
                    }
                }
            }
            // Check ID_EXP_LIST children (additional variables)
            for (auto& child : node->children) {
                if (child->node_type == ID_EXP_LIST) {
                    for (auto& gc : child->children) {
                        if (gc->node_type == INIT && !gc->children.empty()) {
                            DataType et = findExpType(gc->children[0].get());
                            if (et != UNDEFINED && dt != UNDEFINED && et != dt) {
                                errors_.push_back(child->line);
                            }
                        }
                    }
                }
            }
            break;
        }

        case ASSIGN: {
            // children: [LeftValue, Exp]
            if (node->children.size() < 2) break;
            ASTNode* leftVal = node->children[0].get();
            ASTNode* rhsExp = node->children[1].get();

            // Look up the left value's type
            SymbolTable* scope = leftVal->scope;
            DataType lhsType = UNDEFINED;
            if (scope) {
                SymbolInfo info;
                if (scope->lookup(leftVal->str_val, info)) {
                    lhsType = info.type;
                } else {
                    errors_.push_back(node->line);
                    break;
                }
            } else {
                errors_.push_back(node->line);
                break;
            }

            DataType rhsType = findExpType(rhsExp);
            if (rhsType != UNDEFINED && lhsType != UNDEFINED && lhsType != rhsType) {
                errors_.push_back(node->line);
            }
            break;
        }

        case IF:
        case WHILE: {
            // child[0] = condition expression
            if (node->children.empty()) break;
            DataType ct = findExpType(node->children[0].get());
            if (ct != BOOLEAN && ct != INT && ct != UNDEFINED) {
                errors_.push_back(node->line);
            }
            break;
        }

        case EXP_PLUS: {
            if (node->children.size() < 2) break;
            DataType lt = findExpType(node->children[0].get());
            DataType rt = findExpType(node->children[1].get());
            if (lt == UNDEFINED || rt == UNDEFINED) break;
            if (!((lt == INT && rt == INT) || (lt == STRING && rt == STRING))) {
                errors_.push_back(node->line);
            }
            break;
        }

        case EXP_OPERATION: {
            if (node->children.size() < 2) break;
            DataType lt = findExpType(node->children[0].get());
            DataType rt = findExpType(node->children[1].get());
            if (lt == UNDEFINED || rt == UNDEFINED) break;
            if (lt != INT || rt != INT) {
                errors_.push_back(node->line);
            }
            break;
        }

        case EXP_OPERATION_COMP: {
            if (node->children.size() < 2) break;
            DataType lt = findExpType(node->children[0].get());
            DataType rt = findExpType(node->children[1].get());
            if (lt == UNDEFINED || rt == UNDEFINED) break;
            if (lt != INT || rt != INT) {
                errors_.push_back(node->line);
            }
            break;
        }

        case EXP_COMP: {
            if (node->children.size() < 2) break;
            DataType lt = findExpType(node->children[0].get());
            DataType rt = findExpType(node->children[1].get());
            if (lt == UNDEFINED || rt == UNDEFINED) break;
            if (!((lt == INT && rt == INT) || (lt == BOOLEAN && rt == BOOLEAN))) {
                errors_.push_back(node->line);
            }
            break;
        }

        case EXP_LOGIC: {
            if (node->children.size() < 2) break;
            DataType lt = findExpType(node->children[0].get());
            DataType rt = findExpType(node->children[1].get());
            if (lt == UNDEFINED || rt == UNDEFINED) break;
            if (lt != BOOLEAN || rt != BOOLEAN) {
                errors_.push_back(node->line);
            }
            break;
        }

        case EXP_LOGIC_NOT: {
            if (node->children.empty()) break;
            DataType t = findExpType(node->children[0].get());
            if (t != UNDEFINED && t != BOOLEAN) {
                errors_.push_back(node->line);
            }
            break;
        }

        case EXP_POS:
        case EXP_NEG: {
            if (node->children.empty()) break;
            DataType t = findExpType(node->children[0].get());
            if (t != UNDEFINED && t != INT) {
                errors_.push_back(node->line);
            }
            break;
        }

        case EXP_LENGTH: {
            // child[0] = LEFTVALUE_* (ID, ONE_ARR, or TWO_ARR)
            if (node->children.empty()) break;
            ASTNode* leftVal = node->children[0].get();
            SymbolTable* scope = node->scope;
            if (!scope) break;
            SymbolInfo info;
            if (!scope->lookup(leftVal->str_val, info)) break;
            if (info.array_dim < 1) {
                errors_.push_back(node->line);
            }
            break;
        }

        case EXP_LEFT: {
            // child[0] = LEFTVALUE_*
            if (node->children.empty()) break;
            ASTNode* leftVal = node->children[0].get();
            // Check array dimension for indexed access
            if (leftVal->node_type == LEFTVALUE_ONE_ARR
                || leftVal->node_type == LEFTVALUE_TWO_ARR) {
                SymbolTable* scope = node->scope;
                if (!scope) break;
                SymbolInfo info;
                if (!scope->lookup(leftVal->str_val, info)) break;
                int needed = (leftVal->node_type == LEFTVALUE_ONE_ARR) ? 1 : 2;
                if (info.array_dim < needed) {
                    errors_.push_back(node->line);
                }
            }
            break;
        }

        case EXP_METHOD_CALL: {
            // child[0] = METHOD_CALL | CALL_MAIN | PARSE_INT
            if (node->children.empty()) break;
            ASTNode* inner = node->children[0].get();
            if (inner->node_type == PARSE_INT) break;       // always valid
            if (inner->node_type == CALL_MAIN) break;        // always valid
            if (inner->node_type == METHOD_CALL) {
                // Only check if method exists in MethodTable
                SymbolInfo mi;
                if (!methodTable_.lookup(inner->str_val, mi)) {
                    errors_.push_back(node->line);
                }
            }
            break;
        }

        case STATEMENT_METHOD_CALL: {
            // child[0] = METHOD_CALL | CALL_MAIN | PARSE_INT
            if (node->children.empty()) break;
            ASTNode* inner = node->children[0].get();
            if (inner->node_type == PARSE_INT) break;       // always valid
            if (inner->node_type == CALL_MAIN) break;        // always valid
            if (inner->node_type == METHOD_CALL) {
                // Only check if method exists in MethodTable
                SymbolInfo mi;
                if (!methodTable_.lookup(inner->str_val, mi)) {
                    errors_.push_back(node->line);
                }
            }
            break;
        }

        default:
            break;
    }
}
