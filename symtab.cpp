// symtab.cpp
#include "symtab.h"

// ── SymbolTable ────────────────────────────────────────────────────────────

SymbolTable::SymbolTable(SymbolTable* parent) : parent_(parent) {}

bool SymbolTable::insert(const std::string& name, SymbolInfo info) {
    if (entries_.find(name) != entries_.end()) {
        return false;  // duplicate in this scope
    }
    entries_[name] = info;
    return true;
}

bool SymbolTable::lookupLocal(const std::string& name, SymbolInfo& out) const {
    auto it = entries_.find(name);
    if (it == entries_.end()) return false;
    out = it->second;
    return true;
}

bool SymbolTable::lookup(const std::string& name, SymbolInfo& out) const {
    auto it = entries_.find(name);
    if (it != entries_.end()) {
        out = it->second;
        return true;
    }
    if (parent_) return parent_->lookup(name, out);
    return false;
}

// ── MethodTable ────────────────────────────────────────────────────────────

bool MethodTable::insert(const std::string& name, SymbolInfo info) {
    if (entries_.find(name) != entries_.end()) {
        return false;
    }
    entries_[name] = info;
    return true;
}

bool MethodTable::lookup(const std::string& name, SymbolInfo& out) const {
    auto it = entries_.find(name);
    if (it == entries_.end()) return false;
    out = it->second;
    return true;
}

// ── SymbolTableBuilder ─────────────────────────────────────────────────────

SymbolTableBuilder::SymbolTableBuilder(ASTNode* root)
    : root_(root) {}

void SymbolTableBuilder::build() {
    if (!root_) return;
    visit(root_);
}

DataType SymbolTableBuilder::resolveType(ASTNode* typeNode) {
    if (!typeNode) return UNDEFINED;
    switch (typeNode->node_type) {
        case PRIME_TYPE:
            return typeNode->data_type;
        case TYPE_ONE_ARR:
        case TYPE_TWO_ARR:
            if (typeNode->children.empty()) return UNDEFINED;
            return resolveType(typeNode->children[0].get());
        default:
            return UNDEFINED;
    }
}

int SymbolTableBuilder::resolveDim(ASTNode* typeNode) {
    if (!typeNode) return 0;
    switch (typeNode->node_type) {
        case PRIME_TYPE:
            return 0;
        case TYPE_ONE_ARR:
            return 1;
        case TYPE_TWO_ARR:
            return 2;
        default:
            return 0;
    }
}

