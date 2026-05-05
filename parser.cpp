// parser.cpp
#include "parser.h"
#include <cstdio>
#include <cstdlib>

Parser::Parser(Lexer& lexer) : lexer_(lexer) {
    advance();
}

void Parser::advance() {
    cur_ = lexer_.nextToken();
    if (cur_.kind == TOK_ERROR) {
        error(std::string("Lexical error: ") + cur_.text, cur_.line);
    }
}

void Parser::expect(TokenKind kind) {
    if (cur_.kind != kind) {
        std::fprintf(stderr, "Syntax error at line %d: expected token %d, got %d\n",
                     cur_.line, kind, cur_.kind);
        std::exit(1);
    }
    advance();
}

void Parser::error(const std::string& msg, int line) {
    std::fprintf(stderr, "Syntax error at line %d: %s\n", line, msg.c_str());
    std::exit(1);
}

ASTNode* Parser::wrapExp(ASTNode* node) {
    auto wrapper = std::make_unique<ASTNode>();
    wrapper->node_type = EXP;
    wrapper->line = node->line;
    wrapper->addChild(std::unique_ptr<ASTNode>(node));
    return wrapper.release();
}

ASTNode* Parser::parseProgram() {
    ASTNode* mc = parseMainClass();
    auto prog = std::make_unique<ASTNode>();
    prog->node_type = PROGRAM;
    prog->line = mc->line;
    prog->addChild(std::unique_ptr<ASTNode>(mc));
    expect(TOK_EOF);
    return prog.release();
}

ASTNode* Parser::parseMainClass() {
    int line = cur_.line;
    expect(KW_CLASS);
    std::string cname = cur_.text;
    expect(TOK_IDENT);
    expect(LBRACE);

    auto mc = std::make_unique<ASTNode>();
    mc->node_type = MAINCLASS;
    mc->line = line;
    mc->str_val = cname;
    mc->has_curly_braces = true;

    ASTNode* sdl = parseStaticVarDeclList();
    mc->addChild(std::unique_ptr<ASTNode>(sdl));

    ASTNode* smdl = parseStaticMethodDeclList();
    mc->addChild(std::unique_ptr<ASTNode>(smdl));

    // If cur_ is KW_VOID, it means "public static" was consumed
    // while probing for the main method in parseStaticMethodDeclList.
    bool publicConsumed = (cur_.kind == KW_VOID);
    ASTNode* mm = parseMainMethod(publicConsumed);
    mc->addChild(std::unique_ptr<ASTNode>(mm));

    expect(RBRACE);
    return mc.release();
}

ASTNode* Parser::parseStaticVarDeclList() {
    auto list = std::make_unique<ASTNode>();
    list->node_type = STATIC_VAR_DECL_LIST;

    while (cur_.kind == KW_PRIVATE) {
        auto svd = std::make_unique<ASTNode>();
        svd->node_type = STATIC_VAR_DECL;
        svd->line = cur_.line;
        expect(KW_PRIVATE);
        expect(KW_STATIC);
        ASTNode* vd = parseVarDeclStatement();
        vd->is_static = true;
        svd->addChild(std::unique_ptr<ASTNode>(vd));
        list->addChild(std::move(svd));
    }
    return list.release();
}

ASTNode* Parser::parseStaticMethodDeclList() {
    auto list = std::make_unique<ASTNode>();
    list->node_type = STATIC_METHOD_DECL_LIST;
    list->line = cur_.line;

    while (cur_.kind == KW_PUBLIC) {
        expect(KW_PUBLIC);

        if (cur_.kind != KW_STATIC) break;
        expect(KW_STATIC);

        // Now cur_ is the return type.
        if (cur_.kind == KW_VOID) {
            break;
        }

        // It's a static method -- "public static" already consumed.
        // cur_ = return type.
        auto smd = std::make_unique<ASTNode>();
        smd->node_type = STATIC_METHOD_DECL;
        smd->has_curly_braces = true;

        ASTNode* retType = parseType();
        smd->addChild(std::unique_ptr<ASTNode>(retType));

        std::string mname = cur_.text;
        expect(TOK_IDENT);
        smd->str_val = mname;

        expect(LPAREN);
        ASTNode* fl = nullptr;
        if (cur_.kind != RPAREN) {
            fl = parseFormalList();
        }
        if (fl) smd->addChild(std::unique_ptr<ASTNode>(fl));
        expect(RPAREN);

        expect(LBRACE);
        ASTNode* sl = parseStatementList();
        smd->addChild(std::unique_ptr<ASTNode>(sl));
        expect(RBRACE);

        list->addChild(std::move(smd));
    }

    return list.release();
}

