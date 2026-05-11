// ir.cpp
#include "ir.h"
#include <algorithm>
#include <cstdio>
#include <functional>

// --- Constructor ---

IRGenerator::IRGenerator(ASTNode* ast, const MethodTable& methodTable)
    : root_(ast), methodTable_(methodTable) {}

// --- generate() ---

IRModule IRGenerator::generate() {
    if (!root_) return module_;

    ASTNode* mc = findMainClass();
    if (!mc) return module_;

    // Collect static var names
    ASTNode* svdl = findStaticVarDeclList();
    if (svdl) {
        for (auto& svd : svdl->children) {
            ASTNode* vd = svd->children[0].get();
            if (vd && vd->node_type == VAR_DECL) {
                // First variable
                module_.staticVars.push_back(vd->str_val);
                // Comma-separated variables are in ID_EXP_LIST children
                for (auto& child : vd->children) {
                    if (child->node_type == ID_EXP_LIST) {
                        module_.staticVars.push_back(child->str_val);
                    }
                }
            }
        }
    }

    // Generate static methods first
    ASTNode* smdl = findStaticMethodDeclList();
    if (smdl) {
        for (auto& smd : smdl->children) {
            if (smd->node_type == STATIC_METHOD_DECL) {
                DataType retType = UNDEFINED;
                if (!smd->children.empty()) {
                    retType = resolveType(smd->children[0].get());
                }
                generateMethod(smd.get(), smd->str_val, retType);
            }
        }
    }

    // Generate main method
    ASTNode* mm = findMainMethod();
    if (mm) {
        generateMethod(mm, "main", UNDEFINED);
    }

    return module_;
}

// --- resolveType() ---