void SymbolTableBuilder::visit(ASTNode* node) {
    if (!node) return;

    SymbolTable* oldScope = currentScope_;

    // Create new scope for braced nodes
    if (node->has_curly_braces) {
        auto st = std::make_unique<SymbolTable>(currentScope_);
        currentScope_ = st.get();
        tables_.push_back(std::move(st));
    }

    // Process node-specific insertions
    switch (node->node_type) {
        case MAINCLASS:
            // Insert static variable declarations into the class scope
            if (node->children.size() > 0) {
                ASTNode* svdl = node->children[0].get();
                for (auto& svd : svdl->children) {
                    ASTNode* vd = svd->children[0].get();
                    vd->is_static = true;
                    insertVarDecl(vd);
                }
            }
            break;

        case STATIC_METHOD_DECL: {
            DataType ret = UNDEFINED;
            int params = 0;
            if (node->children.size() > 0)
                ret = resolveType(node->children[0].get());
            // FormalList is child[1] if present (only when params > 0)
            if (node->children.size() > 2)
                params = countFormalParams(node->children[1].get());

            SymbolInfo mi;
            mi.name = node->str_val;
            mi.type = ret;
            mi.is_method = true;
            mi.is_static = true;
            mi.num_params = params;
            methodTable_.insert(node->str_val, mi);

            // Note: formal params are inserted into the body scope below,
            // after children have been visited (same pattern as MAINMETHOD args).
            break;
        }

        case MAINMETHOD:
            {
                SymbolInfo mi;
                mi.name = "main";
                mi.type = UNDEFINED;  // void
                mi.is_method = true;
                mi.is_static = true;
                mi.num_params = 0;
                methodTable_.insert("main", mi);
            }
            break;

        case VAR_DECL:
            // Only insert local var decls here; static var decls are handled
            // in MAINCLASS above.
            if (!node->is_static) {
                insertVarDecl(node);
            }
            break;

        case ASSIGN:
            // Record scope on the left-value for later name resolution
            if (node->children.size() > 0 && currentScope_) {
                node->children[0]->scope = currentScope_;
            }
            break;

        default:
            break;
    }

    // Recurse into children
    for (auto& child : node->children) {
        visit(child.get());
    }

    // After visiting MAINMETHOD children, insert implicit args into body scope
    if (node->node_type == MAINMETHOD) {
        // The body STATEMENT_LIST is the last (and only) child; its scope is
        // the innermost scope created during recursion.
        if (node->children.size() > 0) {
            ASTNode* body = node->children[0].get();
            SymbolInfo ai;
            ai.name = node->str_val;
            ai.type = STRING;
            ai.is_arg = true;
            ai.array_dim = 1;
            ai.stack_slot = nextStackSlot_++;
            if (body->scope) {
                body->scope->insert(node->str_val, ai);
            }
        }
    }

    // After visiting STATIC_METHOD_DECL children, insert formal params into body scope
    if (node->node_type == STATIC_METHOD_DECL && node->children.size() > 2) {
        ASTNode* body = node->children[2].get();  // StatementList
        ASTNode* fl = node->children[1].get();     // FormalList
        if (body->scope) {
            // Temporarily switch to body scope for insertion
            SymbolTable* saved = currentScope_;
            currentScope_ = body->scope;
            insertFormalParams(fl);
            currentScope_ = saved;
        }
    }

    // Set the scope on this node (for braced nodes, it's the scope we created)
    if (node->has_curly_braces && currentScope_) {
        node->scope = currentScope_;
    } else if (oldScope) {
        node->scope = oldScope;
    }

    currentScope_ = oldScope;
}

void SymbolTableBuilder::insertVarDecl(ASTNode* vd) {
    if (!vd || !currentScope_) return;

    DataType type = UNDEFINED;
    int dim = 0;
    if (vd->children.size() > 0) {
        type = resolveType(vd->children[0].get());
        dim = resolveDim(vd->children[0].get());
    }

    // First id is in str_val
    SymbolInfo vi;
    vi.name = vd->str_val;
    vi.type = type;
    vi.is_static = vd->is_static;
    vi.array_dim = dim;
    vi.stack_slot = nextStackSlot_++;
    currentScope_->insert(vd->str_val, vi);

    // Additional ids in ID_EXP_LIST children
    for (size_t i = 1; i < vd->children.size(); i++) {
        ASTNode* child = vd->children[i].get();
        if (child->node_type == ID_EXP_LIST) {
            SymbolInfo vi2;
            vi2.name = child->str_val;
            vi2.type = type;
            vi2.is_static = vd->is_static;
            vi2.array_dim = dim;
            vi2.stack_slot = nextStackSlot_++;
            currentScope_->insert(child->str_val, vi2);
        }
    }
}

void SymbolTableBuilder::insertFormalParams(ASTNode* fl) {
    if (!fl || !currentScope_) return;

    DataType type = UNDEFINED;
    int dim = 0;
    if (fl->children.size() > 0) {
        type = resolveType(fl->children[0].get());
        dim = resolveDim(fl->children[0].get());
    }

    SymbolInfo pi;
    pi.name = fl->str_val;
    pi.type = type;
    pi.is_arg = true;
    pi.array_dim = dim;
    pi.stack_slot = nextStackSlot_++;
    currentScope_->insert(fl->str_val, pi);

    // Cons tail: next FORMAL_LIST is child[1]
    if (fl->children.size() > 1) {
        insertFormalParams(fl->children[1].get());
    }
}

int SymbolTableBuilder::countFormalParams(ASTNode* fl) {
    if (!fl) return 0;
    int count = 1;
    if (fl->children.size() > 1) {
        count += countFormalParams(fl->children[1].get());
    }
    return count;
}