ASTNode* Parser::parseMainMethod(bool publicConsumed) {
    int line = cur_.line;
    auto mm = std::make_unique<ASTNode>();
    mm->node_type = MAINMETHOD;
    mm->has_curly_braces = true;
    mm->line = line;

    if (!publicConsumed) {
        expect(KW_PUBLIC);
        expect(KW_STATIC);
    }
    // If publicConsumed, "public static" already consumed, cur_ = KW_VOID.

    expect(KW_VOID);
    expect(KW_MAIN);
    expect(LPAREN);
    expect(KW_STRING);
    expect(LBRACK);
    expect(RBRACK);
    std::string argsName = cur_.text;
    expect(TOK_IDENT);
    mm->str_val = argsName;
    expect(RPAREN);

    expect(LBRACE);
    ASTNode* sl = parseStatementList();
    mm->addChild(std::unique_ptr<ASTNode>(sl));
    expect(RBRACE);

    return mm.release();
}

ASTNode* Parser::parseType() {
    int line = cur_.line;
    ASTNode* pt = parsePrimeType();

    if (cur_.kind == LBRACK) {
        advance(); // consume '['
        expect(RBRACK); // consume ']'
        if (cur_.kind == LBRACK) {
            advance(); // consume '['
            expect(RBRACK); // consume ']'
            auto t2 = std::make_unique<ASTNode>();
            t2->node_type = TYPE_TWO_ARR;
            t2->line = line;
            t2->addChild(std::unique_ptr<ASTNode>(pt));
            return t2.release();
        }
        auto t1 = std::make_unique<ASTNode>();
        t1->node_type = TYPE_ONE_ARR;
        t1->line = line;
        t1->addChild(std::unique_ptr<ASTNode>(pt));
        return t1.release();
    }
    return pt;
}

ASTNode* Parser::parsePrimeType() {
    int line = cur_.line;
    auto pt = std::make_unique<ASTNode>();
    pt->node_type = PRIME_TYPE;
    pt->line = line;

    switch (cur_.kind) {
        case KW_INT:     pt->data_type = INT;     break;
        case KW_BOOLEAN: pt->data_type = BOOLEAN; break;
        case KW_STRING:  pt->data_type = STRING;  break;
        default:
            error("Expected type keyword", cur_.line);
            break;
    }
    advance();
    return pt.release();
}

ASTNode* Parser::parseFormalList() {
    // FormalList ::= Type ID ( ',' Type ID )*
    // Returns a cons-list of FORMAL_LIST nodes:
    // FORMAL_LIST[Type, FORMAL_LIST?] where str_val = param name

    ASTNode* result = nullptr;

    while (cur_.kind != RPAREN && cur_.kind != TOK_EOF) {
        int line = cur_.line;
        ASTNode* pt = parseType();
        std::string pname = cur_.text;
        expect(TOK_IDENT);

        auto fl = std::make_unique<ASTNode>();
        fl->node_type = FORMAL_LIST;
        fl->line = line;
        fl->str_val = pname;
        fl->addChild(std::unique_ptr<ASTNode>(pt));

        if (result) {
            fl->addChild(std::unique_ptr<ASTNode>(result));
        }
        result = fl.release();

        if (cur_.kind == COMMA) {
            advance();
        } else {
            break;
        }
    }
    return result;
}

ASTNode* Parser::parseStatementList() {
    int line = cur_.line;
    auto sl = std::make_unique<ASTNode>();
    sl->node_type = STATEMENT_LIST;
    sl->line = line;
    sl->has_curly_braces = true;

    while (cur_.kind != RBRACE && cur_.kind != TOK_EOF) {
        ASTNode* stmt = parseStatement();
        sl->addChild(std::unique_ptr<ASTNode>(stmt));
    }
    return sl.release();
}

