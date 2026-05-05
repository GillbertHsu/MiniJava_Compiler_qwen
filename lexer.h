// lexer.h
#pragma once
#include <string>
#include <vector>
#include <cstdint>

enum TokenKind {
    // literals & identifiers
    TOK_IDENT, TOK_INT_LIT, TOK_STR_LIT,
    // keywords
    KW_BOOLEAN, KW_CLASS, KW_ELSE, KW_FALSE, KW_TRUE, KW_INT, KW_MAIN,
    KW_PUBLIC, KW_STATIC, KW_STRING, KW_VOID, KW_RETURN, KW_IF, KW_WHILE,
    KW_NEW, KW_LENGTH, KW_PRIVATE,
    // compound tokens
    SYSTEM_OUT_PRINT, SYSTEM_OUT_PRINTLN, INTEGER_PARSEINT,
    // operators
    OP_AND, OP_OR, OP_EQ, OP_NE, OP_LE, OP_GE, OP_LT, OP_GT,
    OP_PLUS, OP_MINUS, OP_STAR, OP_SLASH, OP_NOT, OP_ASSIGN,
    // punctuation
    LBRACE, RBRACE, LPAREN, RPAREN, LBRACK, RBRACK,
    SEMI, COMMA, DOT,
    // sentinels
    TOK_EOF, TOK_ERROR
};

struct Token {
    TokenKind kind = TOK_EOF;
    std::string text;
    int line = 0;
    long int_value = 0;
};

class Lexer {
public:
    explicit Lexer(std::string src);
    Token nextToken();
    const Token& peek();
    const Token& peekNext();
    const Token& peekAt(int n);  // 0-based index into lookahead buffer
    void saveLookahead();        // save current buffer and pos
    void restoreLookahead();     // restore saved state
private:
    std::string src_;
    size_t pos_ = 0;
    int line_ = 1;
    std::vector<Token> buf_;       // prefetched tokens
    // Saved lookahead state
    std::vector<Token> saved_buf_;
    size_t saved_pos_ = 0;
    int saved_line_ = 1;
    Token scanOne();
    void skipWsAndComments();
    Token scanIdentOrKeyword();
    Token scanNumber();
    Token scanString();
    Token scanPunct();
};
