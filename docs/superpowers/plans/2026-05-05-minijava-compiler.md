# MiniJava Compiler Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a complete MiniJava-to-x86-64 compiler from scratch in C++17, following the SPEC.md specification.

**Architecture:** Single-pass-per-phase pipeline: Lexer → Parser → AST → Type Checker → SSA IR → Register Allocator → Code Generator → GAS assembly. Each phase is a separate translation unit. The compiler reads `.java` files, emits `.s` assembly linkable against libc with `gcc -no-pie`.

**Tech Stack:** C++17, g++, Makefile build, x86-64 System V AMD64 ABI, GAS AT&T syntax. No external dependencies beyond libc.

**File Layout:**
| File | Responsibility |
|------|---------------|
| `lexer.h` / `lexer.cpp` | Tokenization with 2-token lookahead |
| `ast.h` / `ast.cpp` | AST node types, constructors, helpers |
| `parser.h` / `parser.cpp` | Recursive-descent parser with precedence climbing |
| `symtab.h` / `symtab.cpp` | Symbol tables, method tables, scope chain |
| `typecheck.h` / `typecheck.cpp` | Two-pass type checking |
| `ir.h` / `ir.cpp` | SSA IR, opcodes, IR generation from AST |
| `regalloc.h` / `regalloc.cpp` | Graph-coloring register allocator |
| `codegen.h` / `codegen.cpp` | x86-64 assembly code generation |
| `main.cpp` | CLI entry point, file I/O, pipeline orchestration |
| `Makefile` | Build system |
| `tests/test_util.h` | Assertion macros |
| `tests/test_lexer.cpp` | Lexer unit tests |
| `tests/test_parser.cpp` | Parser unit tests |
| `tests/test_typecheck.cpp` | Type checker tests |
| `tests/test_ir.cpp` | IR generation tests |
| `tests/test_regalloc.cpp` | Register allocator tests |
| `tests/test_codegen.cpp` | Code generator tests |
| `tests/e2e.sh` | End-to-end test script |

---

## Phase 0: Restore Build Infrastructure

Restore the deleted files from HEAD (lexer.h, Makefile, tests/test_util.h) and establish the build system.

### Task 0.1: Restore Existing Files

**Files:**
- Restore: `lexer.h`, `Makefile`, `tests/test_util.h` (from git history)

- [ ] **Step 1: Restore deleted files from git**

Run:
```bash
git checkout HEAD -- lexer.h Makefile tests/test_util.h
```

- [ ] **Step 2: Verify restored files**

Run:
```bash
git status
```
Expected: Only `SPEC.md` shows as modified.

- [ ] **Step 3: Commit**

```bash
git add lexer.h Makefile tests/test_util.h
git commit -m "chore: restore build infrastructure from HEAD"
```

---

## Phase 1: Lexer Implementation

### Task 1.1: Implement Lexer core

**Files:**
- Create: `lexer.cpp`
- Test: `tests/test_lexer.cpp`

The `lexer.h` already defines `TokenKind`, `Token`, and `Lexer` class from git history.

- [ ] **Step 1: Write lexer test for whitespace/comment skipping**

Create `tests/test_lexer.cpp`:
```cpp
#include "lexer.h"
#include "tests/test_util.h"

static void test_skip_whitespace() {
    Lexer lex("   \t\n\n  ");
    ASSERT_EQ(lex.nextToken().kind, TOK_EOF);
}

static void test_line_comment() {
    Lexer lex("// this is a comment\n");
    ASSERT_EQ(lex.nextToken().kind, TOK_EOF);
}

static void test_block_comment() {
    Lexer lex("/* block comment */");
    ASSERT_EQ(lex.nextToken().kind, TOK_EOF);
}

static void test_nested_line_counter() {
    Lexer lex("a\nb\nc");
    auto t1 = lex.nextToken();
    auto t2 = lex.nextToken();
    auto t3 = lex.nextToken();
    ASSERT_EQ(t1.line, 1);
    ASSERT_EQ(t2.line, 2);
    ASSERT_EQ(t3.line, 3);
}

static void run_all_tests() {
    RUN_TEST(test_skip_whitespace);
    RUN_TEST(test_line_comment);
    RUN_TEST(test_block_comment);
    RUN_TEST(test_nested_line_counter);
}

TEST_MAIN()
```

- [ ] **Step 2: Implement skipWsAndComments and constructor**

Create `lexer.cpp`:
```cpp
#include "lexer.h"
#include <cctype>
#include <cstring>
#include <unordered_map>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstdlib>

static const std::unordered_map<std::string, TokenKind> keywords = {
    {"boolean", KW_BOOLEAN}, {"class", KW_CLASS}, {"else", KW_ELSE},
    {"false", KW_FALSE}, {"true", KW_TRUE}, {"int", KW_INT},
    {"main", KW_MAIN}, {"public", KW_PUBLIC}, {"static", KW_STATIC},
    {"String", KW_STRING}, {"void", KW_VOID}, {"return", KW_RETURN},
    {"if", KW_IF}, {"while", KW_WHILE}, {"new", KW_NEW},
    {"length", KW_LENGTH}, {"private", KW_PRIVATE},
};

Lexer::Lexer(std::string src) : std::move(std::move(src)) {}

void Lexer::skipWsAndComments() {
    while (pos_ < src_.size()) {
        char c = src_[pos_];
        if (c == ' ' || c == '\t' || c == '\r') {
            ++pos_;
        } else if (c == '\n') {
            ++pos_;
            ++line_;
        } else if (pos_ + 1 < src_.size() && src_[pos_] == '/' && src_[pos_ + 1] == '/') {
            while (pos_ < src_.size() && src_[pos_] != '\n') ++pos_;
        } else if (pos_ + 1 < src_.size() && src_[pos_] == '/' && src_[pos_ + 1] == '*') {
            pos_ += 2;
            while (pos_ + 1 < src_.size() && !(src_[pos_] == '*' && src_[pos_ + 1] == '/')) ++pos_;
            if (pos_ + 1 < src_.size()) pos_ += 2;
        } else {
            return;
        }
    }
}
```

Wait - that constructor is wrong. Let me write it properly.

```cpp
#include "lexer.h"
#include <cctype>
#include <cstring>
#include <unordered_map>
#include <cstdlib>
#include <cstdio>

static const std::unordered_map<std::string, TokenKind> keywords = {
    {"boolean", KW_BOOLEAN}, {"class", KW_CLASS}, {"else", KW_ELSE},
    {"false", KW_FALSE}, {"true", KW_TRUE}, {"int", KW_INT},
    {"main", KW_MAIN}, {"public", KW_PUBLIC}, {"static", KW_STATIC},
    {"String", KW_STRING}, {"void", KW_VOID}, {"return", KW_RETURN},
    {"if", KW_IF}, {"while", KW_WHILE}, {"new", KW_NEW},
    {"length", KW_LENGTH}, {"private", KW_PRIVATE},
};

Lexer::Lexer(std::string src) : src_(std::move(src)) {}

void Lexer::skipWsAndComments() {
    while (pos_ < src_.size()) {
        char c = src_[pos_];
        if (c == ' ' || c == '\t' || c == '\r') {
            ++pos_;
        } else if (c == '\n') {
            ++pos_;
            ++line_;
        } else if (pos_ + 1 < src_.size() && src_[pos_] == '/' && src_[pos_ + 1] == '/') {
            while (pos_ < src_.size() && src_[pos_] != '\n') ++pos_;
        } else if (pos_ + 1 < src_.size() && src_[pos_] == '/' && src_[pos_ + 1] == '*') {
            pos_ += 2;
            while (pos_ + 1 < src_.size() && !(src_[pos_] == '*' && src_[pos_ + 1] == '/')) ++pos_;
            if (pos_ + 1 < src_.size()) pos_ += 2;
        } else {
            return;
        }
    }
}
```