DataType IRGenerator::resolveType(ASTNode* typeNode) {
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

// --- generateMethod() ---

void IRGenerator::generateMethod(ASTNode* methodNode, const std::string& name,
                                  DataType retType) {
    IRFunction func;
    func.name = name;
    func.returnType = retType;
    module_.functions.push_back(std::move(func));
    curFunc_ = &module_.functions.back();
    curFunc_->returnType = retType;

    // Create entry block
    newBlock("entry");
    curBlock_ = 0;
    curFunc_->numParams = 0;
    varMap_.clear();
    varTypeMap_.clear();

    // For main: inject argc, argv params and args = argv + 8
    if (name == "main") {
        int argcId = newSSA(INT, "argc");
        curFunc_->paramNames.push_back("argc");
        curFunc_->paramTypes.push_back(INT);
        curFunc_->numParams++;

        int argvId = newSSA(INT, "argv");
        curFunc_->paramNames.push_back("argv");
        curFunc_->paramTypes.push_back(INT);
        curFunc_->numParams++;

        varMap_["argc"] = argcId;
        varMap_["argv"] = argvId;

        // args = argv + 8
        int eightId = getIntConst(8);
        int argsId = newSSA(INT, "args");
        {
            IRInstr addInst;
            addInst.op = ADD;
            addInst.dst = argsId;
            addInst.operands = {argvId, eightId};
            addInst.label = "args";
            addInst.imm = 8;
            addInst.phiBlocks.clear();
            addInst.trueBlock = -1;
            addInst.falseBlock = -1;
            addInst.targetBlock = -1;
            addInstr(addInst);
        }
        varMap_["args"] = argsId;
        varTypeMap_["args"] = STRING;

        // Emit STORE_STATIC for static var initializers
        ASTNode* svdl = findStaticVarDeclList();
        if (svdl) {
            for (auto& svd : svdl->children) {
                if (svd->node_type == STATIC_VAR_DECL) {
                    ASTNode* vd = svd->children[0].get();
                    if (!vd || vd->node_type != VAR_DECL) continue;

                    // Record static var type so isStringExpr() can distinguish String vs int
                    varTypeMap_[vd->str_val] = resolveType(vd->children[0].get());

                    // Initialize the first variable
                    {
                        ASTNode* initNode = nullptr;
                        for (auto& child : vd->children) {
                            if (child->node_type == INIT) {
                                initNode = child.get();
                                break;
                            }
                        }
                        if (initNode && !initNode->children.empty()) {
                            int valId = genExpression(initNode->children[0].get());
                            IRInstr st;
                            st.op = STORE_STATIC;
                            st.operands = {valId};
                            st.label = vd->str_val;
                            st.dst = -1;
                            st.imm = 0;
                            st.phiBlocks.clear();
                            st.trueBlock = -1;
                            st.falseBlock = -1;
                            st.targetBlock = -1;
                            addInstr(st);
                        }
                    }

                    // Initialize comma-separated variables
                    for (auto& child : vd->children) {
                        if (child->node_type == ID_EXP_LIST) {
                            // Record type for each comma-separated static var
                            varTypeMap_[child->str_val] = resolveType(vd->children[0].get());
                            ASTNode* initNode = nullptr;
                            for (auto& c2 : child->children) {
                                if (c2->node_type == INIT) {
                                    initNode = c2.get();
                                    break;
                                }
                            }
                            if (initNode && !initNode->children.empty()) {
                                int valId = genExpression(initNode->children[0].get());
                                IRInstr st;
                                st.op = STORE_STATIC;
                                st.operands = {valId};
                                st.label = child->str_val;
                                st.dst = -1;
                                st.imm = 0;
                                st.phiBlocks.clear();
                                st.trueBlock = -1;
                                st.falseBlock = -1;
                                st.targetBlock = -1;
                                addInstr(st);
                            }
                        }
                    }
                }
            }
        }
    } else {
        // Generate parameters from FormalList
        // STATIC_METHOD_DECL: [ReturnType, FormalList?, StatementList]
        if (methodNode->children.size() > 2) {
            ASTNode* fl = methodNode->children[1].get();
            // Collect params from cons-list, then reverse for declaration order
            struct ParamInfo { std::string name; DataType type; };
            std::vector<ParamInfo> params;
            std::function<void(ASTNode*)> collectFormals = [&](ASTNode* f) {
                if (!f) return;
                DataType paramType = resolveType(f->children[0].get());
                params.push_back({f->str_val, paramType});
                if (f->children.size() > 1) {
                    collectFormals(f->children[1].get());
                }
            };
            collectFormals(fl);
            std::reverse(params.begin(), params.end());
            for (auto& pi : params) {
                curFunc_->paramNames.push_back(pi.name);
                curFunc_->paramTypes.push_back(pi.type);
                curFunc_->numParams++;
                int pId = newSSA(pi.type, pi.name);
                varMap_[pi.name] = pId;
            }
        }
    }

    // Generate body (StatementList)
    ASTNode* stmtList = nullptr;
    if (name == "main") {
        if (!methodNode->children.empty()) {
            stmtList = methodNode->children[0].get();
        }
    } else {
        if (methodNode->children.size() > 2) {
            stmtList = methodNode->children[2].get();
        } else if (methodNode->children.size() > 1) {
            stmtList = methodNode->children[1].get();
        }
    }

    if (stmtList) {
        genStatements(stmtList);
    }

    // For main: append RETURN_VAL 0
    if (name == "main") {
        int zeroId = getIntConst(0);
        {
            IRInstr ret;
            ret.op = RETURN_VAL;
            ret.operands = {zeroId};
            ret.dst = -1;
            ret.imm = 0;
            ret.label.clear();
            ret.phiBlocks.clear();
            ret.trueBlock = -1;
            ret.falseBlock = -1;
            ret.targetBlock = -1;
            addInstr(ret);
        }
    }
}

// --- genStatements() ---

void IRGenerator::genStatements(ASTNode* stmtList) {
    if (!stmtList) return;
    for (auto& child : stmtList->children) {
        genStatement(child.get());
    }
}

void IRGenerator::genStatement(ASTNode* stmt) {
    if (!stmt) return;

    switch (stmt->node_type) {
        case STATEMENT: {
            if (!stmt->children.empty()) {
                genStatements(stmt->children[0].get());
            }
            break;
        }
        case IF:
            genIf(stmt);
            break;
        case WHILE:
            genWhile(stmt);
            break;
        case ASSIGN:
            genAssign(stmt);
            break;
        case RETURN:
            genReturn(stmt);
            break;
        case PRINT: {
            int val = genExpression(stmt->children[0].get());
            bool isStr = isStringExpr(stmt->children[0].get());
            {
                IRInstr instr;
                instr.op = isStr ? PRINT_STR : PRINT_INT;
                instr.operands = {val};
                instr.dst = -1;
                instr.imm = 0;
                instr.phiBlocks.clear();
                instr.trueBlock = -1;
                instr.falseBlock = -1;
                instr.targetBlock = -1;
                instr.label.clear();
                addInstr(instr);
            }
            break;
        }
        case PRINTLN: {
            int val = genExpression(stmt->children[0].get());
            bool isStr = isStringExpr(stmt->children[0].get());
            {
                IRInstr instr;
                instr.op = isStr ? PRINT_STR : PRINT_INT;
                instr.operands = {val};
                instr.dst = -1;
                instr.imm = 0;
                instr.phiBlocks.clear();
                instr.trueBlock = -1;
                instr.falseBlock = -1;
                instr.targetBlock = -1;
                instr.label.clear();
                addInstr(instr);
            }
            {
                IRInstr nl;
                nl.op = PRINT_NEWLINE;
                nl.dst = -1;
                nl.operands.clear();
                nl.imm = 0;
                nl.phiBlocks.clear();
                nl.trueBlock = -1;
                nl.falseBlock = -1;
                nl.targetBlock = -1;
                nl.label.clear();
                addInstr(nl);
            }
            break;
        }
        case STATEMENT_METHOD_CALL: {
            genExpression(stmt->children[0].get());
            break;
        }
        case VAR_DECL: {
            DataType varType = resolveType(stmt->children[0].get());

            bool firstInitialized = false;
            if (stmt->children.size() > 1 && stmt->children[1]->node_type == INIT
                && !stmt->children[1]->children.empty()) {
                int val = genExpression(stmt->children[1]->children[0].get());
                writeVar(stmt->str_val, val);
                varTypeMap_[stmt->str_val] = varType;
                firstInitialized = true;
            } else {
                int defId = (varType == BOOLEAN) ? getBoolConst(false) : getIntConst(0);
                writeVar(stmt->str_val, defId);
                varTypeMap_[stmt->str_val] = varType;
            }

            for (size_t i = (firstInitialized ? 2 : 1); i < stmt->children.size(); i++) {
                if (stmt->children[i]->node_type == ID_EXP_LIST) {
                    ASTNode* idel = stmt->children[i].get();
                    if (!idel->children.empty() && idel->children[0]->node_type == INIT
                        && !idel->children[0]->children.empty()) {
                        int val = genExpression(idel->children[0]->children[0].get());
                        writeVar(idel->str_val, val);
                        varTypeMap_[idel->str_val] = varType;
                    } else {
                        int defId = (varType == BOOLEAN) ? getBoolConst(false) : getIntConst(0);
                        writeVar(idel->str_val, defId);
                        varTypeMap_[idel->str_val] = varType;
                    }
                }
            }
            break;
        }
        default:
            break;
    }
}

// --- genIf() ---

void IRGenerator::genIf(ASTNode* ifNode) {
    if (!ifNode || ifNode->children.size() < 3) return;

    // Snapshot varMap before branches
    savedVarMap_ = varMap_;
    savedVarTypeMap_ = varTypeMap_;

    // Create blocks -- use IDs only to avoid stale pointers
    newBlock("if_then");
    newBlock("if_else");
    newBlock("if_merge");
    int thenId = (int)curFunc_->blocks.size() - 3;
    int elseId = thenId + 1;
    int mergeId = thenId + 2;

    // Evaluate condition in current block
    int cond = genExpression(ifNode->children[0].get());

    // Track block that emitted CBRANCH
    int preThenBlock = curBlock_;

    // Emit CBRANCH
    {
        IRInstr cb;
        cb.op = CBRANCH;
        cb.operands = {cond};
        cb.dst = -1;
        cb.imm = 0;
        cb.trueBlock = thenId;
        cb.falseBlock = elseId;
        cb.targetBlock = -1;
        cb.phiBlocks.clear();
        cb.label.clear();
        addInstr(cb);
    }

    // Generate then branch
    curBlock_ = thenId;
    genStatement(ifNode->children[1].get());

    // If then branch doesn't end with return, add BRANCH to merge
    bool thenReturns = (curBlock_ < (int)curFunc_->blocks.size()
                        && !curFunc_->blocks[curBlock_].instrs.empty()
                        && curFunc_->blocks[curBlock_].instrs.back().op == RETURN_VAL);
    int thenEndBlock = curBlock_;
    if (!thenReturns) {
        IRInstr br;
        br.op = BRANCH;
        br.targetBlock = mergeId;
        br.dst = -1;
        br.operands.clear();
        br.imm = 0;
        br.phiBlocks.clear();
        br.trueBlock = -1;
        br.falseBlock = -1;
        br.label.clear();
        addInstr(br);
    }
    thenEndBlock = curBlock_;

    // Generate else branch
    varMap_ = savedVarMap_;
    varTypeMap_ = savedVarTypeMap_;
    curBlock_ = elseId;
    genStatement(ifNode->children[2].get());

    bool elseReturns = (curBlock_ < (int)curFunc_->blocks.size()
                        && !curFunc_->blocks[curBlock_].instrs.empty()
                        && curFunc_->blocks[curBlock_].instrs.back().op == RETURN_VAL);
    int elseEndBlock = curBlock_;
    if (!elseReturns) {
        IRInstr br;
        br.op = BRANCH;
        br.targetBlock = mergeId;
        br.dst = -1;
        br.operands.clear();
        br.imm = 0;
        br.phiBlocks.clear();
        br.trueBlock = -1;
        br.falseBlock = -1;
        br.label.clear();
        addInstr(br);
    }
    elseEndBlock = curBlock_;

    // Update predecessors/successors using IDs
    curFunc_->blocks[mergeId].preds.clear();
    if (!thenReturns) {
        curFunc_->blocks[mergeId].preds.push_back(thenEndBlock);
        curFunc_->blocks[thenEndBlock].succs.push_back(mergeId);
    }
    if (!elseReturns) {
        curFunc_->blocks[mergeId].preds.push_back(elseEndBlock);
        curFunc_->blocks[elseEndBlock].succs.push_back(mergeId);
    }
    curFunc_->blocks[preThenBlock].succs.push_back(thenId);
    curFunc_->blocks[preThenBlock].succs.push_back(elseId);

    // Emit PHI for variables that have different values in then/else
    emitPhiMerge(thenEndBlock, elseEndBlock, mergeId);

    // Switch to merge block
    curBlock_ = mergeId;
}

// --- genWhile() ---

void IRGenerator::genWhile(ASTNode* whileNode) {
    if (!whileNode || whileNode->children.size() < 2) return;

    // Pre-pass: collect all names written in the body
    std::vector<std::string> writtenNames = collectWrittenNames(whileNode->children[1].get());

    // Save varMap before loop
    std::unordered_map<std::string, int> preLoopVarMap = varMap_;

    // Track the block that will branch to header
    int preLoopBlock = curBlock_;

    // Create blocks -- use IDs only to avoid stale pointers
    newBlock("while_header");
    newBlock("while_body");
    newBlock("while_exit");
    int headerId = (int)curFunc_->blocks.size() - 3;
    int bodyId = headerId + 1;
    int exitId = headerId + 2;

    // Emit BRANCH to header
    {
        IRInstr br;
        br.op = BRANCH;
        br.targetBlock = headerId;
        br.dst = -1;
        br.operands.clear();
        br.imm = 0;
        br.phiBlocks.clear();
        br.trueBlock = -1;
        br.falseBlock = -1;
        br.label.clear();
        addInstr(br);
    }

    // Update predecessor
    curFunc_->blocks[headerId].preds.push_back(preLoopBlock);
    curFunc_->blocks[preLoopBlock].succs.push_back(headerId);

    // Switch to header block
    curBlock_ = headerId;

    // Emit PHI nodes for variables written in the loop.
    // Store (phiInstrIndex, name) so we can back-patch the body-edge operand after the body is generated.
    struct PhiEntry { int instrIdx; std::string name; };
    std::vector<PhiEntry> phiEntries;

    for (auto& name : writtenNames) {
        auto curIt = varMap_.find(name);
        auto preIt = preLoopVarMap.find(name);
        if (curIt != varMap_.end()) {
            int phiId = newSSA(INT, name);

            IRInstr phi;
            phi.op = PHI;
            phi.dst = phiId;
            phi.label = name;
            phi.operands.clear();
            phi.phiBlocks.clear();
            phi.imm = 0;
            phi.trueBlock = -1;
            phi.falseBlock = -1;
            phi.targetBlock = -1;

            if (preIt != preLoopVarMap.end()) {
                phi.operands.push_back(preIt->second);
                phi.phiBlocks.push_back(preLoopBlock);
            }
            // Body-edge operand will be back-patched after body generation.
            phi.operands.push_back(-1); // placeholder
            phi.phiBlocks.push_back(bodyId);

            int instrIdx = (int)curFunc_->blocks[headerId].instrs.size();
            addInstr(phi);
            varMap_[name] = phiId;
            phiEntries.push_back({instrIdx, name});
        }
    }

    // Evaluate condition in header
    int cond = genExpression(whileNode->children[0].get());

    // CBRANCH: cond -> body / exit
    {
        IRInstr cbranch;
        cbranch.op = CBRANCH;
        cbranch.operands = {cond};
        cbranch.dst = -1;
        cbranch.imm = 0;
        cbranch.trueBlock = bodyId;
        cbranch.falseBlock = exitId;
        cbranch.targetBlock = -1;
        cbranch.phiBlocks.clear();
        cbranch.label.clear();
        addInstr(cbranch);
    }

    // Generate body
    curBlock_ = bodyId;
    genStatement(whileNode->children[1].get());

    // Back-patch PHI body-edge operands with values produced in the body.
    // Record where the body actually ends (may differ from bodyId if body contains control flow).
    int bodyEndBlock = curBlock_;
    for (auto& pe : phiEntries) {
        auto& phi = curFunc_->blocks[headerId].instrs[pe.instrIdx];
        // Find the body-edge index (the operand whose phiBlocks entry == bodyId)
        for (size_t i = 0; i < phi.phiBlocks.size(); i++) {
            if (phi.phiBlocks[i] == bodyId) {
                auto it = varMap_.find(pe.name);
                if (it != varMap_.end()) {
                    phi.operands[i] = it->second;
                }
                // Update phiBlocks to point to the actual block emitting the back-edge,
                // so that emitPhiMoves() matches the predecessor correctly.
                phi.phiBlocks[i] = bodyEndBlock;
                break;
            }
        }
    }

    // Back-edge: BRANCH to header
    {
        IRInstr backEdge;
        backEdge.op = BRANCH;
        backEdge.targetBlock = headerId;
        backEdge.dst = -1;
        backEdge.operands.clear();
        backEdge.imm = 0;
        backEdge.phiBlocks.clear();
        backEdge.trueBlock = -1;
        backEdge.falseBlock = -1;
        backEdge.label.clear();
        addInstr(backEdge);
    }

    // Update predecessors/successors using IDs
    curFunc_->blocks[headerId].preds.push_back(bodyEndBlock);
    curFunc_->blocks[bodyEndBlock].succs.push_back(headerId);
    curFunc_->blocks[exitId].preds.push_back(headerId);
    curFunc_->blocks[headerId].succs.push_back(exitId);

    // Switch to exit block
    curBlock_ = exitId;
}

// --- genAssign() ---

void IRGenerator::genAssign(ASTNode* assign) {
    if (!assign || assign->children.size() < 2) return;

    ASTNode* lv = assign->children[0].get();
    int valId = genExpression(assign->children[1].get());

    switch (lv->node_type) {
        case LEFTVALUE_ID: {
            writeVar(lv->str_val, valId);
            break;
        }
        case LEFTVALUE_ONE_ARR: {
            int idx = genExpression(lv->children[0].get());
            int baseId = readVar(lv->str_val);
            {
                IRInstr st;
                st.op = ARRAY_STORE;
                st.operands = {baseId, idx, valId};
                st.dst = -1;
                st.imm = 0;
                st.phiBlocks.clear();
                st.trueBlock = -1;
                st.falseBlock = -1;
                st.targetBlock = -1;
                st.label.clear();
                addInstr(st);
            }
            break;
        }
        case LEFTVALUE_TWO_ARR: {
            int idx1 = genExpression(lv->children[0].get());
            int idx2 = genExpression(lv->children[1].get());
            int baseId = readVar(lv->str_val);
            int rowPtr = newSSA(INT, lv->str_val + "_row");
            {
                IRInstr ld;
                ld.op = ARRAY_LOAD;
                ld.operands = {baseId, idx1};
                ld.dst = rowPtr;
                ld.imm = 0;
                ld.phiBlocks.clear();
                ld.trueBlock = -1;
                ld.falseBlock = -1;
                ld.targetBlock = -1;
                ld.label.clear();
                addInstr(ld);
            }
            {
                IRInstr st;
                st.op = ARRAY_STORE;
                st.operands = {rowPtr, idx2, valId};
                st.dst = -1;
                st.imm = 0;
                st.phiBlocks.clear();
                st.trueBlock = -1;
                st.falseBlock = -1;
                st.targetBlock = -1;
                st.label.clear();
                addInstr(st);
            }
            break;
        }
        default:
            break;
    }
}

// --- genReturn() ---

void IRGenerator::genReturn(ASTNode* retNode) {
    if (!retNode) return;

    IRInstr ret;
    ret.op = RETURN_VAL;
    ret.dst = -1;
    ret.imm = 0;
    ret.phiBlocks.clear();
    ret.trueBlock = -1;
    ret.falseBlock = -1;
    ret.targetBlock = -1;
    ret.label.clear();

    if (!retNode->children.empty()) {
        int val = genExpression(retNode->children[0].get());
        ret.operands = {val};
    }

    addInstr(ret);
}

// --- genExpression() ---

int IRGenerator::genExpression(ASTNode* expr) {
    if (!expr) return getIntConst(0);

    ASTNode* node = unwrapExp(expr);
    if (!node) return getIntConst(0);

    // All expression types go through genPrimary
    return genPrimary(node);
}

// --- genPrimary() ---

int IRGenerator::genPrimary(ASTNode* node) {
    if (!node) return getIntConst(0);

    switch (node->node_type) {
        case EXP_TYPE: {
            if (node->data_type == INT) {
                return getIntConst(node->int_val);
            } else if (node->data_type == BOOLEAN) {
                return getBoolConst(node->bool_val);
            } else if (node->data_type == STRING) {
                std::string text = node->str_val;
                if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
                    text = text.substr(1, text.size() - 2);
                }
                return getStrConst(text);
            }
            return getIntConst(0);
        }

        case EXP_LEFT: {
            if (node->children.empty()) return getIntConst(0);
            ASTNode* lv = node->children[0].get();
            switch (lv->node_type) {
                case LEFTVALUE_ID:
                    return readVar(lv->str_val);
                case LEFTVALUE_ONE_ARR: {
                    int base = readVar(lv->str_val);
                    int idx = genExpression(lv->children[0].get());
                    int res = newSSA(INT, lv->str_val + "_load");
                    {
                        IRInstr ld;
                        ld.op = ARRAY_LOAD;
                        ld.operands = {base, idx};
                        ld.dst = res;
                        ld.imm = 0;
                        ld.phiBlocks.clear();
                        ld.trueBlock = -1;
                        ld.falseBlock = -1;
                        ld.targetBlock = -1;
                        ld.label.clear();
                        addInstr(ld);
                    }
                    return res;
                }
                case LEFTVALUE_TWO_ARR: {
                    int base = readVar(lv->str_val);
                    int idx1 = genExpression(lv->children[0].get());
                    int idx2 = genExpression(lv->children[1].get());
                    int rowPtr = newSSA(INT, lv->str_val + "_row");
                    {
                        IRInstr ld;
                        ld.op = ARRAY_LOAD;
                        ld.operands = {base, idx1};
                        ld.dst = rowPtr;
                        ld.imm = 0;
                        ld.phiBlocks.clear();
                        ld.trueBlock = -1;
                        ld.falseBlock = -1;
                        ld.targetBlock = -1;
                        ld.label.clear();
                        addInstr(ld);
                    }
                    int res = newSSA(INT, lv->str_val + "_load");
                    {
                        IRInstr ld2;
                        ld2.op = ARRAY_LOAD;
                        ld2.operands = {rowPtr, idx2};
                        ld2.dst = res;
                        ld2.imm = 0;
                        ld2.phiBlocks.clear();
                        ld2.trueBlock = -1;
                        ld2.falseBlock = -1;
                        ld2.targetBlock = -1;
                        ld2.label.clear();
                        addInstr(ld2);
                    }
                    return res;
                }
                default:
                    break;
            }
            return getIntConst(0);
        }

        case EXP_PLUS: {
            if (node->children.size() < 2) return getIntConst(0);
            int left = genExpression(node->children[0].get());
            int right = genExpression(node->children[1].get());

            bool isStringConcat = isStringExpr(node->children[0].get());

            if (isStringConcat) {
                {
                    IRInstr p1;
                    p1.op = PARAM;
                    p1.operands = {left};
                    p1.imm = 0;
                    p1.dst = -1;
                    p1.phiBlocks.clear();
                    p1.trueBlock = -1;
                    p1.falseBlock = -1;
                    p1.targetBlock = -1;
                    p1.label.clear();
                    addInstr(p1);
                }
                {
                    IRInstr p2;
                    p2.op = PARAM;
                    p2.operands = {right};
                    p2.imm = 1;
                    p2.dst = -1;
                    p2.phiBlocks.clear();
                    p2.trueBlock = -1;
                    p2.falseBlock = -1;
                    p2.targetBlock = -1;
                    p2.label.clear();
                    addInstr(p2);
                }
                int res = newSSA(INT, "str_concat");
                {
                    IRInstr call;
                    call.op = CALL;
                    call.label = "__str_concat";
                    call.dst = res;
                    call.operands = {left, right};
                    call.imm = 0;
                    call.phiBlocks.clear();
                    call.trueBlock = -1;
                    call.falseBlock = -1;
                    call.targetBlock = -1;
                    addInstr(call);
                }
                return res;
            } else {
                int res = newSSA(INT, "add");
                {
                    IRInstr add;
                    add.op = ADD;
                    add.operands = {left, right};
                    add.dst = res;
                    add.imm = 0;
                    add.phiBlocks.clear();
                    add.trueBlock = -1;
                    add.falseBlock = -1;
                    add.targetBlock = -1;
                    add.label.clear();
                    addInstr(add);
                }
                return res;
            }
        }

        case EXP_OPERATION: {
            if (node->children.size() < 2) return getIntConst(0);
            int left = genExpression(node->children[0].get());
            int right = genExpression(node->children[1].get());
            IROpcode opcode = ADD;
            if (node->str_val == "-") opcode = SUB;
            else if (node->str_val == "*") opcode = MUL;
            else if (node->str_val == "/") opcode = DIV;

            int res = newSSA(INT, node->str_val);
            {
                IRInstr instr;
                instr.op = opcode;
                instr.operands = {left, right};
                instr.dst = res;
                instr.imm = 0;
                instr.phiBlocks.clear();
                instr.trueBlock = -1;
                instr.falseBlock = -1;
                instr.targetBlock = -1;
                instr.label.clear();
                addInstr(instr);
            }
            return res;
        }

        case EXP_OPERATION_COMP: {
            if (node->children.size() < 2) return getIntConst(0);
            int left = genExpression(node->children[0].get());
            int right = genExpression(node->children[1].get());
            IROpcode opcode = CMP_LT;
            if (node->str_val == ">") opcode = CMP_GT;
            else if (node->str_val == "<=") opcode = CMP_LE;
            else if (node->str_val == ">=") opcode = CMP_GE;

            int res = newSSA(BOOLEAN, "cmp");
            {
                IRInstr instr;
                instr.op = opcode;
                instr.operands = {left, right};
                instr.dst = res;
                instr.imm = 0;
                instr.phiBlocks.clear();
                instr.trueBlock = -1;
                instr.falseBlock = -1;
                instr.targetBlock = -1;
                instr.label.clear();
                addInstr(instr);
            }
            return res;
        }

        case EXP_COMP: {
            if (node->children.size() < 2) return getIntConst(0);
            int left = genExpression(node->children[0].get());
            int right = genExpression(node->children[1].get());
            IROpcode opcode = (node->str_val == "==") ? CMP_EQ : CMP_NE;

            int res = newSSA(BOOLEAN, "cmp");
            {
                IRInstr instr;
                instr.op = opcode;
                instr.operands = {left, right};
                instr.dst = res;
                instr.imm = 0;
                instr.phiBlocks.clear();
                instr.trueBlock = -1;
                instr.falseBlock = -1;
                instr.targetBlock = -1;
                instr.label.clear();
                addInstr(instr);
            }
            return res;
        }

        case EXP_LOGIC: {
            if (node->children.size() < 2) return getIntConst(0);
            int left = genExpression(node->children[0].get());
            int right = genExpression(node->children[1].get());
            IROpcode opcode = (node->str_val == "&&") ? AND : OR;

            int res = newSSA(BOOLEAN, "logic");
            {
                IRInstr instr;
                instr.op = opcode;
                instr.operands = {left, right};
                instr.dst = res;
                instr.imm = 0;
                instr.phiBlocks.clear();
                instr.trueBlock = -1;
                instr.falseBlock = -1;
                instr.targetBlock = -1;
                instr.label.clear();
                addInstr(instr);
            }
            return res;
        }

        case EXP_LOGIC_NOT: {
            if (node->children.empty()) return getIntConst(0);
            int op = genExpression(node->children[0].get());
            int res = newSSA(BOOLEAN, "not");
            {
                IRInstr instr;
                instr.op = NOT;
                instr.operands = {op};
                instr.dst = res;
                instr.imm = 0;
                instr.phiBlocks.clear();
                instr.trueBlock = -1;
                instr.falseBlock = -1;
                instr.targetBlock = -1;
                instr.label.clear();
                addInstr(instr);
            }
            return res;
        }

        case EXP_NEG: {
            if (node->children.empty()) return getIntConst(0);
            int op = genExpression(node->children[0].get());
            int res = newSSA(INT, "neg");
            {
                IRInstr instr;
                instr.op = NEG;
                instr.operands = {op};
                instr.dst = res;
                instr.imm = 0;
                instr.phiBlocks.clear();
                instr.trueBlock = -1;
                instr.falseBlock = -1;
                instr.targetBlock = -1;
                instr.label.clear();
                addInstr(instr);
            }
            return res;
        }

        case EXP_POS: {
            if (node->children.empty()) return getIntConst(0);
            return genExpression(node->children[0].get());
        }

        case EXP_ONE_ARR: {
            if (node->children.size() < 2) return getIntConst(0);
            int size = genExpression(node->children[1].get());
            int res = newSSA(INT, "array");
            {
                IRInstr alloc;
                alloc.op = ALLOC_ARRAY;
                alloc.operands = {size};
                alloc.dst = res;
                alloc.imm = 0;
                alloc.phiBlocks.clear();
                alloc.trueBlock = -1;
                alloc.falseBlock = -1;
                alloc.targetBlock = -1;
                alloc.label.clear();
                addInstr(alloc);
            }
            return res;
        }

        case EXP_TWO_ARR: {
            if (node->children.size() < 3) return getIntConst(0);
            int rows = genExpression(node->children[1].get());
            int cols = genExpression(node->children[2].get());

            int arrId = newSSA(INT, "array2d");
            {
                IRInstr alloc;
                alloc.op = ALLOC_ARRAY;
                alloc.operands = {rows};
                alloc.dst = arrId;
                alloc.imm = 0;
                alloc.phiBlocks.clear();
                alloc.trueBlock = -1;
                alloc.falseBlock = -1;
                alloc.targetBlock = -1;
                alloc.label.clear();
                addInstr(alloc);
            }

            int zeroId = getIntConst(0);
            int oneId = getIntConst(1);
            int iId = newSSA(INT, "i");
            {
                IRInstr copy;
                copy.op = COPY;
                copy.operands = {zeroId};
                copy.dst = iId;
                copy.imm = 0;
                copy.phiBlocks.clear();
                copy.trueBlock = -1;
                copy.falseBlock = -1;
                copy.targetBlock = -1;
                copy.label.clear();
                addInstr(copy);
            }
            writeVar("__loop_i", iId);

            int preLoopBlock = curBlock_;
            // Create blocks using IDs
            newBlock("arr2d_header");
            newBlock("arr2d_body");
            newBlock("arr2d_exit");
            int loopHeaderId = (int)curFunc_->blocks.size() - 3;
            int loopBodyId = loopHeaderId + 1;
            int loopExitId = loopHeaderId + 2;

            {
                IRInstr br;
                br.op = BRANCH;
                br.targetBlock = loopHeaderId;
                br.dst = -1;
                br.operands.clear();
                br.imm = 0;
                br.phiBlocks.clear();
                br.trueBlock = -1;
                br.falseBlock = -1;
                br.label.clear();
                addInstr(br);
            }
            curFunc_->blocks[loopHeaderId].preds.push_back(preLoopBlock);
            curFunc_->blocks[preLoopBlock].succs.push_back(loopHeaderId);

            curBlock_ = loopHeaderId;
            int iPhi = newSSA(INT, "i");
            {
                IRInstr phi;
                phi.op = PHI;
                phi.dst = iPhi;
                phi.label = "i";
                phi.operands = {iId, 0};
                phi.phiBlocks = {preLoopBlock, loopBodyId};
                phi.imm = 0;
                phi.trueBlock = -1;
                phi.falseBlock = -1;
                phi.targetBlock = -1;
                addInstr(phi);
            }
            writeVar("__loop_i", iPhi);

            int cmpId = newSSA(BOOLEAN, "cmp");
            {
                IRInstr cmp;
                cmp.op = CMP_LT;
                cmp.operands = {iPhi, rows};
                cmp.dst = cmpId;
                cmp.imm = 0;
                cmp.phiBlocks.clear();
                cmp.trueBlock = -1;
                cmp.falseBlock = -1;
                cmp.targetBlock = -1;
                cmp.label.clear();
                addInstr(cmp);
            }
            {
                IRInstr cb;
                cb.op = CBRANCH;
                cb.operands = {cmpId};
                cb.dst = -1;
                cb.imm = 0;
                cb.trueBlock = loopBodyId;
                cb.falseBlock = loopExitId;
                cb.targetBlock = -1;
                cb.phiBlocks.clear();
                cb.label.clear();
                addInstr(cb);
            }

            curBlock_ = loopBodyId;
            int rowId = newSSA(INT, "row");
            {
                IRInstr alloc;
                alloc.op = ALLOC_ARRAY;
                alloc.operands = {cols};
                alloc.dst = rowId;
                alloc.imm = 0;
                alloc.phiBlocks.clear();
                alloc.trueBlock = -1;
                alloc.falseBlock = -1;
                alloc.targetBlock = -1;
                alloc.label.clear();
                addInstr(alloc);
            }
            {
                IRInstr st;
                st.op = ARRAY_STORE;
                st.operands = {arrId, iPhi, rowId};
                st.dst = -1;
                st.imm = 0;
                st.phiBlocks.clear();
                st.trueBlock = -1;
                st.falseBlock = -1;
                st.targetBlock = -1;
                st.label.clear();
                addInstr(st);
            }
            int bodyEndBlock = curBlock_;
            int iInc = newSSA(INT, "i");
            {
                IRInstr add;
                add.op = ADD;
                add.operands = {iPhi, oneId};
                add.dst = iInc;
                add.imm = 0;
                add.phiBlocks.clear();
                add.trueBlock = -1;
                add.falseBlock = -1;
                add.targetBlock = -1;
                add.label.clear();
                addInstr(add);
            }
            writeVar("__loop_i", iInc);
            {
                IRInstr br;
                br.op = BRANCH;
                br.targetBlock = loopHeaderId;
                br.dst = -1;
                br.operands.clear();
                br.imm = 0;
                br.phiBlocks.clear();
                br.trueBlock = -1;
                br.falseBlock = -1;
                br.label.clear();
                addInstr(br);
            }

            // Fix PHI back-edge operand
            for (auto& instr : curFunc_->blocks[loopHeaderId].instrs) {
                if (instr.op == PHI && instr.dst == iPhi) {
                    if (instr.operands.size() > 1) {
                        instr.operands[1] = iInc;
                        instr.phiBlocks[1] = bodyEndBlock;
                    }
                }
            }

            curFunc_->blocks[bodyEndBlock].succs.push_back(loopHeaderId);
            curFunc_->blocks[loopHeaderId].preds.push_back(bodyEndBlock);

            curBlock_ = loopExitId;
            curFunc_->blocks[loopExitId].preds.push_back(curBlock_);

            return arrId;
        }

        case EXP_LENGTH: {
            if (node->children.empty()) return getIntConst(0);
            ASTNode* lv = node->children[0].get();
            int baseId;
            if (lv->node_type == LEFTVALUE_ID) {
                baseId = readVar(lv->str_val);
            } else if (lv->node_type == LEFTVALUE_ONE_ARR) {
                int arrBase = readVar(lv->str_val);
                int idx = genExpression(lv->children[0].get());
                baseId = newSSA(INT, lv->str_val + "_row");
                {
                    IRInstr ld;
                    ld.op = ARRAY_LOAD;
                    ld.operands = {arrBase, idx};
                    ld.dst = baseId;
                    ld.imm = 0;
                    ld.phiBlocks.clear();
                    ld.trueBlock = -1;
                    ld.falseBlock = -1;
                    ld.targetBlock = -1;
                    ld.label.clear();
                    addInstr(ld);
                }
            } else if (lv->node_type == LEFTVALUE_TWO_ARR) {
                int arrBase = readVar(lv->str_val);
                int idx1 = genExpression(lv->children[0].get());
                int idx2 = genExpression(lv->children[1].get());
                (void)idx2;
                baseId = newSSA(INT, lv->str_val + "_load");
                {
                    IRInstr ld;
                    ld.op = ARRAY_LOAD;
                    ld.operands = {arrBase, idx1};
                    ld.dst = baseId;
                    ld.imm = 0;
                    ld.phiBlocks.clear();
                    ld.trueBlock = -1;
                    ld.falseBlock = -1;
                    ld.targetBlock = -1;
                    ld.label.clear();
                    addInstr(ld);
                }
            } else {
                return getIntConst(0);
            }
            int res = newSSA(INT, "length");
            {
                IRInstr len;
                len.op = ARRAY_LENGTH;
                len.operands = {baseId};
                len.dst = res;
                len.imm = 0;
                len.phiBlocks.clear();
                len.trueBlock = -1;
                len.falseBlock = -1;
                len.targetBlock = -1;
                len.label.clear();
                addInstr(len);
            }
            return res;
        }

        case EXP_METHOD_CALL: {
            if (node->children.empty()) return getIntConst(0);
            ASTNode* inner = node->children[0].get();
            if (inner->node_type == PARSE_INT) {
                if (!inner->children.empty()) {
                    int arg = genExpression(inner->children[0].get());
                    {
                        IRInstr p;
                        p.op = PARAM;
                        p.operands = {arg};
                        p.imm = 0;
                        p.dst = -1;
                        p.phiBlocks.clear();
                        p.trueBlock = -1;
                        p.falseBlock = -1;
                        p.targetBlock = -1;
                        p.label.clear();
                        addInstr(p);
                    }
                    int res = newSSA(INT, "parseint");
                    {
                        IRInstr call;
                        call.op = CALL;
                        call.label = "atoi";
                        call.dst = res;
                        call.operands = {arg};
                        call.imm = 0;
                        call.phiBlocks.clear();
                        call.trueBlock = -1;
                        call.falseBlock = -1;
                        call.targetBlock = -1;
                        addInstr(call);
                    }
                    return res;
                }
            } else if (inner->node_type == METHOD_CALL) {
                if (!inner->children.empty()) {
                    ASTNode* cel = inner->children[0].get();
                    if (cel && cel->node_type == COMMA_EXP_LIST) {
                        // Evaluate all arguments first, then emit PARAMs
                        std::vector<int> argVals;
                        for (auto& arg : cel->children) {
                            argVals.push_back(genExpression(arg.get()));
                        }
                        for (int ai = 0; ai < (int)argVals.size(); ai++) {
                            {
                                IRInstr p;
                                p.op = PARAM;
                                p.operands = {argVals[ai]};
                                p.imm = ai;
                                p.dst = -1;
                                p.phiBlocks.clear();
                                p.trueBlock = -1;
                                p.falseBlock = -1;
                                p.targetBlock = -1;
                                p.label.clear();
                                addInstr(p);
                            }
                        }
                    }
                }
                int res = newSSA(INT, inner->str_val + "_result");
                {
                    IRInstr call;
                    call.op = CALL;
                    call.label = inner->str_val;
                    call.dst = res;
                    call.operands.clear();
                    call.imm = 0;
                    call.phiBlocks.clear();
                    call.trueBlock = -1;
                    call.falseBlock = -1;
                    call.targetBlock = -1;
                    addInstr(call);
                }
                return res;
            } else if (inner->node_type == CALL_MAIN) {
                if (!inner->children.empty()) {
                    ASTNode* cel = inner->children[0].get();
                    if (cel && cel->node_type == COMMA_EXP_LIST) {
                        // Evaluate all arguments first, then emit PARAMs
                        std::vector<int> argVals;
                        for (auto& arg : cel->children) {
                            argVals.push_back(genExpression(arg.get()));
                        }
                        for (int ai = 0; ai < (int)argVals.size(); ai++) {
                            {
                                IRInstr p;
                                p.op = PARAM;
                                p.operands = {argVals[ai]};
                                p.imm = ai;
                                p.dst = -1;
                                p.phiBlocks.clear();
                                p.trueBlock = -1;
                                p.falseBlock = -1;
                                p.targetBlock = -1;
                                p.label.clear();
                                addInstr(p);
                            }
                        }
                    }
                }
                int res = newSSA(INT, "callmain_result");
                {
                    IRInstr call;
                    call.op = CALL;
                    call.label = "main";
                    call.dst = res;
                    call.operands.clear();
                    call.imm = 0;
                    call.phiBlocks.clear();
                    call.trueBlock = -1;
                    call.falseBlock = -1;
                    call.targetBlock = -1;
                    addInstr(call);
                }
                return res;
            }
            break;
        }

        case METHOD_CALL:
        case CALL_MAIN: {
            const std::string& calleeName = (node->node_type == CALL_MAIN) ? "main" : node->str_val;
            if (!node->children.empty()) {
                ASTNode* cel = node->children[0].get();
                if (cel && cel->node_type == COMMA_EXP_LIST) {
                    // Evaluate all arguments first, then emit PARAMs
                    std::vector<int> argVals;
                    for (auto& arg : cel->children) {
                        argVals.push_back(genExpression(arg.get()));
                    }
                    for (int ai = 0; ai < (int)argVals.size(); ai++) {
                        {
                            IRInstr p;
                            p.op = PARAM;
                            p.operands = {argVals[ai]};
                            p.imm = ai;
                            p.dst = -1;
                            p.phiBlocks.clear();
                            p.trueBlock = -1;
                            p.falseBlock = -1;
                            p.targetBlock = -1;
                            p.label.clear();
                            addInstr(p);
                        }
                    }
                }
            }
            int res = newSSA(INT, calleeName + "_result");
            {
                IRInstr call;
                call.op = CALL;
                call.label = calleeName;
                call.dst = res;
                call.operands.clear();
                call.imm = 0;
                call.phiBlocks.clear();
                call.trueBlock = -1;
                call.falseBlock = -1;
                call.targetBlock = -1;
                addInstr(call);
            }
            return res;
        }

        case PARSE_INT: {
            if (!node->children.empty()) {
                int arg = genExpression(node->children[0].get());
                {
                    IRInstr p;
                    p.op = PARAM;
                    p.operands = {arg};
                    p.imm = 0;
                    p.dst = -1;
                    p.phiBlocks.clear();
                    p.trueBlock = -1;
                    p.falseBlock = -1;
                    p.targetBlock = -1;
                    p.label.clear();
                    addInstr(p);
                }
                int res = newSSA(INT, "parseint");
                {
                    IRInstr call;
                    call.op = CALL;
                    call.label = "atoi";
                    call.dst = res;
                    call.operands = {arg};
                    call.imm = 0;
                    call.phiBlocks.clear();
                    call.trueBlock = -1;
                    call.falseBlock = -1;
                    call.targetBlock = -1;
                    addInstr(call);
                }
                return res;
            }
            break;
        }

        default:
            break;
    }

    return getIntConst(0);
}

