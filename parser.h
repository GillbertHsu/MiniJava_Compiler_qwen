// parser.h
#pragma once
#include "lexer.h"
#include "ast.h"

class Parser {
public:
    explicit Parser(Lexer& lexer);
    ASTNode* parseProgram();

private:
    Lexer& lexer_;
    Token cur_;

    void advance();
    void expect(TokenKind kind);
    void error(const std::string& msg, int line);

    ASTNode* wrapExp(ASTNode* node);
    ASTNode* parseMainClass();
    ASTNode* parseStaticVarDeclList();
    ASTNode* parseStaticMethodDeclList();
    ASTNode* parseMainMethod(bool publicConsumed = false);
    ASTNode* parseType();
    ASTNode* parsePrimeType();
    ASTNode* parseFormalList();
    ASTNode* parseStatementList();
    ASTNode* parseStatement();
    ASTNode* parseVarDeclStatement();
    ASTNode* parseLeftValue();
    ASTNode* parseExpression(int minPrec);
    int getPrecedence(TokenKind kind);
    ASTNode* parseUnary();
    ASTNode* parsePrimary();
    ASTNode* parseCommaExpList();
};