ASTNode* Parser::parseStatement() {
    if (cur_.kind == LBRACE) {
        // Block statement
        int line = cur_.line;
        auto stmt = std::make_unique<ASTNode>();
        stmt->node_type = STATEMENT;
        stmt->line = line;
        stmt->has_curly_braces = true;
        advance(); // consume '{'
        ASTNode* sl = parseStatementList();
        stmt->addChild(std::unique_ptr<ASTNode>(sl));
        expect(RBRACE);
        return stmt.release();
    }

    if (cur_.kind == KW_IF) {
        int line = cur_.line;
        auto n = std::make_unique<ASTNode>();
        n->node_type = IF;
        n->line = line;
        advance(); // consume 'if'
        expect(LPAREN);
        ASTNode* cond = wrapExp(parseExpression(0));
        n->addChild(std::unique_ptr<ASTNode>(cond));
        expect(RPAREN);
        ASTNode* thenStmt = parseStatement();
        n->addChild(std::unique_ptr<ASTNode>(thenStmt));
        expect(KW_ELSE);
        ASTNode* elseStmt = parseStatement();
        n->addChild(std::unique_ptr<ASTNode>(elseStmt));
        return n.release();
    }

    if (cur_.kind == KW_WHILE) {
        int line = cur_.line;
        auto n = std::make_unique<ASTNode>();
        n->node_type = WHILE;
        n->line = line;
        advance(); // consume 'while'
        expect(LPAREN);
        ASTNode* cond = wrapExp(parseExpression(0));
        n->addChild(std::unique_ptr<ASTNode>(cond));
        expect(RPAREN);
        ASTNode* body = parseStatement();
        n->addChild(std::unique_ptr<ASTNode>(body));
        return n.release();
    }

    if (cur_.kind == SYSTEM_OUT_PRINT) {
        int line = cur_.line;
        auto n = std::make_unique<ASTNode>();
        n->node_type = PRINT;
        n->line = line;
        advance();
        expect(LPAREN);
        ASTNode* exp = parseExpression(0);
        n->addChild(std::unique_ptr<ASTNode>(exp));
        expect(RPAREN);
        expect(SEMI);
        return n.release();
    }

    if (cur_.kind == SYSTEM_OUT_PRINTLN) {
        int line = cur_.line;
        auto n = std::make_unique<ASTNode>();
        n->node_type = PRINTLN;
        n->line = line;
        advance();
        expect(LPAREN);
        ASTNode* exp = parseExpression(0);
        n->addChild(std::unique_ptr<ASTNode>(exp));
        expect(RPAREN);
        expect(SEMI);
        return n.release();
    }

    if (cur_.kind == KW_RETURN) {
        int line = cur_.line;
        auto n = std::make_unique<ASTNode>();
        n->node_type = RETURN;
        n->line = line;
        advance();
        ASTNode* exp = wrapExp(parseExpression(0));
        n->addChild(std::unique_ptr<ASTNode>(exp));
        expect(SEMI);
        return n.release();
    }

    // VarDecl statement: Type ID ('=' Exp)? (',' ID ('=' Exp)? )* ';'
    if (cur_.kind == KW_INT || cur_.kind == KW_BOOLEAN || cur_.kind == KW_STRING) {
        return parseVarDeclStatement();
    }

    // Identifier: could be method call, assignment, or array type var decl
    if (cur_.kind == TOK_IDENT) {
        const Token& nextTok = lexer_.peek();

        if (nextTok.kind == LPAREN) {
            // Method call statement
            int line = cur_.line;
            auto stmt = std::make_unique<ASTNode>();
            stmt->node_type = STATEMENT_METHOD_CALL;
            stmt->line = line;

            std::string id = cur_.text;
            expect(TOK_IDENT);
            expect(LPAREN);
            ASTNode* cel = nullptr;
            if (cur_.kind != RPAREN) {
                cel = parseCommaExpList();
            }

            if (id == "main") {
                auto cm = std::make_unique<ASTNode>();
                cm->node_type = CALL_MAIN;
                cm->line = line;
                cm->str_val = id;
                if (cel) cm->addChild(std::unique_ptr<ASTNode>(cel));
                stmt->addChild(std::move(cm));
            } else {
                auto mc = std::make_unique<ASTNode>();
                mc->node_type = METHOD_CALL;
                mc->line = line;
                mc->str_val = id;
                if (cel) mc->addChild(std::unique_ptr<ASTNode>(cel));
                stmt->addChild(std::move(mc));
            }
            expect(RPAREN);
            expect(SEMI);
            return stmt.release();
        }

        // LeftValue = Exp ; (assignment, possibly with array indexing)
        int line = cur_.line;
        ASTNode* lv = parseLeftValue();
        expect(OP_ASSIGN);
        ASTNode* exp = wrapExp(parseExpression(0));
        auto n = std::make_unique<ASTNode>();
        n->node_type = ASSIGN;
        n->line = line;
        n->addChild(std::unique_ptr<ASTNode>(lv));
        n->addChild(std::unique_ptr<ASTNode>(exp));
        expect(SEMI);
        return n.release();
    }

    // Fallback: unexpected token
    error("Unexpected token in statement", cur_.line);
    return nullptr;
}