// --- Helpers ---

int IRGenerator::newSSA(DataType type, const std::string& name) {
    SSAValue val;
    val.id = (int)curFunc_->values.size();
    val.name = name;
    val.type = type;
    val.isSpilled = false;
    curFunc_->values.push_back(val);
    return val.id;
}

BasicBlock* IRGenerator::newBlock(const std::string& role) {
    BasicBlock block;
    block.id = (int)curFunc_->blocks.size();
    block.label = role + "_" + std::to_string(block.id);
    curFunc_->blocks.push_back(block);
    return &curFunc_->blocks.back();
}

BasicBlock* IRGenerator::curBlock() {
    return &curFunc_->blocks[curBlock_];
}

void IRGenerator::addInstr(IRInstr instr) {
    curFunc_->blocks[curBlock_].instrs.push_back(instr);
}

int IRGenerator::getIntConst(int val) {
    int id = newSSA(INT, "const");
    {
        IRInstr instr;
        instr.op = CONST_INT;
        instr.dst = id;
        instr.imm = val;
        instr.operands.clear();
        instr.phiBlocks.clear();
        instr.trueBlock = -1;
        instr.falseBlock = -1;
        instr.targetBlock = -1;
        instr.label.clear();
        addInstr(instr);
    }
    return id;
}