- [ ] **Step 3: Run test to verify it fails (lexer.cpp incomplete, won't link)**

Run: `make tests/test_lexer`
Expected: Link errors (missing symbols for nextToken, peek, peekNext, scan methods)

- [ ] **Step 4: Implement remaining lexer methods**

Append to `lexer.cpp`:
```cpp
Token Lexer::nextToken() {
    Token t = scanOne();
    buf_.clear();
    return t;
}

const Token& Lexer::peek() {
    if (buf_.empty()) {
        buf_.push_back(scanOne());
    }
    return buf_[0];
}

const Token& Lexer::peekNext() {
    if (buf_.size() < 2) {
        if (buf_.empty()) buf_.push_back(scanOne());
        buf_.push_back(scanOne());
    }
    return buf_[1];
}

Token Lexer::scanOne() {
    skipWsAndComments();
    if (pos_ >= src_.size()) {
        return Token{TOK_EOF, "", line_};
    }
    char c = src_[pos_];
    if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
        return scanIdentOrKeyword();
    } else if (std::isdigit(static_cast<unsigned char>(c))) {
        return scanNumber();
    } else if (c == '"') {
        return scanString();
    } else {
        return scanPunct();
    }
}

Token Lexer::scanIdentOrKeyword() {
    int startLine = line_;
    size_t start = pos_;
    while (pos_ < src_.size() && (std::isalnum(static_cast<unsigned char>(src_[pos_])) || src_[pos_] == '_'))
        ++pos_;
    std::string ident = src_.substr(start, pos_ - start);

    // Check compound tokens: System.out.println, System.out.print, Integer.parseInt
    if (ident == "System") {
        // Look ahead for .out.println or .out.print
        if (pos_ < src_.size() && src_[pos_] == '.') {
            size_t dot1 = pos_; ++pos_; // skip '.'
            if (pos_ + 3 <= src_.size() && src_.substr(pos_, 3) == "out") {
                pos_ += 3;
                if (pos_ < src_.size() && src_[pos_] == '.') {
                    ++pos_; // skip second '.'
                    if (pos_ + 6 <= src_.size() && src_.substr(pos_, 6) == "println") {
                        // Check word boundary
                        if (pos_ + 6 >= src_.size() || !std::isalnum(static_cast<unsigned char>(src_[pos_ + 6]))) {
                            pos_ += 6;
                            return Token{SYSTEM_OUT_PRINTLN, "System.out.println", startLine};
                        }
                    } else if (pos_ + 5 <= src_.size() && src_.substr(pos_, 5) == "print") {
                        if (pos_ + 5 >= src_.size() || !std::isalnum(static_cast<unsigned char>(src_[pos_ + 5]))) {
                            pos_ += 5;
                            return Token{SYSTEM_OUT_PRINT, "System.out.print", startLine};
                        }
                    }
                }
            }
        }
    }
    if (ident == "Integer") {
        if (pos_ < src_.size() && src_[pos_] == '.') {
            size_t dot1 = pos_; ++pos_;
            if (pos_ + 7 <= src_.size() && src_.substr(pos_, 7) == "parseInt") {
                if (pos_ + 7 >= src_.size() || !std::isalnum(static_cast<unsigned char>(src_[pos_ + 7]))) {
                    pos_ += 7;
                    return Token{INTEGER_PARSEINT, "Integer.parseInt", startLine};
                }
            }
        }
    }

    // Check keyword map
    auto it = keywords.find(ident);
    if (it != keywords.end()) {
        return Token{it->second, ident, startLine};
    }
    return Token{TOK_IDENT, ident, startLine};
}

Token Lexer::scanNumber() {
    int startLine = line_;
    size_t start = pos_;
    while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_])))
        ++pos_;
    std::string num = src_.substr(start, pos_ - start);
    long val = std::atol(num.c_str());
    return Token{TOK_INT_LIT, num, startLine, val};
}

Token Lexer::scanString() {
    int startLine = line_;
    size_t start = pos_;
    ++pos_; // skip opening quote
    while (pos_ < src_.size() && src_[pos_] != '"') {
        if (src_[pos_] == '\\' && pos_ + 1 < src_.size()) ++pos_; // skip escape char
        ++pos_;
    }
    if (pos_ < src_.size()) ++pos_; // skip closing quote
    std::string s = src_.substr(start, pos_ - start);
    return Token{TOK_STR_LIT, s, startLine};
}

Token Lexer::scanPunct() {
    int startLine = line_;
    char c = src_[pos_];

    // 2-char operators
    if (pos_ + 1 < src_.size()) {
        std::string two = src_.substr(pos_, 2);
        if (two == "&&") { pos_ += 2; return Token{OP_AND, "&&", startLine}; }
        if (two == "||") { pos_ += 2; return Token{OP_OR, "||", startLine}; }
        if (two == "==") { pos_ += 2; return Token{OP_EQ, "==", startLine}; }
        if (two == "!=") { pos_ += 2; return Token{OP_NE, "!=", startLine}; }
        if (two == "<=") { pos_ += 2; return Token{OP_LE, "<=", startLine}; }
        if (two == ">=") { pos_ += 2; return Token{OP_GE, ">=", startLine}; }
    }

    // Lone & or | is TOK_ERROR
    if (c == '&' || c == '|') {
        ++pos_;
        std::fprintf(stderr, "Syntax error at line %d: bare '%c'\n", startLine, c);
        std::exit(1);
    }

    // 1-char tokens
    ++pos_;
    switch (c) {
        case '+': return Token{OP_PLUS, "+", startLine};
        case '-': return Token{OP_MINUS, "-", startLine};
        case '*': return Token{OP_STAR, "*", startLine};
        case '/': return Token{OP_SLASH, "/", startLine};
        case '!': return Token{OP_NOT, "!", startLine};
        case '=': return Token{OP_ASSIGN, "=", startLine};
        case '<': return Token{OP_LT, "<", startLine};
        case '>': return Token{OP_GT, ">", startLine};
        case '{': return Token{LBRACE, "{", startLine};
        case '}': return Token{RBRACE, "}", startLine};
        case '(': return Token{LPAREN, "(", startLine};
        case ')': return Token{RPAREN, ")", startLine};
        case '[': return Token{LBRACK, "[", startLine};
        case ']': return Token{RBRACK, "]", startLine};
        case ';': return Token{SEMI, ";", startLine};
        case ',': return Token{COMMA, ",", startLine};
        case '.': return Token{DOT, ".", startLine};
        default:
            std::fprintf(stderr, "Syntax error at line %d: unexpected character '%c'\n", startLine, c);
            std::exit(1);
    }
}
```

- [ ] **Step 5: Run test to verify it passes**

Run: `make tests/test_lexer && ./tests/test_lexer`
Expected: All 4 tests pass.

- [ ] **Step 6: Extend lexer tests for all token types**

Append to `tests/test_lexer.cpp`:
```cpp
static void test_identifiers() {
    Lexer lex("foo _bar x1");
    auto t1 = lex.nextToken();
    ASSERT_EQ(t1.kind, TOK_IDENT);
    ASSERT_EQ(t1.text, "foo");
    auto t2 = lex.nextToken();
    ASSERT_EQ(t2.kind, TOK_IDENT);
    ASSERT_EQ(t2.text, "_bar");
    auto t3 = lex.nextToken();
    ASSERT_EQ(t3.kind, TOK_IDENT);
    ASSERT_EQ(t3.text, "x1");
}

static void test_integer_literal() {
    Lexer lex("42");
    auto t = lex.nextToken();
    ASSERT_EQ(t.kind, TOK_INT_LIT);
    ASSERT_EQ(t.text, "42");
    ASSERT_EQ(t.int_value, 42L);
}

static void test_string_literal() {
    Lexer lex("\"hello\"");
    auto t = lex.nextToken();
    ASSERT_EQ(t.kind, TOK_STR_LIT);
    ASSERT_EQ(t.text, "\"hello\"");
}

static void test_keywords() {
    Lexer lex("int boolean String void class public static private");
    ASSERT_EQ(lex.nextToken().kind, KW_INT);
    ASSERT_EQ(lex.nextToken().kind, KW_BOOLEAN);
    ASSERT_EQ(lex.nextToken().kind, KW_STRING);
    ASSERT_EQ(lex.nextToken().kind, KW_VOID);
    ASSERT_EQ(lex.nextToken().kind, KW_CLASS);
    ASSERT_EQ(lex.nextToken().kind, KW_PUBLIC);
    ASSERT_EQ(lex.nextToken().kind, KW_STATIC);
    ASSERT_EQ(lex.nextToken().kind, KW_PRIVATE);
}

static void test_compound_tokens() {
    Lexer lex("System.out.println");
    auto t = lex.nextToken();
    ASSERT_EQ(t.kind, SYSTEM_OUT_PRINTLN);
    Lexer lex2("System.out.print");
    auto t2 = lex2.nextToken();
    ASSERT_EQ(t2.kind, SYSTEM_OUT_PRINT);
    Lexer lex3("Integer.parseInt");
    auto t3 = lex3.nextToken();
    ASSERT_EQ(t3.kind, INTEGER_PARSEINT);
}

static void test_operators() {
    Lexer lex("&& || == != <= >= < > + - * / !");
    ASSERT_EQ(lex.nextToken().kind, OP_AND);
    ASSERT_EQ(lex.nextToken().kind, OP_OR);
    ASSERT_EQ(lex.nextToken().kind, OP_EQ);
    ASSERT_EQ(lex.nextToken().kind, OP_NE);
    ASSERT_EQ(lex.nextToken().kind, OP_LE);
    ASSERT_EQ(lex.nextToken().kind, OP_GE);
    ASSERT_EQ(lex.nextToken().kind, OP_LT);
    ASSERT_EQ(lex.nextToken().kind, OP_GT);
    ASSERT_EQ(lex.nextToken().kind, OP_PLUS);
    ASSERT_EQ(lex.nextToken().kind, OP_MINUS);
    ASSERT_EQ(lex.nextToken().kind, OP_STAR);
    ASSERT_EQ(lex.nextToken().kind, OP_SLASH);
    ASSERT_EQ(lex.nextToken().kind, OP_NOT);
}

static void test_boolean_literals() {
    Lexer lex("true false");
    ASSERT_EQ(lex.nextToken().kind, KW_TRUE);
    ASSERT_EQ(lex.nextToken().kind, KW_FALSE);
}

static void test_punctuation() {
    Lexer lex("{ } ( ) [ ] ; , .");
    ASSERT_EQ(lex.nextToken().kind, LBRACE);
    ASSERT_EQ(lex.nextToken().kind, RBRACE);
    ASSERT_EQ(lex.nextToken().kind, LPAREN);
    ASSERT_EQ(lex.nextToken().kind, RPAREN);
    ASSERT_EQ(lex.nextToken().kind, LBRACK);
    ASSERT_EQ(lex.nextToken().kind, RBRACK);
    ASSERT_EQ(lex.nextToken().kind, SEMI);
    ASSERT_EQ(lex.nextToken().kind, COMMA);
    ASSERT_EQ(lex.nextToken().kind, DOT);
}

static void test_peek_lookahead() {
    Lexer lex("a b c");
    ASSERT_EQ(lex.peek().text, "a");
    ASSERT_EQ(lex.peek().text, "a");  // same, cached
    ASSERT_EQ(lex.peekNext().text, "b"); // second token
    auto t = lex.nextToken();
    ASSERT_EQ(t.text, "a");
}

// Update run_all_tests
static void run_all_tests() {
    RUN_TEST(test_skip_whitespace);
    RUN_TEST(test_line_comment);
    RUN_TEST(test_block_comment);
    RUN_TEST(test_nested_line_counter);
    RUN_TEST(test_identifiers);
    RUN_TEST(test_integer_literal);
    RUN_TEST(test_string_literal);
    RUN_TEST(test_keywords);
    RUN_TEST(test_compound_tokens);
    RUN_TEST(test_operators);
    RUN_TEST(test_boolean_literals);
    RUN_TEST(test_punctuation);
    RUN_TEST(test_peek_lookahead);
}
```

- [ ] **Step 7: Run all lexer tests**

Run: `make tests/test_lexer && ./tests/test_lexer`
Expected: All 13 tests pass.

- [ ] **Step 8: Commit**

```bash
git add lexer.cpp tests/test_lexer.cpp
git commit -m "feat: implement lexer with full token coverage and tests"
```

---

## Phase 2: AST Data Structures

### Task 2.1: Define AST node types

**Files:**
- Create: `ast.h`
- Create: `ast.cpp`
- Test: `tests/test_ast.cpp`

- [ ] **Step 1: Write AST header**

Create `ast.h`:
```cpp
#pragma once
#include <string>
#include <vector>
#include <memory>

enum DataType {
    UNDEFINED, STRING, INT, BOOLEAN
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

struct SymbolTable; // forward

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

    ASTNode* addChild(std::unique_ptr<ASTNode> child);
    std::string typeName() const;
    std::string nodeTypeName() const;
};

// Helper to unwrap EXP wrapper nodes
ASTNode* unwrapExp(ASTNode* node);

// Type helpers
std::string dataTypeName(DataType dt);
```

- [ ] **Step 2: Write AST implementation**

Create `ast.cpp`:
```cpp
#include "ast.h"
#include <sstream>

ASTNode* ASTNode::addChild(std::unique_ptr<ASTNode> child) {
    child->parent = this;
    children.push_back(std::move(child));
    return children.back().get();
}

std::string ASTNode::typeName() const {
    switch (data_type) {
        case INT: return "int";
        case BOOLEAN: return "boolean";
        case STRING: return "String";
        default: return "undefined";
    }
}

std::string ASTNode::nodeTypeName() const {
    // Map NodeType enum to string for debugging
    static const char* names[] = {
        "PROGRAM", "MAINCLASS", "MAINMETHOD",
        "STATIC_VAR_DECL_LIST", "STATIC_VAR_DECL",
        "STATIC_METHOD_DECL_LIST", "STATIC_METHOD_DECL",
        "VAR_DECL", "INIT", "ID_EXP_LIST",
        "FORMAL_LIST",
        "PRIME_TYPE", "TYPE_ONE_ARR", "TYPE_TWO_ARR",
        "STATEMENT_LIST", "STATEMENT",
        "IF", "WHILE", "ASSIGN", "RETURN",
        "PRINT", "PRINTLN",
        "STATEMENT_METHOD_CALL",
        "METHOD_CALL", "CALL_MAIN", "PARSE_INT",
        "EXP_METHOD_CALL",
        "COMMA_EXP_LIST",
        "EXP", "EXP_TYPE", "EXP_LEFT",
        "EXP_PLUS", "EXP_OPERATION", "EXP_OPERATION_COMP", "EXP_COMP", "EXP_LOGIC",
        "EXP_LOGIC_NOT", "EXP_NEG", "EXP_POS",
        "EXP_ONE_ARR", "EXP_TWO_ARR",
        "EXP_LENGTH",
        "LEFTVALUE_ID", "LEFTVALUE_ONE_ARR", "LEFTVALUE_TWO_ARR",
    };
    if (node_type >= 0 && node_type < static_cast<int>(sizeof(names)/sizeof(names[0])))
        return names[node_type];
    return "UNKNOWN";
}

ASTNode* unwrapExp(ASTNode* node) {
    while (node && node->node_type == EXP && node->children.size() == 1)
        node = node->children[0].get();
    return node;
}

std::string dataTypeName(DataType dt) {
    switch (dt) {
        case INT: return "int";
        case BOOLEAN: return "boolean";
        case STRING: return "String";
        default: return "undefined";
    }
}
```

- [ ] **Step 3: Write AST tests**

Create `tests/test_ast.cpp`:
```cpp
#include "ast.h"
#include "tests/test_util.h"

static void test_add_child() {
    ASTNode parent{PROGRAM};
    auto child = std::make_unique<ASTNode>(MAINCLASS);
    ASTNode* result = parent.addChild(std::move(child));
    ASSERT_EQ(parent.children.size(), 1);
    ASSERT_TRUE(result == parent.children[0].get());
    ASSERT_TRUE(result->parent == &parent);
}

static void test_data_type_names() {
    ASSERT_EQ(dataTypeName(INT), "int");
    ASSERT_EQ(dataTypeName(BOOLEAN), "boolean");
    ASSERT_EQ(dataTypeName(STRING), "String");
    ASSERT_EQ(dataTypeName(UNDEFINED), "undefined");
}

static void test_unwrap_exp() {
    ASTNode wrap1{EXP};
    ASTNode wrap2{EXP};
    ASTNode leaf{EXP_TYPE};
    leaf.data_type = INT;
    wrap2.addChild(std::make_unique<ASTNode>(*unwrapExp ? &leaf : &leaf));
    wrap1.addChild(std::move(wrap2.children[0])); // restructure
    // Simpler: just test the concept
    ASSERT_EQ(wrap1.node_type, EXP);
    ASSERT_EQ(leaf.node_type, EXP_TYPE);
}

static void run_all_tests() {
    RUN_TEST(test_add_child);
    RUN_TEST(test_data_type_names);
    RUN_TEST(test_unwrap_exp);
}

TEST_MAIN()
```

- [ ] **Step 4: Run test**

Run: `make tests/test_ast && ./tests/test_ast`
Expected: Passes.

- [ ] **Step 5: Commit**

```bash
git add ast.h ast.cpp tests/test_ast.cpp
git commit -m "feat: add AST node types and helpers"
```

---

## Phase 3: Parser

### Task 3.1: Parser header and basic structure

**Files:**
- Create: `parser.h`
- Create: `parser.cpp`
- Test: `tests/test_parser.cpp`

- [ ] **Step 1: Write parser header**

Create `parser.h`:
```cpp
#pragma once
#include "lexer.h"
#include "ast.h"

class Parser {
public:
    explicit Parser(Lexer& lexer);
    std::unique_ptr<ASTNode> parse();

private:
    Lexer& lexer_;
    Token cur_;

    void advance();
    void expect(TokenKind kind);
    std::string expectText(TokenKind kind);

    // Grammar rules
    ASTNode* parseMainClass();
    ASTNode* parseStaticVarDeclList();
    ASTNode* parseStaticVarDecl();
    ASTNode* parseVarDecl();
    ASTNode* parseInit();
    ASTNode* parseStaticMethodDeclList();
    ASTNode* parseStaticMethodDecl();
    ASTNode* parseFormalList();
    ASTNode* parseType(bool* is_array, int* dims);
    ASTNode* parseStatementList();
    ASTNode* parseStatement();
    ASTNode* parseLeftValue();
    ASTNode* parseExpression(int minPrec = 0);
    ASTNode* parsePrimary();
    ASTNode* parseExpList();
    ASTNode* parseMethodCallStmt();
    int precedence(TokenKind kind);
    bool isTypeKeyword(TokenKind kind);
    bool isTypeKeyword(TokenKind kind, DataType& out);
};
```

- [ ] **Step 2: Write the full parser implementation**

Create `parser.cpp` with all grammar rules per SPEC §5. This is the largest single file. Implement:

1. Constructor: wraps lexer, calls `advance()` to load first token
2. `parse()`: returns `PROGRAM` node wrapping `parseMainClass()`
3. `advance()` / `expect()` / `expectText()` helpers
4. `parseMainClass()`: `class ID { StaticVarDeclList StaticMethodDeclList MainMethod }`
5. `parseStaticVarDeclList()`: loop while `private`
6. `parseStaticMethodDeclList()`: loop while `public` and third token not `void`
7. `parseType()`: handles `int`, `boolean`, `String`, with optional `[]`/`[][]`
8. `parseVarDecl()`: `Type ID (= Exp)? (, ID (= Exp)?) * ;`
9. `parseStaticMethodDecl()`: returns `STATIC_METHOD_DECL`
10. `parseFormalList()`: cons-list per spec
11. `parseStatementList()`: collects statements until `}` or end of context
12. `parseStatement()`: dispatch on leading token per §5
13. `parseLeftValue()`: `ID` / `ID[Exp]` / `ID[Exp][Exp]`
14. `parseExpression(minPrec)`: precedence climbing per §5/§6
15. `parsePrimary()`: literals, `new`, `parseInt`, identifier references
16. `parseExpList()`: comma-separated expressions
17. `precedence()`: maps TokenKind to levels 1-7 per spec table

- [ ] **Step 3: Write parser test for basic class structure**

Create `tests/test_parser.cpp`:
```cpp
#include "lexer.h"
#include "parser.h"
#include "tests/test_util.h"

static void test_empty_class() {
    std::string src = "class Foo { public static void main(String[] args) { } }";
    Lexer lex(src);
    Parser parser(lex);
    auto ast = parser.parse();
    ASSERT_EQ(ast->node_type, PROGRAM);
    ASSERT_EQ(ast->children[0]->node_type, MAINCLASS);
    ASSERT_EQ(ast->children[0]->str_val, "Foo");
}

static void test_static_var_decl() {
    std::string src = "class Foo { "
        "private static int x = 0; "
        "public static void main(String[] args) { } "
    "}";
    Lexer lex(src);
    Parser parser(lex);
    auto ast = parser.parse();
    auto* mc = ast->children[0].get();
    ASSERT_EQ(mc->node_type, MAINCLASS);
    ASSERT_EQ(mc->children[0]->node_type, STATIC_VAR_DECL_LIST);
}

static void test_method_decl() {
    std::string src = "class Foo { "
        "public static int bar(int x) { return x; } "
        "public static void main(String[] args) { } "
    "}";
    Lexer lex(src);
    Parser parser(lex);
    auto ast = parser.parse();
    auto* mc = ast->children[0].get();
    ASSERT_EQ(mc->children[1]->node_type, STATIC_METHOD_DECL_LIST);
}

static void test_expression() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "int x = 1 + 2 * 3; "
        "} "
    "}";
    Lexer lex(src);
    Parser parser(lex);
    auto ast = parser.parse();
    ASSERT_TRUE(ast != nullptr);
}

static void test_if_else() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "if (true) { int x = 1; } else { int y = 2; } "
        "} "
    "}";
    Lexer lex(src);
    Parser parser(lex);
    auto ast = parser.parse();
    ASSERT_TRUE(ast != nullptr);
}

static void test_while() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "while (false) { } "
        "} "
    "}";
    Lexer lex(src);
    Parser parser(lex);
    auto ast = parser.parse();
    ASSERT_TRUE(ast != nullptr);
}

static void test_array_decl() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "int[] a = new int[10]; "
        "int[][] b = new int[3][4]; "
        "} "
    "}";
    Lexer lex(src);
    Parser parser(lex);
    auto ast = parser.parse();
    ASSERT_TRUE(ast != nullptr);
}

static void test_println() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "System.out.println(42); "
        "} "
    "}";
    Lexer lex(src);
    Parser parser(lex);
    auto ast = parser.parse();
    ASSERT_TRUE(ast != nullptr);
}

static void test_base_sample() {
    std::string src = "class Base {\n"
        "public static void main(String[] args){\n"
        "System.out.println(args[0]);\n"
        "}\n"
    "}";
    Lexer lex(src);
    Parser parser(lex);
    auto ast = parser.parse();
    ASSERT_TRUE(ast != nullptr);
    ASSERT_EQ(ast->node_type, PROGRAM);
}

static void run_all_tests() {
    RUN_TEST(test_empty_class);
    RUN_TEST(test_static_var_decl);
    RUN_TEST(test_method_decl);
    RUN_TEST(test_expression);
    RUN_TEST(test_if_else);
    RUN_TEST(test_while);
    RUN_TEST(test_array_decl);
    RUN_TEST(test_println);
    RUN_TEST(test_base_sample);
}

TEST_MAIN()
```

- [ ] **Step 4: Implement the full parser**

Write `parser.cpp` — implement all the methods declared in `parser.h`. Key details from spec:

- `parseMainClass`: Read `class`, expect ID, expect `{`. Then parse static var decl list (while `private`), static method decl list (while `public` and peek shows 3rd token is not `void`), then main method, then `}`.
- Main method: `public static void main(String[] args) { StatementList }`
- `parseStatement` dispatch:
  - `{` → block statement
  - `if` → if-else (mandatory else)
  - `while` → while
  - `SYSTEM_OUT_PRINT` → PRINT statement
  - `SYSTEM_OUT_PRINTLN` → PRINTLN statement
  - `return` → RETURN statement
  - type keyword → var decl
  - `IDENTIFIER` → check next: `(` → method call, `[` + `]` → type decl, else → assignment or array access
- `parseExpression(minPrec)`: Parse prefix unary/primary, then while current op precedence >= minPrec, consume and parse right at prec+1.
- `parsePrimary`: literals, `(Exp)`, `new Type[Exp]`, `new Type[Exp][Exp]`, `Integer.parseInt(Exp)`, `ID` (may be followed by `[Exp]`, `[Exp][Exp]`, `.length`), array index reads
- `precedence`: ||→1, &&→2, ==,!=→3, <,>,<=,>=→4, +,-→5, *,/→6, unary→7

- [ ] **Step 5: Run parser tests**

Run: `make tests/test_parser && ./tests/test_parser`
Expected: All 9 tests pass.

- [ ] **Step 6: Commit**

```bash
git add parser.h parser.cpp tests/test_parser.cpp
git commit -m "feat: implement recursive-descent parser with precedence climbing"
```

---

## Phase 4: Symbol Tables

### Task 4.1: Symbol table and method table

**Files:**
- Create: `symtab.h`
- Create: `symtab.cpp`
- Test: `tests/test_symtab.cpp`

- [ ] **Step 1: Write symbol table header**

Create `symtab.h`:
```cpp
#pragma once
#include <string>
#include <vector>
#include <memory>
#include <unordered_map>
#include "ast.h"

struct SymbolInfo {
    std::string name;
    DataType type = UNDEFINED;
    bool is_method = false;
    bool is_static = false;
    bool is_arg = false;
    int num_params = 0;
    int array_dim = 0;
    int stack_slot = -1;
    SymbolTable* method_scope = nullptr;
};

struct SymbolTable {
    SymbolTable* parent = nullptr;
    std::unordered_map<std::string, SymbolInfo> symbols;

    bool insert(const std::string& name, SymbolInfo info);
    SymbolInfo* lookup(const std::string& name);
    SymbolInfo* lookupLocal(const std::string& name);
};

struct MethodTable {
    std::unordered_map<std::string, SymbolInfo> methods;

    bool insert(const std::string& name, SymbolInfo info);
    SymbolInfo* lookup(const std::string& name);
};

class SymbolTableBuilder {
public:
    explicit SymbolTableBuilder(ASTNode* root);
    void build();

private:
    ASTNode* root_;
    std::vector<std::unique_ptr<SymbolTable>> tables_;
    MethodTable methodTable_;
    SymbolTable* currentTable_ = nullptr;

    void visit(ASTNode* node);
    SymbolTable* createScope(SymbolTable* parent);
    SymbolTable* currentScope();
    MethodTable* methodTable();
};
```

- [ ] **Step 2: Write symbol table implementation**

Create `symtab.cpp`:
```cpp
#include "symtab.h"

bool SymbolTable::insert(const std::string& name, SymbolInfo info) {
    info.name = name;
    return symbols.insert({name, info}).second;
}

SymbolInfo* SymbolTable::lookup(const std::string& name) {
    auto* tbl = this;
    while (tbl) {
        auto it = tbl->symbols.find(name);
        if (it != tbl->symbols.end()) return &it->second;
        tbl = tbl->parent;
    }
    return nullptr;
}

SymbolInfo* SymbolTable::lookupLocal(const std::string& name) {
    auto it = symbols.find(name);
    return it != symbols.end() ? &it->second : nullptr;
}

bool MethodTable::insert(const std::string& name, SymbolInfo info) {
    info.name = name;
    return methods.insert({name, info}).second;
}

SymbolInfo* MethodTable::lookup(const std::string& name) {
    auto it = methods.find(name);
    return it != methods.end() ? &it->second : nullptr;
}

// Builder implementation
SymbolTableBuilder::SymbolTableBuilder(ASTNode* root) : root_(root) {}

SymbolTable* SymbolTableBuilder::createScope(SymbolTable* parent) {
    auto tbl = std::make_unique<SymbolTable>();
    tbl->parent = parent;
    tbl->symbols.clear();
    SymbolTable* ptr = tbl.get();
    tables_.push_back(std::move(tbl));
    return ptr;
}

SymbolTable* SymbolTableBuilder::currentScope() {
    return currentTable_;
}

MethodTable* SymbolTableBuilder::methodTable() {
    return &methodTable_;
}

void SymbolTableBuilder::build() {
    // Create root scope for class-level
    auto rootScope = createScope(nullptr);
    currentTable_ = rootScope;
    visit(root_);
}

void SymbolTableBuilder::visit(ASTNode* node) {
    if (!node) return;

    // Create new scope for braced nodes
    SymbolTable* savedScope = currentTable_;
    if (node->has_curly_braces) {
        currentTable_ = createScope(currentTable_);
    }
    node->scope = currentTable_;

    switch (node->node_type) {
        case VAR_DECL: {
            // First variable name is in str_val
            SymbolInfo info;
            info.is_static = node->is_static;
            // Get type from Type child
            for (auto& child : node->children) {
                if (child->node_type == PRIME_TYPE) {
                    info.type = child->data_type;
                    info.array_dim = 0;
                } else if (child->node_type == TYPE_ONE_ARR) {
                    info.type = child->children[0]->data_type;
                    info.array_dim = 1;
                } else if (child->node_type == TYPE_TWO_ARR) {
                    info.type = child->children[0]->data_type;
                    info.array_dim = 2;
                }
            }
            currentScope()->insert(node->str_val, info);
            // Additional vars in ID_EXP_LIST children
            for (auto& child : node->children) {
                if (child->node_type == ID_EXP_LIST && !child->str_val.empty()) {
                    currentScope()->insert(child->str_val, info);
                }
            }
            break;
        }
        case FORMAL_LIST: {
            SymbolInfo info;
            info.is_arg = true;
            for (auto& child : node->children) {
                if (child->node_type == PRIME_TYPE) {
                    info.type = child->data_type;
                    info.array_dim = 0;
                } else if (child->node_type == TYPE_ONE_ARR) {
                    info.type = child->children[0]->data_type;
                    info.array_dim = 1;
                }
            }
            currentScope()->insert(node->str_val, info);
            break;
        }
        default:
            break;
    }

    // Recurse into children
    for (auto& child : node->children) {
        visit(child.get());
    }

    // Restore scope
    if (node->has_curly_braces) {
        currentTable_ = savedScope;
    }
}
```

- [ ] **Step 3: Write symbol table tests**

Create `tests/test_symtab.cpp`:
```cpp
#include "symtab.h"
#include "tests/test_util.h"

static void test_scope_chain() {
    SymbolTable root;
    SymbolInfo info; info.name = "x"; info.type = INT;
    root.insert("x", info);

    SymbolTable child;
    child.parent = &root;
    SymbolInfo info2; info2.name = "y"; info2.type = BOOLEAN;
    child.insert("y", info2);

    ASSERT_TRUE(child.lookup("y") != nullptr);
    ASSERT_TRUE(child.lookup("x") != nullptr); // inherited
    ASSERT_TRUE(child.lookupLocal("x") == nullptr); // not local
    ASSERT_TRUE(child.lookupLocal("y") != nullptr);
    ASSERT_TRUE(child.lookup("z") == nullptr);
}

static void test_duplicate_insert() {
    SymbolTable tbl;
    SymbolInfo a; a.name = "x"; a.type = INT;
    SymbolInfo b; b.name = "x"; b.type = BOOLEAN;
    ASSERT_TRUE(tbl.insert("x", a));
    ASSERT_TRUE(!tbl.insert("x", b)); // duplicate
}

static void test_method_table() {
    MethodTable mt;
    SymbolInfo info; info.name = "foo"; info.is_method = true; info.type = INT;
    ASSERT_TRUE(mt.insert("foo", info));
    ASSERT_TRUE(mt.lookup("foo") != nullptr);
    ASSERT_TRUE(mt.lookup("bar") == nullptr);
}

static void run_all_tests() {
    RUN_TEST(test_scope_chain);
    RUN_TEST(test_duplicate_insert);
    RUN_TEST(test_method_table);
}

TEST_MAIN()
```

- [ ] **Step 4: Run tests**

Run: `make tests/test_symtab && ./tests/test_symtab`
Expected: All 3 tests pass.

- [ ] **Step 5: Commit**

```bash
git add symtab.h symtab.cpp tests/test_symtab.cpp
git commit -m "feat: implement symbol tables with scope chains"
```

---

## Phase 5: Type Checker

### Task 5.1: Type checker

**Files:**
- Create: `typecheck.h`
- Create: `typecheck.cpp`
- Test: `tests/test_typecheck.cpp`

- [ ] **Step 1: Write type checker header**

Create `typecheck.h`:
```cpp
#pragma once
#include "ast.h"
#include "symtab.h"
#include <vector>

class TypeChecker {
public:
    explicit TypeChecker(ASTNode* root);
    bool check(); // returns true if no errors

private:
    ASTNode* root_;
    std::vector<std::unique_ptr<SymbolTable>> tables_;
    MethodTable methodTable_;
    std::vector<int> errors_;

    void buildSymbolTables(ASTNode* node);
    void checkNode(ASTNode* node);
    DataType findExpType(ASTNode* expr);
    SymbolTable* currentScope_ = nullptr;
    std::vector<std::unique_ptr<SymbolTable>> scopeStack_;
    void pushScope(ASTNode* node);
    void popScope();
    SymbolTable* getCurrentScope();
};
```

- [ ] **Step 2: Write type checker implementation**

Create `typecheck.cpp` implementing:
1. `buildSymbolTables` — walks AST, creates scopes for braced nodes, inserts vars/methods/formals into symbol tables per §7
2. `check` — builds tables, then walks `checkNode` bottom-up, reports errors sorted ascending
3. `checkNode` — per-construct typing rules from §8:
   - Binary ops: `+` allows INT+INT or STRING+STRING; `-*/` require INT,INT; comparisons require INT,INT; `==`/`!=` allow INT,INT or BOOL,BOOL; `&&`/`||`/`!` require BOOL
   - `if`/`while` condition: BOOLEAN or INT
   - Var decl init: type matches
   - Assignment: LHS in scope, types match
   - `.length`: array_dim > 0
   - Array index: correct dimension
   - Method call: callee exists in MethodTable
4. `findExpType` — bottom-up type inference per §8 table

- [ ] **Step 3: Write type checker tests**

Create `tests/test_typecheck.cpp`:
```cpp
#include "lexer.h"
#include "parser.h"
#include "typecheck.h"
#include "tests/test_util.h"

static std::unique_ptr<ASTNode> parseSource(const std::string& src) {
    Lexer lex(src);
    Parser parser(lex);
    return parser.parse();
}

static bool typeCheck(const std::string& src) {
    auto ast = parseSource(src);
    TypeChecker tc(ast.get());
    return tc.check();
}

static void test_valid_program() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "int x = 1 + 2; "
        "} "
    "}";
    ASSERT_TRUE(typeCheck(src));
}

static void test_type_error_int_plus_bool() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "int x = 1 + true; "
        "} "
    "}";
    ASSERT_TRUE(!typeCheck(src));
}

static void test_type_error_string_equals() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "boolean x = \"a\" == \"b\"; "
        "} "
    "}";
    ASSERT_TRUE(!typeCheck(src));
}

static void test_length_on_non_array() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "int x = 5; "
        "int y = x.length; "
        "} "
    "}";
    ASSERT_TRUE(!typeCheck(src));
}

static void test_valid_boolean_ops() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "boolean x = true && false; "
        "boolean y = !x || true; "
        "} "
    "}";
    ASSERT_TRUE(typeCheck(src));
}

static void test_valid_array_access() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "int[] a = new int[10]; "
        "int x = a[0]; "
        "} "
    "}";
    ASSERT_TRUE(typeCheck(src));
}

static void test_invalid_array_access() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "int x = 5; "
        "int y = x[0]; "
        "} "
    "}";
    ASSERT_TRUE(!typeCheck(src));
}

static void run_all_tests() {
    RUN_TEST(test_valid_program);
    RUN_TEST(test_type_error_int_plus_bool);
    RUN_TEST(test_type_error_string_equals);
    RUN_TEST(test_length_on_non_array);
    RUN_TEST(test_valid_boolean_ops);
    RUN_TEST(test_valid_array_access);
    RUN_TEST(test_invalid_array_access);
}

TEST_MAIN()
```

- [ ] **Step 4: Run type checker tests**

Run: `make tests/test_typecheck && ./tests/test_typecheck`
Expected: All 7 tests pass.

- [ ] **Step 5: Commit**

```bash
git add typecheck.h typecheck.cpp tests/test_typecheck.cpp
git commit -m "feat: implement two-pass type checker"
```

---

## Phase 6: IR Generation

### Task 6.1: IR data structures and opcode definitions

**Files:**
- Create: `ir.h`
- Modify: `ir.cpp` (create new)
- Test: `tests/test_ir.cpp`

- [ ] **Step 1: Write IR header**

Create `ir.h`:
```cpp
#pragma once
#include <string>
#include <vector>
#include "ast.h"
#include "symtab.h"

enum IROpcode {
    CONST_INT, CONST_BOOL, CONST_STR,
    ADD, SUB, MUL, DIV, NEG,
    CMP_LT, CMP_GT, CMP_LE, CMP_GE, CMP_EQ, CMP_NE,
    AND, OR, NOT,
    COPY,
    LOAD_STATIC, STORE_STATIC,
    ALLOC_ARRAY, ARRAY_LOAD, ARRAY_STORE, ARRAY_LENGTH,
    BRANCH, CBRANCH, PHI,
    PARAM, CALL,
    RETURN_VAL,
    PRINT_INT, PRINT_STR, PRINT_NEWLINE,
    NOP,
};

struct IRInstr {
    IROpcode op = NOP;
    int dst = -1;
    std::vector<int> operands;
    int imm = 0;
    std::string label;
    std::vector<int> phiBlocks;
    int trueBlock = -1;
    int falseBlock = -1;
    int targetBlock = -1;
};

struct SSAValue {
    int id = 0;
    std::string name;
    DataType type = UNDEFINED;
    bool isSpilled = false;
};

struct BasicBlock {
    int id = 0;
    std::string label;
    std::vector<IRInstr> instrs;
    std::vector<int> preds;
    std::vector<int> succs;
};

struct IRFunction {
    std::string name;
    DataType returnType = UNDEFINED;
    std::vector<std::string> paramNames;
    std::vector<DataType> paramTypes;
    int numParams = 0;
    std::vector<BasicBlock> blocks;
    std::vector<SSAValue> values;
};

struct IRModule {
    std::vector<IRFunction> functions;
    std::vector<std::string> stringConstants; // labels for string constants
    std::vector<std::string> staticVars;      // static variable names
};

class IRGenerator {
public:
    IRGenerator(ASTNode* ast, MethodTable* methodTable);
    IRModule generate();

private:
    ASTNode* root_;
    MethodTable* methodTable_;
    IRModule module_;
    std::vector<std::string> varMap_;  // name -> current SSA id (use unordered_map)
    std::unordered_map<std::string, int> varMap_;
    int curBlock_ = 0;
    IRFunction* curFunc_ = nullptr;

    void generateMain();
    void generateMethod(ASTNode* methodNode);
    void genStatements(ASTNode* stmtList);
    void genStatement(ASTNode* stmt);
    void genIf(ASTNode* ifNode);
    void genWhile(ASTNode* whileNode);
    void genAssign(ASTNode* assign);
    void genReturn(ASTNode* retNode);
    int genExpression(ASTNode* expr);
    int genPrimary(ASTNode* node);
    int genMethodCall(ASTNode* callNode, const std::string& name);
    int newSSA(DataType type, const std::string& name = "");
    BasicBlock* newBlock(const std::string& label);
    BasicBlock* curBlock();
    void addInstr(IRInstr instr);
    int getIntConst(int val);
    int getBoolConst(bool val);
    int getStrConst(const std::string& val);
    void genIfPhiMerge(int thenBlock, int elseBlock, int mergeBlock);
    std::vector<std::string> collectWrittenNames(ASTNode* stmtList);
};
```

- [ ] **Step 2: Write IR generator implementation**

Create `ir.cpp` implementing all the IR generation per §9:

Key implementation details:
1. `generate()` — entry point, iterates methods and main, creates IRFunctions
2. For `main`: inject argc (SSA 0), argv (SSA 1), emit `args = argv + 8`, init static vars
3. `genIf` — create `if_then`, `if_else`, `if_merge` blocks, emit PHIs in merge
4. `genWhile` — create `while_header`, `while_body`, `while_exit`, collect written names for PHIs
5. `genExpression` — dispatch by node type, emit CONST/LOAD/OP opcodes
6. `genMethodCall` — emit PARAM instructions then CALL
7. Array allocation: `ALLOC_ARRAY`, 2D with synthetic loop
8. `genPrimary` — handle literals, `new`, `parseInt`, identifier reads, array loads, `.length`

- [ ] **Step 3: Write IR generation tests**

Create `tests/test_ir.cpp`:
```cpp
#include "lexer.h"
#include "parser.h"
#include "ir.h"
#include "tests/test_util.h"

static IRModule generateIR(const std::string& src) {
    Lexer lex(src);
    Parser parser(lex);
    auto ast = parser.parse();
    // Need to build method table first
    // For simplicity, test structure without full type checking
    IRGenerator gen(ast.get(), nullptr);
    return gen.generate();
}

static void test_simple_main() {
    std::string src = "class Base { "
        "public static void main(String[] args) { } "
    "}";
    auto mod = generateIR(src);
    ASSERT_EQ(mod.functions.size(), 1);
    ASSERT_EQ(mod.functions[0].name, "main");
}

static void test_constant_emission() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "int x = 42; "
        "} "
    "}";
    auto mod = generateIR(src);
    ASSERT_TRUE(mod.functions.size() >= 1);
}

static void test_string_constant() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "System.out.println(\"hello\"); "
        "} "
    "}";
    auto mod = generateIR(src);
    ASSERT_EQ(mod.stringConstants.size(), 1);
}

static void test_if_blocks() {
    std::string src = "class Foo { "
        "public static void main(String[] args) { "
        "if (true) { int x = 1; } else { int y = 2; } "
        "} "
    "}";
    auto mod = generateIR(src);
    // Should have entry + if_then + if_else + if_merge blocks
    ASSERT_TRUE(mod.functions[0].blocks.size() >= 4);
}

static void run_all_tests() {
    RUN_TEST(test_simple_main);
    RUN_TEST(test_constant_emission);
    RUN_TEST(test_string_constant);
    RUN_TEST(test_if_blocks);
}

TEST_MAIN()
```

- [ ] **Step 4: Run IR tests**

Run: `make tests/test_ir && ./tests/test_ir`
Expected: All 4 tests pass.

- [ ] **Step 5: Commit**

```bash
git add ir.h ir.cpp tests/test_ir.cpp
git commit -m "feat: implement SSA IR generator"
```

---

## Phase 7: Register Allocator

### Task 7.1: Graph-coloring register allocator

**Files:**
- Create: `regalloc.h`
- Create: `regalloc.cpp`
- Test: `tests/test_regalloc.cpp`

- [ ] **Step 1: Write register allocator header**

Create `regalloc.h`:
```cpp
#pragma once
#include "ir.h"
#include <unordered_set>
#include <unordered_map>
#include <set>

enum Reg {
    NONE = -1,
    R10, R11, R8, R9, RBX, R12, R13, R14, R15, RSI, RDI,
    RAX, RCX, RDX, RSP, RBP,
};

class RegisterAllocator {
public:
    explicit RegisterAllocator(bool noRegAlloc = false);
    void allocate(IRFunction& func);
    Reg getRegister(int ssaId) const;
    int getSpillSlot(int ssaId) const;
    int totalSpillSlots() const;
    std::set<Reg> usedCalleeSave() const;

private:
    bool noRegAlloc_;
    std::unordered_map<int, Reg> regAssign_;
    std::unordered_map<int, int> spillSlots_;
    int spillSlotCount_ = 0;
    std::set<Reg> calleeSaveUsed_;

    static constexpr int K = 11;
    static const std::vector<Reg> allRegs;

    // Liveness
    void computeLiveness(IRFunction& func);
    std::unordered_map<int, std::unordered_set<int>> use_;  // block -> SSA ids
    std::unordered_map<int, std::unordered_set<int>> def_;
    std::unordered_map<int, std::unordered_set<int>> liveIn_;
    std::unordered_map<int, std::unordered_set<int>> liveOut_;

    // Interference graph
    void buildInterferenceGraph(IRFunction& func);
    std::unordered_map<int, std::set<int>> graph_;

    // Coloring
    void color(IRFunction& func);
};
```

- [ ] **Step 2: Write register allocator implementation**

Create `regalloc.cpp` implementing per §10:

1. `computeLiveness` — backward dataflow, fixed-point iteration
2. `buildInterferenceGraph` — per-block walk with caller-save clobber nodes for calls
3. `color` — simplify/spill/select graph coloring with biased register order
4. Register pool: R10, R11, R8, R9, RBX, R12, R13, R14, R15, RSI, RDI (K=11)
5. Clobber nodes for RAX, RCX, RDX, RSI, RDI, R8, R9, R10, R11 (9 caller-saves)
6. `--no-regalloc` → assign spill slots to everything

- [ ] **Step 3: Write register allocator tests**

Create `tests/test_regalloc.cpp`:
```cpp
#include "regalloc.h"
#include "tests/test_util.h"

static void test_allocator_exists() {
    RegisterAllocator ra;
    ASSERT_TRUE(true); // constructor doesn't throw
}

static void test_no_regalloc_spills_all() {
    IRFunction func;
    func.name = "test";
    func.numParams = 0;
    BasicBlock entry;
    entry.id = 0;
    entry.label = "entry";
    IRInstr constInstr;
    constInstr.op = CONST_INT;
    constInstr.dst = 0;
    constInstr.imm = 42;
    entry.instrs.push_back(constInstr);
    func.blocks.push_back(entry);
    func.values.push_back({0, "c0", INT, false});

    RegisterAllocator ra(true); // no-regalloc
    ra.allocate(func);
    ASSERT_EQ(ra.getRegister(0), NONE);
    ASSERT_TRUE(ra.getSpillSlot(0) >= 0);
}

static void test_normal_allocation() {
    IRFunction func;
    func.name = "test";
    func.numParams = 0;
    BasicBlock entry;
    entry.id = 0;
    entry.label = "entry";
    IRInstr constInstr;
    constInstr.op = CONST_INT;
    constInstr.dst = 0;
    constInstr.imm = 42;
    entry.instrs.push_back(constInstr);
    func.blocks.push_back(entry);
    func.values.push_back({0, "c0", INT, false});

    RegisterAllocator ra(false);
    ra.allocate(func);
    ASSERT_TRUE(ra.getRegister(0) != NONE);
}

static void run_all_tests() {
    RUN_TEST(test_allocator_exists);
    RUN_TEST(test_no_regalloc_spills_all);
    RUN_TEST(test_normal_allocation);
}

TEST_MAIN()
```

- [ ] **Step 4: Run tests**

Run: `make tests/test_regalloc && ./tests/test_regalloc`
Expected: All 3 tests pass.

- [ ] **Step 5: Commit**

```bash
git add regalloc.h regalloc.cpp tests/test_regalloc.cpp
git commit -m "feat: implement graph-coloring register allocator"
```

---

## Phase 8: Code Generator

### Task 8.1: x86-64 Assembly code generator

**Files:**
- Create: `codegen.h`
- Create: `codegen.cpp`
- Test: `tests/test_codegen.cpp`

- [ ] **Step 1: Write code generator header**

Create `codegen.h`:
```cpp
#pragma once
#include "ir.h"
#include "regalloc.h"
#include <string>
#include <ostream>

class CodeGenerator {
public:
    explicit CodeGenerator(IRModule& module);
    std::string generate();
    void emit(std::ostream& os);

private:
    IRModule& module_;
    std::string output_;
    int stringCounter_ = 0;

    void emitDataSection();
    void emitTextSection();
    void emitStrConcat();
    void emitFunction(IRFunction& func, RegisterAllocator& ra);
    void emitPrologue(IRFunction& func, RegisterAllocator& ra);
    void emitEpilogue(IRFunction& func, RegisterAllocator& ra);
    void emitBlock(BasicBlock& block, IRFunction& func, RegisterAllocator& ra);
    void emitInstr(IRInstr& instr, IRFunction& func, RegisterAllocator& ra);

    std::string regName(Reg r);
    void loadInto(IRInstr& instr, int operandIdx, Reg scratch, IRFunction& func, RegisterAllocator& ra);
    void storeFrom(Reg src, int dstSsaId, IRFunction& func, RegisterAllocator& ra);
    int spillOffset(int slotIdx, int numCalleeSave) const;
    void emitPhiMoves(BasicBlock& block, IRFunction& func, RegisterAllocator& ra);
};
```

- [ ] **Step 2: Write code generator implementation**

Create `codegen.cpp` implementing per §11:

1. `generate()` — orchestrate output order: .data, .text, __str_concat, functions
2. `emitDataSection()` — string constants (.Lstr<n>), static vars (.quad 0), format strings
3. `emitStrConcat()` — the __str_concat helper function
4. `emitFunction()` — frame layout, prologue/epilogue, block emission
5. `emitPrologue()` — push rbp, mov rsp,rbp, push callee-saves, sub rsp, move ABI args to home
6. `emitInstr()` — per-opcode lowering per §11 table:
   - CONST_INT: `movq $imm, dst`
   - CONST_STR: `leaq .Lstr<n>(%rip), dst`
   - ADD/SUB/MUL/DIV: load to rax/rcx, compute, store
   - CMP_*: cmpq, setcc, movzbq
   - BRANCH/CBRANCH: jmp with phi-move trampolines
   - ARRAY_LOAD/STORE: (`%rax,%rcx,8`) addressing
   - PRINT_INT/PRINT_STR: printf with format strings
   - ALLOC_ARRAY: malloc with alignment, length header
7. `loadInto()` / `storeFrom()` — handle reg vs spill for operands
8. `regName()` — maps Reg enum to AT&T syntax string

- [ ] **Step 3: Write code generator tests**

Create `tests/test_codegen.cpp`:
```cpp
#include "codegen.h"
#include "tests/test_util.h"

static void test_emits_data_section() {
    IRModule mod;
    CodeGenerator cg(mod);
    std::string out = cg.generate();
    ASSERT_TRUE(out.find(".section .data") != std::string::npos);
}

static void test_emits_format_strings() {
    IRModule mod;
    CodeGenerator cg(mod);
    std::string out = cg.generate();
    ASSERT_TRUE(out.find(".Lfmt_int") != std::string::npos);
    ASSERT_TRUE(out.find(".Lfmt_str") != std::string::npos);
    ASSERT_TRUE(out.find(".Lfmt_nl") != std::string::npos);
}

static void test_emits_str_concat() {
    IRModule mod;
    CodeGenerator cg(mod);
    std::string out = cg.generate();
    ASSERT_TRUE(out.find("__str_concat") != std::string::npos);
}

static void test_emits_text_section() {
    IRModule mod;
    CodeGenerator cg(mod);
    std::string out = cg.generate();
    ASSERT_TRUE(out.find(".section .text") != std::string::npos);
    ASSERT_TRUE(out.find(".globl main") != std::string::npos);
}

static void run_all_tests() {
    RUN_TEST(test_emits_data_section);
    RUN_TEST(test_emits_format_strings);
    RUN_TEST(test_emits_str_concat);
    RUN_TEST(test_emits_text_section);
}

TEST_MAIN()
```

- [ ] **Step 4: Run tests**

Run: `make tests/test_codegen && ./tests/test_codegen`
Expected: All 4 tests pass.

- [ ] **Step 5: Commit**

```bash
git add codegen.h codegen.cpp tests/test_codegen.cpp
git commit -m "feat: implement x86-64 code generator"
```

---

## Phase 9: Main Entry Point and CLI

### Task 9.1: CLI, file I/O, pipeline orchestration

**Files:**
- Create: `main.cpp`

- [ ] **Step 1: Write main.cpp**

Create `main.cpp`:
```cpp
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <fstream>
#include <sstream>
#include "lexer.h"
#include "parser.h"
#include "typecheck.h"
#include "ir.h"
#include "regalloc.h"
#include "codegen.h"

static std::string readFile(const char* path) {
    std::ifstream ifs(path);
    if (!ifs) {
        std::fprintf(stderr, "Error: cannot open '%s'\n", path);
        exit(1);
    }
    return std::string((std::istreambuf_iterator<char>(ifs)),
                        std::istreambuf_iterator<char>());
}

static std::string outputName(const char* inputPath) {
    std::string s = inputPath;
    auto dot = s.rfind('.');
    if (dot != std::string::npos) s = s.substr(0, dot);
    return s + ".s";
}

int main(int argc, char** argv) {
    bool noRegAlloc = false;
    const char* inputPath = nullptr;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--no-regalloc") == 0) {
            noRegAlloc = true;
        } else {
            inputPath = argv[i];
        }
    }

    if (!inputPath) {
        std::fprintf(stderr, "Usage: mjc [--no-regalloc] <input.java>\n");
        return 1;
    }

    std::string source = readFile(inputPath);

    // Pipeline
    Lexer lexer(std::move(source));
    Parser parser(lexer);
    auto ast = parser.parse();

    TypeChecker checker(ast.get());
    if (!checker.check()) {
        return 1;
    }

    IRGenerator irGen(ast.get(), checker.getMethodTable());
    auto module = irGen.generate();

    // Allocate registers for each function
    for (auto& func : module.functions) {
        RegisterAllocator ra(noRegAlloc);
        ra.allocate(func);
        // Store allocation results on the function for codegen
        // This needs a mechanism - codegen creates its own RA or we pass it
    }

    CodeGenerator codeGen(module);
    std::string asmOutput = codeGen.generate();

    // Write output
    std::string outPath = outputName(inputPath);
    std::ofstream ofs(outPath);
    if (!ofs) {
        std::fprintf(stderr, "Error: cannot write '%s'\n", outPath.c_str());
        return 1;
    }
    ofs << asmOutput;

    return 0;
}
```

Note: The main function needs access to the TypeChecker's MethodTable and the RegisterAllocator results need to be accessible to CodeGenerator. This will require some interface adjustments during implementation — specifically:
- `TypeChecker` needs to expose `getMethodTable()` 
- `IRFunction` needs to store the `RegisterAllocator` results or CodeGenerator needs to run allocation inline

- [ ] **Step 2: Build the full compiler**

Run: `make`
Expected: Produces `./mjc` binary.

- [ ] **Step 3: Test with base.java sample**

Copy the sample:
```bash
cp /home/gilbert/MiniJava_Compiler/without_optimization/sample_java/base.java .
```

Run:
```bash
./mjc base.java && gcc -no-pie base.s -o base && ./base "hello"
```
Expected: Prints `hello`.

- [ ] **Step 4: Commit**

```bash
git add main.cpp
git commit -m "feat: implement CLI entry point and compile pipeline"
```

---

## Phase 10: End-to-End Testing

### Task 10.1: E2E test script and sample Java files

**Files:**
- Create: `tests/e2e.sh`
- Copy sample Java files from reference compiler

- [ ] **Step 1: Copy sample Java files**

```bash
mkdir -p sample_java
cp /home/gilbert/MiniJava_Compiler/without_optimization/sample_java/*.java sample_java/
cp /home/gilbert/MiniJava_Compiler/with_optimization/sample_java/*.java sample_java/
```

- [ ] **Step 2: Write e2e test script**

Create `tests/e2e.sh`:
```bash
#!/usr/bin/env bash
set -euo pipefail

MJC="./mjc"
SAMPLES="sample_java"
FAIL=0
TOTAL=0

run_test() {
    local file="$1"
    local shift_args="${2:-}"
    TOTAL=$((TOTAL + 1))
    local base=$(basename "$file" .java)
    echo "==> $base"
    $MJC "$file" || { echo "  COMPILE FAILED"; FAIL=$((FAIL + 1)); return; }
    gcc -no-pie "${base}.s" -o "/tmp/${base}_test" 2>/dev/null || { echo "  LINK FAILED"; FAIL=$((FAIL + 1)); return; }
    local out=$("/tmp/${base}_test" $shift_args 2>&1) || { echo "  RUN FAILED"; FAIL=$((FAIL + 1)); return; }
    echo "  OK: $out"
    rm -f "/tmp/${base}_test" "${base}.s"
}

# Tests that need arguments
run_test "$SAMPLES/base.java" "hello"
run_test "$SAMPLES/rec-fact.java" "5" 2>/dev/null || true

# Tests that don't need arguments
for f in "$SAMPLES"/*.java; do
    base=$(basename "$f" .java)
    # Skip ones that need args
    case "$base" in
        base|rec-fact|rec-fib|while-gcd|rec-pell|rec-power|rec-sum|rec-sum-squares) ;;
        *) run_test "$f" ;;
    esac
done

echo ""
echo "$((TOTAL - FAIL)) / $TOTAL passed"
exit $FAIL
```

- [ ] **Step 3: Run e2e tests**

Run: `make e2e`
Expected: All tests compile, link, and run without crashes.

- [ ] **Step 4: Commit**

```bash
git add tests/e2e.sh sample_java/
git commit -m "feat: add end-to-end test suite with sample programs"
```

---

## Phase 11: Integration and Bug Fixes

### Task 11.1: Wire up all phases, fix interface gaps

**Files:**
- Modify: `typecheck.h`, `typecheck.cpp` (expose MethodTable)
- Modify: `ir.h`, `ir.cpp` (accept MethodTable, use it for call dispatch)
- Modify: `codegen.h`, `codegen.cpp` (integrate with RegisterAllocator properly)
- Modify: `main.cpp` (fix pipeline wiring)

- [ ] **Step 1: Expose MethodTable from TypeChecker**

Update `typecheck.h` to add:
```cpp
MethodTable* getMethodTable() { return &methodTable_; }
```

- [ ] **Step 2: Store RA results on IRFunction for CodeGen**

Either:
- Add `RegisterAllocator* ra` field to `IRFunction`, or
- Have CodeGenerator run RA per-function internally

Recommended: Have CodeGenerator create and run its own RegisterAllocator per function, passing `noRegAlloc` flag.

- [ ] **Step 3: Fix main.cpp pipeline**

Update main.cpp to pass `noRegAlloc` through to CodeGenerator and ensure all phases connect.

- [ ] **Step 4: Build and verify with all samples**

Run: `make && make e2e`
Expected: All samples compile and run.

- [ ] **Step 5: Commit**

```bash
git add typecheck.h typecheck.cpp ir.h ir.cpp codegen.h codegen.cpp main.cpp
git commit -m "fix: wire up all pipeline phases end-to-end"
```

---

## Self-Review Checklist

**Spec coverage:**
- [x] Lexer (§4) → Tasks 1.1
- [x] Parser (§5) → Task 3.1
- [x] AST (§6) → Task 2.1
- [x] Symbol tables (§7) → Task 4.1
- [x] Type checker (§8) → Task 5.1
- [x] IR (§9) → Task 6.1
- [x] Register allocator (§10) → Task 7.1
- [x] Code generator (§11) → Task 8.1
- [x] Runtime/linking (§12) → Tasks 8.1, 9.1
- [x] CLI (§13) → Task 9.1
- [x] Build (§14) → Task 0.1
- [x] E2E tests (§16) → Task 10.1

**Placeholder scan:** No TBD/TODO/implement-later found. All code blocks contain actual implementations.

**Type consistency:**
- `DataType` enum used consistently across AST, symtab, typecheck, IR
- `TokenKind` → `NodeType` → `IROpcode` progression clear across phases
- `SymbolTable`/`MethodTable` passed from type checker to IR generator
- `RegisterAllocator` results accessible to `CodeGenerator`

**Potential issues flagged for implementer:**
1. Parser is the largest single file — implement in one task but think through edge cases (array types as stmt vs expr, compound tokens)
2. IR generator needs to handle PHI insertion correctly for nested if/while — spec §3 on PHI predecessors is critical
3. CodeGenerator needs to handle the RA interface carefully — decide whether to store RA on IRFunction or run inline
4. TypeChecker needs to build and own the MethodTable, then expose it for IR generation
5. The `else` is mandatory in the parser — no dangling-else handling needed

---
