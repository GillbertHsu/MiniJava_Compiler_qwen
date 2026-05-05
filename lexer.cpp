// lexer.cpp
#include "lexer.h"
#include <cctype>
#include <cstdlib>

Lexer::Lexer(std::string src) : src_(std::move(src)) {}

static bool isIdentChar(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_' || std::isdigit(static_cast<unsigned char>(c));
}

Token Lexer::nextToken() {
    peek(); // ensure buf_ has at least one token (goes through scanOne if needed)
    Token t = std::move(buf_.front());
    buf_.erase(buf_.begin());
    return t;
}

const Token& Lexer::peek() {
    if (buf_.empty())
        buf_.push_back(scanOne());
    return buf_[0];
}

const Token& Lexer::peekNext() {
    if (buf_.size() < 2) {
        if (buf_.empty())
            buf_.push_back(scanOne());
        buf_.push_back(scanOne());
    }
    return buf_[1];
}

const Token& Lexer::peekAt(int n) {
    while (static_cast<int>(buf_.size()) <= n)
        buf_.push_back(scanOne());
    return buf_[n];
}

void Lexer::saveLookahead() {
    saved_buf_ = buf_;
    saved_pos_ = pos_;
    saved_line_ = line_;
}

void Lexer::restoreLookahead() {
    buf_ = saved_buf_;
    pos_ = saved_pos_;
    line_ = saved_line_;
}

/* ---- private helpers ---- */

void Lexer::skipWsAndComments() {
    while (pos_ < src_.size()) {
        char c = src_[pos_];
        if (c == ' ' || c == '\t' || c == '\r') {
            ++pos_;
        } else if (c == '\n') {
            ++pos_;
            ++line_;
        } else if (pos_ + 1 < src_.size() && src_[pos_] == '/' && src_[pos_ + 1] == '/') {
            // line comment -- skip until newline
            while (pos_ < src_.size() && src_[pos_] != '\n')
                ++pos_;
        } else if (pos_ + 1 < src_.size() && src_[pos_] == '/' && src_[pos_ + 1] == '*') {
            // block comment
            pos_ += 2;
            while (pos_ + 1 < src_.size() && !(src_[pos_] == '*' && src_[pos_ + 1] == '/')) {
                if (src_[pos_] == '\n') ++line_;
                ++pos_;
            }
            if (pos_ < src_.size()) ++pos_; // skip '*'
            if (pos_ < src_.size()) ++pos_; // skip '/'
        } else {
            break;
        }
    }
}

Token Lexer::scanOne() {
    skipWsAndComments();
    if (pos_ >= src_.size()) {
        Token t;
        t.kind = TOK_EOF;
        t.line = line_;
        return t;
    }
    char c = src_[pos_];
    if (std::isalpha(static_cast<unsigned char>(c)) || c == '_')
        return scanIdentOrKeyword();
    if (std::isdigit(static_cast<unsigned char>(c)))
        return scanNumber();
    if (c == '"')
        return scanString();
    return scanPunct();
}

Token Lexer::scanIdentOrKeyword() {
    int startLine = line_;
    size_t start = pos_;
    while (pos_ < src_.size() && isIdentChar(src_[pos_]))
        ++pos_;
    std::string ident = src_.substr(start, pos_ - start);

    // Probe compound tokens: try longest first.
    // System.out.println  (longest), System.out.print, Integer.parseInt
    if (ident == "System" || ident == "Integer") {
        size_t saved = pos_;
        std::string savedIdent = ident;

        auto tryCompound = [&](TokenKind kind, const std::string& pattern) -> bool {
            size_t p = saved;
            for (char pc : pattern) {
                if (p >= src_.size() || src_[p] != pc) return false;
                ++p;
            }
            // After the last identifier in the pattern, ensure word boundary.
            // The last char of pattern is always a letter (e.g. 'n' in "println").
            // So we need the next char to NOT be an identifier char.
            if (p < src_.size() && isIdentChar(src_[p])) return false;
            pos_ = p;
            return true;
        };

        if (ident == "System") {
            // Try println first (longest match).
            if (tryCompound(SYSTEM_OUT_PRINTLN, ".out.println")) {
                Token t;
                t.kind = SYSTEM_OUT_PRINTLN;
                t.text = "System.out.println";
                t.line = startLine;
                return t;
            }
            if (tryCompound(SYSTEM_OUT_PRINT, ".out.print")) {
                Token t;
                t.kind = SYSTEM_OUT_PRINT;
                t.text = "System.out.print";
                t.line = startLine;
                return t;
            }
        } else if (ident == "Integer") {
            if (tryCompound(INTEGER_PARSEINT, ".parseInt")) {
                Token t;
                t.kind = INTEGER_PARSEINT;
                t.text = "Integer.parseInt";
                t.line = startLine;
                return t;
            }
        }

        // Compound match failed -- roll back to just after the original identifier.
        pos_ = saved;
        ident = std::move(savedIdent);
    }

    // Keyword map.
    if (ident == "boolean")  return {KW_BOOLEAN, ident, startLine};
    if (ident == "class")    return {KW_CLASS, ident, startLine};
    if (ident == "else")     return {KW_ELSE, ident, startLine};
    if (ident == "false")    return {KW_FALSE, ident, startLine};
    if (ident == "true")     return {KW_TRUE, ident, startLine};
    if (ident == "int")      return {KW_INT, ident, startLine};
    if (ident == "main")     return {KW_MAIN, ident, startLine};
    if (ident == "public")   return {KW_PUBLIC, ident, startLine};
    if (ident == "static")   return {KW_STATIC, ident, startLine};
    if (ident == "String")   return {KW_STRING, ident, startLine};
    if (ident == "void")     return {KW_VOID, ident, startLine};
    if (ident == "return")   return {KW_RETURN, ident, startLine};
    if (ident == "if")       return {KW_IF, ident, startLine};
    if (ident == "while")    return {KW_WHILE, ident, startLine};
    if (ident == "new")      return {KW_NEW, ident, startLine};
    if (ident == "length")   return {KW_LENGTH, ident, startLine};
    if (ident == "private")  return {KW_PRIVATE, ident, startLine};

    return {TOK_IDENT, ident, startLine};
}