int IRGenerator::getBoolConst(bool val) {
    int id = newSSA(BOOLEAN, "const");
    {
        IRInstr instr;
        instr.op = CONST_BOOL;
        instr.dst = id;
        instr.imm = val ? 1 : 0;
        instr.operands.clear();
        instr.phiBlocks.clear();
        instr.trueBlock = -1;
        instr.falseBlock = -1;
        instr.targetBlock = -1;
        instr.label.clear();
        addInstr(instr);
    }
    return id;
}

int IRGenerator::getStrConst(const std::string& val) {
    for (auto& s : module_.stringConstants) {
        if (s == val) {
            int id = newSSA(INT, "str");
            {
                IRInstr instr;
                instr.op = CONST_STR;
                instr.dst = id;
                instr.label = val;
                instr.imm = 0;
                instr.operands.clear();
                instr.phiBlocks.clear();
                instr.trueBlock = -1;
                instr.falseBlock = -1;
                instr.targetBlock = -1;
                addInstr(instr);
            }
            return id;
        }
    }
    int idx = (int)module_.stringConstants.size();
    module_.stringConstants.push_back(val);

    int id = newSSA(INT, "str");
    {
        IRInstr instr;
        instr.op = CONST_STR;
        instr.dst = id;
        instr.label = val;
        instr.imm = idx;
        instr.operands.clear();
        instr.phiBlocks.clear();
        instr.trueBlock = -1;
        instr.falseBlock = -1;
        instr.targetBlock = -1;
        addInstr(instr);
    }
    return id;
}