ASTNode* Parser::parseVarDeclStatement() {
    int line = cur_.line;
    ASTNode* type = parseType();
    std::string firstId = cur_.text;
    expect(TOK_IDENT);

    auto vd = std::make_unique<ASTNode>();
    vd->node_type = VAR_DECL;
    vd->line = line;
    vd->str_val = firstId;
    vd->addChild(std::unique_ptr<ASTNode>(type));

    if (cur_.kind == OP_ASSIGN) {
        auto init = std::make_unique<ASTNode>();
        init->node_type = INIT;
        init->line = cur_.line;
        advance(); // consume '='
        ASTNode* exp = parseExpression(0);
        init->addChild(std::unique_ptr<ASTNode>(exp));
        vd->addChild(std::move(init));
    }

    while (cur_.kind == COMMA) {
        advance(); // consume ','
        std::string nextId = cur_.text;
        expect(TOK_IDENT);

        auto idel = std::make_unique<ASTNode>();
        idel->node_type = ID_EXP_LIST;
        idel->line = line;
        idel->str_val = nextId;

        if (cur_.kind == OP_ASSIGN) {
            auto init = std::make_unique<ASTNode>();
            init->node_type = INIT;
            init->line = cur_.line;
            advance();
            ASTNode* exp = parseExpression(0);
            init->addChild(std::unique_ptr<ASTNode>(exp));
            idel->addChild(std::move(init));
        }
        vd->addChild(std::move(idel));
    }
    expect(SEMI);
    return vd.release();
}

ASTNode* Parser::parseLeftValue() {
    std::string name = cur_.text;
    expect(TOK_IDENT);

    if (cur_.kind == LBRACK) {
        advance(); // consume '['
        ASTNode* idx1 = parseExpression(0);
        expect(RBRACK);

        if (cur_.kind == LBRACK) {
            // 2D: a[i][j]
            advance(); // consume '['
            ASTNode* idx2 = parseExpression(0);
            expect(RBRACK);

            auto lv = std::make_unique<ASTNode>();
            lv->node_type = LEFTVALUE_TWO_ARR;
            lv->line = name.empty() ? cur_.line : cur_.line;
            lv->str_val = name;
            lv->addChild(std::unique_ptr<ASTNode>(idx1));
            lv->addChild(std::unique_ptr<ASTNode>(idx2));
            return lv.release();
        }

        auto lv = std::make_unique<ASTNode>();
        lv->node_type = LEFTVALUE_ONE_ARR;
        lv->line = cur_.line;
        lv->str_val = name;
        lv->addChild(std::unique_ptr<ASTNode>(idx1));
        return lv.release();
    }

    auto lv = std::make_unique<ASTNode>();
    lv->node_type = LEFTVALUE_ID;
    lv->line = cur_.line;  // approximate
    lv->str_val = name;
    return lv.release();
}

ASTNode* Parser::parseExpression(int minPrec) {
    ASTNode* left = parseUnary();

    while (true) {
        int curPrec = getPrecedence(cur_.kind);
        if (curPrec < minPrec) break;

        std::string opText = cur_.text;
        TokenKind opKind = cur_.kind;
        advance();

        ASTNode* right = parseExpression(curPrec + 1);

        auto n = std::make_unique<ASTNode>();
        n->line = left->line;
        n->str_val = opText;

        switch (opKind) {
            case OP_PLUS:
                n->node_type = EXP_PLUS;
                break;
            case OP_MINUS:
            case OP_STAR:
            case OP_SLASH:
                n->node_type = EXP_OPERATION;
                break;
            case OP_LT:
            case OP_GT:
            case OP_LE:
            case OP_GE:
                n->node_type = EXP_OPERATION_COMP;
                break;
            case OP_EQ:
            case OP_NE:
                n->node_type = EXP_COMP;
                break;
            case OP_AND:
            case OP_OR:
                n->node_type = EXP_LOGIC;
                break;
            default:
                error("Unexpected operator in expression", cur_.line);
                break;
        }
        n->addChild(std::unique_ptr<ASTNode>(left));
        n->addChild(std::unique_ptr<ASTNode>(right));
        left = n.release();
    }
    return left;
}