Token Lexer::scanNumber() {
    int startLine = line_;
    size_t start = pos_;
    while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_])))
        ++pos_;
    std::string num = src_.substr(start, pos_ - start);
    Token t;
    t.kind = TOK_INT_LIT;
    t.text = num;
    t.line = startLine;
    t.int_value = std::atol(num.c_str());
    return t;
}

Token Lexer::scanString() {
    int startLine = line_;
    size_t start = pos_; // points at opening '"'
    ++pos_;              // skip opening '"'
    while (pos_ < src_.size() && src_[pos_] != '"') {
        if (src_[pos_] == '\n') ++line_;
        ++pos_;
    }
    if (pos_ < src_.size())
        ++pos_; // skip closing '"'
    std::string s = src_.substr(start, pos_ - start);
    Token t;
    t.kind = TOK_STR_LIT;
    t.text = s;
    t.line = startLine;
    return t;
}

Token Lexer::scanPunct() {
    int startLine = line_;
    char c = src_[pos_];

    // Two-character operators.
    if (pos_ + 1 < src_.size()) {
        char c2 = src_[pos_ + 1];
        if (c == '&' && c2 == '&') { pos_ += 2; return {OP_AND, "&&", startLine}; }
        if (c == '|' && c2 == '|') { pos_ += 2; return {OP_OR, "||", startLine}; }
        if (c == '=' && c2 == '=') { pos_ += 2; return {OP_EQ, "==", startLine}; }
        if (c == '!' && c2 == '=') { pos_ += 2; return {OP_NE, "!=", startLine}; }
        if (c == '<' && c2 == '=') { pos_ += 2; return {OP_LE, "<=", startLine}; }
        if (c == '>' && c2 == '=') { pos_ += 2; return {OP_GE, ">=", startLine}; }
    }

    // Lone & or | are errors -- return TOK_ERROR, let the parser handle it.
    if (c == '&') {
        ++pos_;
        return {TOK_ERROR, std::string(1, c), startLine};
    }
    if (c == '|') {
        ++pos_;
        return {TOK_ERROR, std::string(1, c), startLine};
    }

    // One-character tokens.
    ++pos_;
    switch (c) {
        case '<':  return {OP_LT, "<", startLine};
        case '>':  return {OP_GT, ">", startLine};
        case '+':  return {OP_PLUS, "+", startLine};
        case '-':  return {OP_MINUS, "-", startLine};
        case '*':  return {OP_STAR, "*", startLine};
        case '/':  return {OP_SLASH, "/", startLine};
        case '!':  return {OP_NOT, "!", startLine};
        case '=':  return {OP_ASSIGN, "=", startLine};
        case '{':  return {LBRACE, "{", startLine};
        case '}':  return {RBRACE, "}", startLine};
        case '(':  return {LPAREN, "(", startLine};
        case ')':  return {RPAREN, ")", startLine};
        case '[':  return {LBRACK, "[", startLine};
        case ']':  return {RBRACK, "]", startLine};
        case ';':  return {SEMI, ";", startLine};
        case ',':  return {COMMA, ",", startLine};
        case '.':  return {DOT, ".", startLine};
        default:   return {TOK_ERROR, std::string(1, c), startLine};
    }
}