void IRGenerator::emitPhiMerge(int thenBlock, int elseBlock, int mergeBlock) {
    // savedVarMap_ holds pre-if state
    // varMap_ holds else-branch state
    for (auto& [name, elseId] : varMap_) {
        auto preIt = savedVarMap_.find(name);
        if (preIt != savedVarMap_.end() && preIt->second != elseId) {
            int phiId = newSSA(INT, name);
            {
                IRInstr phi;
                phi.op = PHI;
                phi.dst = phiId;
                phi.label = name;
                phi.operands = {preIt->second, elseId};
                phi.phiBlocks = {thenBlock, elseBlock};
                phi.imm = 0;
                phi.trueBlock = -1;
                phi.falseBlock = -1;
                phi.targetBlock = -1;
                addInstr(phi);
            }
            varMap_[name] = phiId;
        }
    }
    // For vars in pre-if not in else, keep pre-if value
    for (auto& [name, preId] : savedVarMap_) {
        if (varMap_.find(name) == varMap_.end()) {
            varMap_[name] = preId;
        }
    }
}

std::vector<std::string> IRGenerator::collectWrittenNames(ASTNode* stmt) {
    std::vector<std::string> names;
    if (!stmt) return names;

    switch (stmt->node_type) {
        case STATEMENT: {
            if (!stmt->children.empty()) {
                return collectWrittenNames(stmt->children[0].get());
            }
            break;
        }
        case STATEMENT_LIST: {
            for (auto& child : stmt->children) {
                auto childNames = collectWrittenNames(child.get());
                names.insert(names.end(), childNames.begin(), childNames.end());
            }
            break;
        }
        case ASSIGN: {
            if (!stmt->children.empty()) {
                names.push_back(stmt->children[0]->str_val);
            }
            break;
        }
        case VAR_DECL: {
            names.push_back(stmt->str_val);
            for (size_t i = 1; i < stmt->children.size(); i++) {
                if (stmt->children[i]->node_type == ID_EXP_LIST) {
                    names.push_back(stmt->children[i]->str_val);
                }
            }
            break;
        }
        case IF: {
            if (stmt->children.size() >= 2) {
                auto thenNames = collectWrittenNames(stmt->children[1].get());
                names.insert(names.end(), thenNames.begin(), thenNames.end());
            }
            if (stmt->children.size() >= 3) {
                auto elseNames = collectWrittenNames(stmt->children[2].get());
                names.insert(names.end(), elseNames.begin(), elseNames.end());
            }
            break;
        }
        case WHILE: {
            if (stmt->children.size() >= 2) {
                auto bodyNames = collectWrittenNames(stmt->children[1].get());
                names.insert(names.end(), bodyNames.begin(), bodyNames.end());
            }
            break;
        }
        default:
            break;
    }
    return names;
}