int Parser::getPrecedence(TokenKind kind) {
    switch (kind) {
        case OP_OR:  return 1;
        case OP_AND: return 2;
        case OP_EQ:
        case OP_NE:  return 3;
        case OP_LT:
        case OP_GT:
        case OP_LE:
        case OP_GE:  return 4;
        case OP_PLUS:
        case OP_MINUS: return 5;
        case OP_STAR:
        case OP_SLASH: return 6;
        default: return -1;
    }
}

ASTNode* Parser::parseUnary() {
    switch (cur_.kind) {
        case OP_NOT: {
            advance();
            ASTNode* exp = parseUnary();
            auto n = std::make_unique<ASTNode>();
            n->node_type = EXP_LOGIC_NOT;
            n->line = exp->line;
            n->addChild(std::unique_ptr<ASTNode>(exp));
            return n.release();
        }
        case OP_MINUS: {
            advance();
            ASTNode* exp = parseUnary();
            auto n = std::make_unique<ASTNode>();
            n->node_type = EXP_NEG;
            n->line = exp->line;
            n->addChild(std::unique_ptr<ASTNode>(exp));
            return n.release();
        }
        case OP_PLUS: {
            advance();
            ASTNode* exp = parseUnary();
            auto n = std::make_unique<ASTNode>();
            n->node_type = EXP_POS;
            n->line = exp->line;
            n->addChild(std::unique_ptr<ASTNode>(exp));
            return n.release();
        }
        default:
            return parsePrimary();
    }
}