bool IRGenerator::isStringExpr(ASTNode* node) {
    if (!node) return false;
    while (node->node_type == EXP_LEFT) {
        if (!node->children.empty()) node = node->children[0].get();
        else return false;
    }
    switch (node->node_type) {
        case EXP_TYPE:
            return node->data_type == STRING;
        case LEFTVALUE_ID: {
            auto it = varTypeMap_.find(node->str_val);
            if (it != varTypeMap_.end()) return it->second == STRING;
            // Static variables: look up in MethodTable
            SymbolInfo si;
            if (methodTable_.lookup(node->str_val, si)) return si.type == STRING;
            return false;
        }
        case LEFTVALUE_ONE_ARR:
        case LEFTVALUE_TWO_ARR: {
            // Array element access: look up the element type in varTypeMap_
            auto it = varTypeMap_.find(node->str_val);
            if (it != varTypeMap_.end()) return it->second == STRING;
            return false;
        }
        case EXP_PLUS:
            // string concatenation operation -> left operand determines type
            if (!node->children.empty()) return isStringExpr(node->children[0].get());
            return false;
        case METHOD_CALL: {
            // System.out.println/print don't return String in MiniJava
            return false;
        }
        default:
            return false;
    }
}

int IRGenerator::readVar(const std::string& name) {
    auto it = varMap_.find(name);
    if (it != varMap_.end()) {
        return it->second;
    }
    for (auto& sv : module_.staticVars) {
        if (sv == name) {
            int id = newSSA(INT, name);
            {
                IRInstr ld;
                ld.op = LOAD_STATIC;
                ld.operands.clear();
                ld.dst = id;
                ld.label = name;
                ld.imm = 0;
                ld.phiBlocks.clear();
                ld.trueBlock = -1;
                ld.falseBlock = -1;
                ld.targetBlock = -1;
                addInstr(ld);
            }
            return id;
        }
    }
    return getIntConst(0);
}