ASTNode* Parser::parsePrimary() {
    // Integer literal
    if (cur_.kind == TOK_INT_LIT) {
        auto n = std::make_unique<ASTNode>();
        n->node_type = EXP_TYPE;
        n->line = cur_.line;
        n->data_type = INT;
        n->int_val = static_cast<int>(cur_.int_value);
        advance();
        return n.release();
    }

    // String literal
    if (cur_.kind == TOK_STR_LIT) {
        auto n = std::make_unique<ASTNode>();
        n->node_type = EXP_TYPE;
        n->line = cur_.line;
        n->data_type = STRING;
        n->str_val = cur_.text;
        advance();
        return n.release();
    }

    // Boolean literals
    if (cur_.kind == KW_TRUE || cur_.kind == KW_FALSE) {
        auto n = std::make_unique<ASTNode>();
        n->node_type = EXP_TYPE;
        n->line = cur_.line;
        n->data_type = BOOLEAN;
        n->bool_val = (cur_.kind == KW_TRUE);
        advance();
        return n.release();
    }

    // Parenthesized expression
    if (cur_.kind == LPAREN) {
        advance();
        ASTNode* exp = parseExpression(0);
        expect(RPAREN);
        return exp;
    }

    // new PrimeType[Exp] or new PrimeType[Exp][Exp]
    if (cur_.kind == KW_NEW) {
        int line = cur_.line;
        advance();
        ASTNode* pt = parsePrimeType();
        expect(LBRACK);
        ASTNode* size1 = parseExpression(0);
        expect(RBRACK);

        if (cur_.kind == LBRACK) {
            advance();
            ASTNode* size2 = parseExpression(0);
            expect(RBRACK);
            auto n = std::make_unique<ASTNode>();
            n->node_type = EXP_TWO_ARR;
            n->line = line;
            n->addChild(std::unique_ptr<ASTNode>(pt));
            n->addChild(std::unique_ptr<ASTNode>(size1));
            n->addChild(std::unique_ptr<ASTNode>(size2));
            return n.release();
        }

        auto n = std::make_unique<ASTNode>();
        n->node_type = EXP_ONE_ARR;
        n->line = line;
        n->addChild(std::unique_ptr<ASTNode>(pt));
        n->addChild(std::unique_ptr<ASTNode>(size1));
        return n.release();
    }

    // Integer.parseInt(Exp)
    if (cur_.kind == INTEGER_PARSEINT) {
        int line = cur_.line;
        advance();
        expect(LPAREN);
        ASTNode* exp = parseExpression(0);
        expect(RPAREN);

        auto pi = std::make_unique<ASTNode>();
        pi->node_type = PARSE_INT;
        pi->line = line;
        pi->addChild(std::unique_ptr<ASTNode>(exp));

        auto emc = std::make_unique<ASTNode>();
        emc->node_type = EXP_METHOD_CALL;
        emc->line = line;
        emc->addChild(std::move(pi));
        return emc.release();
    }

    // Identifier
    if (cur_.kind == TOK_IDENT) {
        int line = cur_.line;
        std::string id = cur_.text;
        advance();

        // ID '(' ExpList? ')' -> method call
        if (cur_.kind == LPAREN) {
            advance();
            ASTNode* cel = nullptr;
            if (cur_.kind != RPAREN) {
                cel = parseCommaExpList();
            }
            expect(RPAREN);

            if (id == "main") {
                auto cm = std::make_unique<ASTNode>();
                cm->node_type = CALL_MAIN;
                cm->line = line;
                cm->str_val = id;
                if (cel) cm->addChild(std::unique_ptr<ASTNode>(cel));

                auto emc = std::make_unique<ASTNode>();
                emc->node_type = EXP_METHOD_CALL;
                emc->line = line;
                emc->addChild(std::move(cm));
                return emc.release();
            } else {
                auto mc = std::make_unique<ASTNode>();
                mc->node_type = METHOD_CALL;
                mc->line = line;
                mc->str_val = id;
                if (cel) mc->addChild(std::unique_ptr<ASTNode>(cel));

                auto emc = std::make_unique<ASTNode>();
                emc->node_type = EXP_METHOD_CALL;
                emc->line = line;
                emc->addChild(std::move(mc));
                return emc.release();
            }
        }

        // ID '[' Exp ']' -> LEFTVALUE_ONE_ARR
        // ID '[' Exp ']' '[' Exp ']' -> LEFTVALUE_TWO_ARR
        if (cur_.kind == LBRACK) {
            advance(); // consume '['
            ASTNode* idx1 = parseExpression(0);
            expect(RBRACK);

            if (cur_.kind == LBRACK) {
                advance();
                ASTNode* idx2 = parseExpression(0);
                expect(RBRACK);

                auto lv = std::make_unique<ASTNode>();
                lv->node_type = LEFTVALUE_TWO_ARR;
                lv->line = line;
                lv->str_val = id;
                lv->addChild(std::unique_ptr<ASTNode>(idx1));
                lv->addChild(std::unique_ptr<ASTNode>(idx2));

                if (cur_.kind == DOT) {
                    advance();
                    expect(KW_LENGTH);

                    auto el = std::make_unique<ASTNode>();
                    el->node_type = EXP_LENGTH;
                    el->line = line;
                    el->addChild(std::move(lv));
                    return el.release();
                }

                auto el = std::make_unique<ASTNode>();
                el->node_type = EXP_LEFT;
                el->line = line;
                el->addChild(std::move(lv));
                return el.release();
            }

            auto lv = std::make_unique<ASTNode>();
            lv->node_type = LEFTVALUE_ONE_ARR;
            lv->line = line;
            lv->str_val = id;
            lv->addChild(std::unique_ptr<ASTNode>(idx1));

            if (cur_.kind == DOT) {
                advance();
                expect(KW_LENGTH);

                auto el = std::make_unique<ASTNode>();
                el->node_type = EXP_LENGTH;
                el->line = line;
                el->addChild(std::move(lv));
                return el.release();
            }

            auto el = std::make_unique<ASTNode>();
            el->node_type = EXP_LEFT;
            el->line = line;
            el->addChild(std::move(lv));
            return el.release();
        }

        // ID '.' 'length' -> EXP_LENGTH
        if (cur_.kind == DOT) {
            advance(); // consume '.'
            expect(KW_LENGTH);

            auto lv = std::make_unique<ASTNode>();
            lv->node_type = LEFTVALUE_ID;
            lv->line = line;
            lv->str_val = id;

            auto el = std::make_unique<ASTNode>();
            el->node_type = EXP_LENGTH;
            el->line = line;
            el->addChild(std::move(lv));
            return el.release();
        }

        // Plain identifier -> EXP_LEFT wrapping LEFTVALUE_ID
        auto lv = std::make_unique<ASTNode>();
        lv->node_type = LEFTVALUE_ID;
        lv->line = line;
        lv->str_val = id;

        auto el = std::make_unique<ASTNode>();
        el->node_type = EXP_LEFT;
        el->line = line;
        el->addChild(std::move(lv));
        return el.release();
    }

    error("Unexpected token in expression", cur_.line);
    return nullptr;
}

ASTNode* Parser::parseCommaExpList() {
    auto cel = std::make_unique<ASTNode>();
    cel->node_type = COMMA_EXP_LIST;
    cel->line = cur_.line;

    ASTNode* exp = parseExpression(0);
    cel->addChild(std::unique_ptr<ASTNode>(exp));

    while (cur_.kind == COMMA) {
        advance();
        exp = parseExpression(0);
        cel->addChild(std::unique_ptr<ASTNode>(exp));
    }
    return cel.release();
}