void IRGenerator::writeVar(const std::string& name, int ssaId) {
    for (auto& sv : module_.staticVars) {
        if (sv == name) {
            {
                IRInstr st;
                st.op = STORE_STATIC;
                st.operands = {ssaId};
                st.label = name;
                st.dst = -1;
                st.imm = 0;
                st.phiBlocks.clear();
                st.trueBlock = -1;
                st.falseBlock = -1;
                st.targetBlock = -1;
                addInstr(st);
            }
            return;
        }
    }
    varMap_[name] = ssaId;
}

// --- AST Navigation Helpers ---

ASTNode* IRGenerator::findMainClass() {
    if (!root_ || root_->node_type != PROGRAM) return nullptr;
    if (root_->children.empty()) return nullptr;
    ASTNode* mc = root_->children[0].get();
    if (mc->node_type == MAINCLASS) return mc;
    return nullptr;
}

ASTNode* IRGenerator::findMainMethod() {
    ASTNode* mc = findMainClass();
    if (!mc || mc->children.size() < 3) return nullptr;
    ASTNode* mm = mc->children[2].get();
    if (mm->node_type == MAINMETHOD) return mm;
    return nullptr;
}

ASTNode* IRGenerator::findStaticVarDeclList() {
    ASTNode* mc = findMainClass();
    if (!mc || mc->children.empty()) return nullptr;
    ASTNode* svdl = mc->children[0].get();
    if (svdl->node_type == STATIC_VAR_DECL_LIST) return svdl;
    return nullptr;
}

ASTNode* IRGenerator::findStaticMethodDeclList() {
    ASTNode* mc = findMainClass();
    if (!mc || mc->children.size() < 2) return nullptr;
    ASTNode* smdl = mc->children[1].get();
    if (smdl->node_type == STATIC_METHOD_DECL_LIST) return smdl;
    return nullptr;
}
