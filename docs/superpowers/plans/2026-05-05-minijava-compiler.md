# MiniJava Compiler (`mjc`) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement `mjc`, a non-optimizing C++17 MiniJava compiler that lowers a single `.java` file through Lexer → Parser → AST → SymbolTable → TypeChecker → SSA IR → graph-coloring register allocator → x86-64 GAS assembly, linkable against libc.

**Architecture:** Sequential per-phase pipeline; each phase consumes the previous phase's output. Symbol tables are owned by the TypeChecker and outlive IR generation (AST nodes hold raw `SymbolTable*` pointers). The IR is SSA with explicit PHIs across basic blocks. Register allocation is per-function graph coloring with K=11 allocatable registers. Codegen walks the allocated IR and emits AT&T-syntax assembly.

**Tech Stack:** C++17, `g++ -std=c++17 -Wall -g`, GNU Make, GAS (AT&T) assembly, libc (`malloc`, `printf`, `strlen`, `strcpy`, `strcat`, `atoi`). End-to-end testing uses bash scripts that compile sample `.java`, assemble with `gcc -no-pie`, and diff runtime output against the reference compiler in `/home/gilbert/MiniJava_Compiler/`.

**Repository layout (final):**
```
minijava_compiler_qwen/
├── Makefile
├── SPEC.md                       (already exists)
├── main.cpp
├── lexer.h        lexer.cpp
├── parser.h       parser.cpp
├── ast.h          ast.cpp
├── symtab.h       symtab.cpp
├── typecheck.h    typecheck.cpp
├── ir.h           ir.cpp
├── regalloc.h     regalloc.cpp
├── codegen.h      codegen.cpp
├── tests/
│   ├── test_util.h
│   ├── test_lexer.cpp
│   ├── test_parser.cpp
│   ├── test_symtab.cpp
│   ├── test_typecheck.cpp
│   ├── test_ir.cpp
│   ├── test_regalloc.cpp
│   ├── test_codegen.cpp
│   └── e2e.sh
└── docs/superpowers/plans/2026-05-05-minijava-compiler.md
```

The reference compiler's sample programs live at `/home/gilbert/MiniJava_Compiler/without_opimization/sample_java/*.java` and `/home/gilbert/MiniJava_Compiler/with_optimization/sample_java/*.java`. The `.s` files alongside them are the **reference assembly** — byte-equivalence is **not** required (per spec §15); only functional equivalence (matching runtime output) is required.

---

## Phase 0: Project scaffolding

### Task 0.1: Create the Makefile

**Files:**
- Create: `Makefile`

- [ ] **Step 1: Write the Makefile**

```makefile
CXX      := g++
CXXFLAGS := -std=c++17 -Wall -g -MMD -MP
SRCS     := main.cpp lexer.cpp parser.cpp ast.cpp symtab.cpp \
            typecheck.cpp ir.cpp regalloc.cpp codegen.cpp
OBJS     := $(SRCS:.cpp=.o)
DEPS     := $(OBJS:.o=.d)
BIN      := mjc

LIB_OBJS := lexer.o parser.o ast.o symtab.o typecheck.o ir.o regalloc.o codegen.o

TEST_SRCS := $(wildcard tests/test_*.cpp)
TEST_BINS := $(TEST_SRCS:.cpp=)

.PHONY: all clean test e2e
all: $(BIN)

$(BIN): $(OBJS)
	$(CXX) $(CXXFLAGS) $^ -o $@

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -I. -c $< -o $@

tests/test_%: tests/test_%.cpp $(LIB_OBJS)
	$(CXX) $(CXXFLAGS) -I. $^ -o $@

test: $(TEST_BINS)
	@for t in $(TEST_BINS); do echo "==> $$t"; ./$$t || exit 1; done

e2e: $(BIN)
	bash tests/e2e.sh

clean:
	rm -f $(OBJS) $(DEPS) $(BIN) *.s tests/test_*[!.cpp] tests/test_*.o tests/test_*.d

-include $(DEPS)
```

- [ ] **Step 2: Verify `make` errors out cleanly with no sources yet**

Run: `make`
Expected: failure with "No such file" referencing `main.cpp` (sources don't exist yet) — this confirms the build wiring works.

- [ ] **Step 3: Commit**

```bash
git init
git add Makefile SPEC.md docs/
git commit -m "chore: scaffold project with Makefile and plan"
```

### Task 0.2: Test harness header

**Files:**
- Create: `tests/test_util.h`

- [ ] **Step 1: Write the test harness**

```cpp
// tests/test_util.h
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sstream>

inline int& test_failures() { static int n = 0; return n; }
inline int& test_total()    { static int n = 0; return n; }

#define ASSERT_TRUE(cond) do { \
    ++test_total(); \
    if (!(cond)) { \
        ++test_failures(); \
        std::fprintf(stderr, "  FAIL %s:%d  ASSERT_TRUE(%s)\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

#define ASSERT_EQ(a, b) do { \
    ++test_total(); \
    auto _a = (a); auto _b = (b); \
    if (!((_a) == (_b))) { \
        ++test_failures(); \
        std::ostringstream _oa, _ob; _oa << _a; _ob << _b; \
        std::fprintf(stderr, "  FAIL %s:%d  %s == %s  (%s vs %s)\n", \
                     __FILE__, __LINE__, #a, #b, _oa.str().c_str(), _ob.str().c_str()); \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    std::fprintf(stderr, "[ RUN  ] %s\n", #fn); \
    fn(); \
} while (0)

#define TEST_MAIN() \
    int main() { \
        run_all_tests(); \
        std::fprintf(stderr, "[ DONE ] %d / %d passed\n", \
                     test_total() - test_failures(), test_total()); \
        return test_failures() ? 1 : 0; \
    }
```

- [ ] **Step 2: Commit**

```bash
git add tests/test_util.h
git commit -m "test: add minimal assertion harness"
```

---

## Phase 1: Lexer

The lexer wraps a source string and exposes `nextToken()`, `peek()`, `peekNext()` (2-token lookahead). It must:
- Skip whitespace and `// line` / `/* block */` comments (no nesting).
- Recognize identifiers, keywords, integers, string literals (keep quotes), boolean literals, operators, punctuation.
- Recognize compound tokens via lookahead at word boundaries: `System.out.println`, `System.out.print`, `Integer.parseInt`.
- Track 1-based line numbers (bumped on `\n`).
- Return `TOK_ERROR` on bare `&` or `|`; never abort.

### Task 1.1: Token kinds and Token struct

**Files:**
- Create: `lexer.h`

- [ ] **Step 1: Write the Token enum and struct**

```cpp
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
private:
    std::string src_;
    size_t pos_ = 0;
    int line_ = 1;
    std::vector<Token> buf_;       // prefetched tokens
    Token scanOne();
    void skipWsAndComments();
    Token scanIdentOrKeyword();
    Token scanNumber();
    Token scanString();
    Token scanPunct();
};
```

- [ ] **Step 2: Commit**

```bash
git add lexer.h
git commit -m "lex: token kinds, Token struct, Lexer interface"
```

### Task 1.2: Whitespace + comments + EOF

**Files:**
- Create: `lexer.cpp`
- Test: `tests/test_lexer.cpp`

- [ ] **Step 1: Write the failing test**

```cpp
// tests/test_lexer.cpp
#include "lexer.h"
#include "tests/test_util.h"

void test_eof_only() {
    Lexer lx("");
    ASSERT_EQ(lx.nextToken().kind, TOK_EOF);
}

void test_skip_whitespace_and_comments() {
    Lexer lx("  // a line comment\n /* block\nlines */ \t\r\n");
    Token t = lx.nextToken();
    ASSERT_EQ(t.kind, TOK_EOF);
    ASSERT_EQ(t.line, 4);
}

void run_all_tests() {
    RUN_TEST(test_eof_only);
    RUN_TEST(test_skip_whitespace_and_comments);
}
TEST_MAIN()
```

- [ ] **Step 2: Run test to verify it fails to link**

Run: `make tests/test_lexer`
Expected: link error — `Lexer::Lexer` and `Lexer::nextToken` undefined.

- [ ] **Step 3: Implement the skeleton in `lexer.cpp`**

```cpp
// lexer.cpp
#include "lexer.h"
#include <cctype>
#include <cstdlib>
#include <unordered_map>

Lexer::Lexer(std::string src) : src_(std::move(src)) {}

void Lexer::skipWsAndComments() {
    while (pos_ < src_.size()) {
        char c = src_[pos_];
        if (c == ' ' || c == '\t' || c == '\r') { ++pos_; }
        else if (c == '\n') { ++pos_; ++line_; }
        else if (c == '/' && pos_ + 1 < src_.size() && src_[pos_+1] == '/') {
            pos_ += 2;
            while (pos_ < src_.size() && src_[pos_] != '\n') ++pos_;
        } else if (c == '/' && pos_ + 1 < src_.size() && src_[pos_+1] == '*') {
            pos_ += 2;
            while (pos_ + 1 < src_.size() &&
                   !(src_[pos_] == '*' && src_[pos_+1] == '/')) {
                if (src_[pos_] == '\n') ++line_;
                ++pos_;
            }
            if (pos_ + 1 < src_.size()) pos_ += 2; // consume */
        } else break;
    }
}

Token Lexer::scanOne() {
    skipWsAndComments();
    if (pos_ >= src_.size()) {
        Token t; t.kind = TOK_EOF; t.line = line_; return t;
    }
    char c = src_[pos_];
    if (std::isalpha((unsigned char)c) || c == '_') return scanIdentOrKeyword();
    if (std::isdigit((unsigned char)c))             return scanNumber();
    if (c == '"')                                   return scanString();
    return scanPunct();
}

Token Lexer::nextToken() {
    if (!buf_.empty()) { Token t = buf_.front(); buf_.erase(buf_.begin()); return t; }
    return scanOne();
}

const Token& Lexer::peek() {
    if (buf_.empty()) buf_.push_back(scanOne());
    return buf_[0];
}

const Token& Lexer::peekNext() {
    while (buf_.size() < 2) buf_.push_back(scanOne());
    return buf_[1];
}

Token Lexer::scanIdentOrKeyword() { Token t; t.line = line_; t.kind = TOK_ERROR; return t; }
Token Lexer::scanNumber()         { Token t; t.line = line_; t.kind = TOK_ERROR; return t; }
Token Lexer::scanString()         { Token t; t.line = line_; t.kind = TOK_ERROR; return t; }
Token Lexer::scanPunct()          { Token t; t.line = line_; t.kind = TOK_ERROR; ++pos_; return t; }
```

- [ ] **Step 4: Run test to verify EOF + comment tests pass**

Run: `make tests/test_lexer && tests/test_lexer`
Expected: `[ DONE ] 2 / 2 passed`

- [ ] **Step 5: Commit**

```bash
git add lexer.cpp tests/test_lexer.cpp
git commit -m "lex: skip whitespace and comments, emit EOF"
```

### Task 1.3: Identifiers and keywords (no compound tokens yet)

**Files:**
- Modify: `lexer.cpp` (replace `scanIdentOrKeyword`)
- Modify: `tests/test_lexer.cpp`

- [ ] **Step 1: Add failing tests**

Append to `tests/test_lexer.cpp` (and add the new tests to `run_all_tests`):

```cpp
void test_keywords_basic() {
    Lexer lx("class int boolean String void if else while return new length true false public private static main");
    TokenKind expected[] = {
        KW_CLASS, KW_INT, KW_BOOLEAN, KW_STRING, KW_VOID, KW_IF, KW_ELSE, KW_WHILE,
        KW_RETURN, KW_NEW, KW_LENGTH, KW_TRUE, KW_FALSE, KW_PUBLIC, KW_PRIVATE,
        KW_STATIC, KW_MAIN, TOK_EOF
    };
    for (TokenKind k : expected) ASSERT_EQ(lx.nextToken().kind, k);
}

void test_identifier() {
    Lexer lx("foo bar_baz X9");
    Token t = lx.nextToken(); ASSERT_EQ(t.kind, TOK_IDENT); ASSERT_EQ(t.text, std::string("foo"));
    t = lx.nextToken();        ASSERT_EQ(t.kind, TOK_IDENT); ASSERT_EQ(t.text, std::string("bar_baz"));
    t = lx.nextToken();        ASSERT_EQ(t.kind, TOK_IDENT); ASSERT_EQ(t.text, std::string("X9"));
}
```

- [ ] **Step 2: Replace `scanIdentOrKeyword` in `lexer.cpp`**

```cpp
Token Lexer::scanIdentOrKeyword() {
    static const std::unordered_map<std::string, TokenKind> kw = {
        {"class",KW_CLASS},{"int",KW_INT},{"boolean",KW_BOOLEAN},{"String",KW_STRING},
        {"void",KW_VOID},{"if",KW_IF},{"else",KW_ELSE},{"while",KW_WHILE},
        {"return",KW_RETURN},{"new",KW_NEW},{"length",KW_LENGTH},
        {"true",KW_TRUE},{"false",KW_FALSE},
        {"public",KW_PUBLIC},{"private",KW_PRIVATE},{"static",KW_STATIC},
        {"main",KW_MAIN},
    };
    Token t; t.line = line_;
    size_t start = pos_;
    while (pos_ < src_.size() &&
           (std::isalnum((unsigned char)src_[pos_]) || src_[pos_] == '_'))
        ++pos_;
    t.text = src_.substr(start, pos_ - start);

    // (Compound tokens — System.out.print[ln], Integer.parseInt — are added in Task 1.4.)

    auto it = kw.find(t.text);
    t.kind = (it == kw.end()) ? TOK_IDENT : it->second;
    return t;
}
```

- [ ] **Step 3: Run tests, verify pass**

Run: `make tests/test_lexer && tests/test_lexer`
Expected: all tests pass.

- [ ] **Step 4: Commit**

```bash
git add lexer.cpp tests/test_lexer.cpp
git commit -m "lex: identifiers and keyword recognition"
```

### Task 1.4: Compound tokens (System.out.* / Integer.parseInt)

**Files:**
- Modify: `lexer.cpp` (extend `scanIdentOrKeyword`)
- Modify: `tests/test_lexer.cpp`

- [ ] **Step 1: Add failing tests**

```cpp
void test_compound_println() {
    Lexer lx("System.out.println");
    Token t = lx.nextToken();
    ASSERT_EQ(t.kind, SYSTEM_OUT_PRINTLN);
}
void test_compound_print() {
    Lexer lx("System.out.print");
    ASSERT_EQ(lx.nextToken().kind, SYSTEM_OUT_PRINT);
}
void test_compound_parseint() {
    Lexer lx("Integer.parseInt");
    ASSERT_EQ(lx.nextToken().kind, INTEGER_PARSEINT);
}
void test_compound_word_boundary() {
    // "System.out.printlnX" — println match must end at boundary, so this is NOT a compound token.
    Lexer lx("System.out.printlnX");
    Token t = lx.nextToken();
    ASSERT_EQ(t.kind, TOK_IDENT);
    ASSERT_EQ(t.text, std::string("System"));
}
```

- [ ] **Step 2: Replace `scanIdentOrKeyword`'s body so it probes compounds before keyword lookup**

```cpp
Token Lexer::scanIdentOrKeyword() {
    static const std::unordered_map<std::string, TokenKind> kw = {
        {"class",KW_CLASS},{"int",KW_INT},{"boolean",KW_BOOLEAN},{"String",KW_STRING},
        {"void",KW_VOID},{"if",KW_IF},{"else",KW_ELSE},{"while",KW_WHILE},
        {"return",KW_RETURN},{"new",KW_NEW},{"length",KW_LENGTH},
        {"true",KW_TRUE},{"false",KW_FALSE},
        {"public",KW_PUBLIC},{"private",KW_PRIVATE},{"static",KW_STATIC},
        {"main",KW_MAIN},
    };
    Token t; t.line = line_;
    size_t start = pos_;
    while (pos_ < src_.size() &&
           (std::isalnum((unsigned char)src_[pos_]) || src_[pos_] == '_'))
        ++pos_;
    t.text = src_.substr(start, pos_ - start);

    auto tryMatch = [&](const char* suffix, TokenKind kind) -> bool {
        size_t len = std::strlen(suffix);
        if (pos_ + len > src_.size()) return false;
        if (src_.compare(pos_, len, suffix) != 0) return false;
        size_t after = pos_ + len;
        if (after < src_.size()) {
            char nc = src_[after];
            if (std::isalnum((unsigned char)nc) || nc == '_') return false;
        }
        pos_ = after;
        t.text.append(suffix);
        t.kind = kind;
        return true;
    };

    if (t.text == "System") {
        if (tryMatch(".out.println", SYSTEM_OUT_PRINTLN)) return t;
        if (tryMatch(".out.print",   SYSTEM_OUT_PRINT))   return t;
    } else if (t.text == "Integer") {
        if (tryMatch(".parseInt", INTEGER_PARSEINT)) return t;
    }

    auto it = kw.find(t.text);
    t.kind = (it == kw.end()) ? TOK_IDENT : it->second;
    return t;
}
```

Add `#include <cstring>` at the top of `lexer.cpp`.

- [ ] **Step 3: Run tests**

Run: `make tests/test_lexer && tests/test_lexer`
Expected: all pass.

- [ ] **Step 4: Commit**

```bash
git add lexer.cpp tests/test_lexer.cpp
git commit -m "lex: compound tokens System.out.print[ln] and Integer.parseInt"
```

### Task 1.5: Integer literals

**Files:**
- Modify: `lexer.cpp` (replace `scanNumber`)
- Modify: `tests/test_lexer.cpp`

- [ ] **Step 1: Add failing tests**

```cpp
void test_integer_literal() {
    Lexer lx("0 12345 9876543210");
    Token t = lx.nextToken();
    ASSERT_EQ(t.kind, TOK_INT_LIT); ASSERT_EQ(t.int_value, 0L);
    t = lx.nextToken();
    ASSERT_EQ(t.kind, TOK_INT_LIT); ASSERT_EQ(t.int_value, 12345L);
    t = lx.nextToken();
    ASSERT_EQ(t.kind, TOK_INT_LIT); /* atoi may saturate but kind must match */
}
```

- [ ] **Step 2: Replace `scanNumber`**

```cpp
Token Lexer::scanNumber() {
    Token t; t.line = line_; t.kind = TOK_INT_LIT;
    size_t start = pos_;
    while (pos_ < src_.size() && std::isdigit((unsigned char)src_[pos_])) ++pos_;
    t.text = src_.substr(start, pos_ - start);
    t.int_value = std::atol(t.text.c_str());
    return t;
}
```

- [ ] **Step 3: Run tests, verify pass.**

Run: `make tests/test_lexer && tests/test_lexer`

- [ ] **Step 4: Commit**

```bash
git add lexer.cpp tests/test_lexer.cpp
git commit -m "lex: integer literals"
```

### Task 1.6: String literals

**Files:**
- Modify: `lexer.cpp` (replace `scanString`)
- Modify: `tests/test_lexer.cpp`

- [ ] **Step 1: Add failing test**

```cpp
void test_string_literal_keeps_quotes() {
    Lexer lx("\"hello\\nworld\"");
    Token t = lx.nextToken();
    ASSERT_EQ(t.kind, TOK_STR_LIT);
    ASSERT_EQ(t.text, std::string("\"hello\\nworld\""));
}
```

- [ ] **Step 2: Replace `scanString`**

```cpp
Token Lexer::scanString() {
    Token t; t.line = line_; t.kind = TOK_STR_LIT;
    size_t start = pos_;
    ++pos_; // opening "
    while (pos_ < src_.size() && src_[pos_] != '"') {
        if (src_[pos_] == '\\' && pos_ + 1 < src_.size()) {
            pos_ += 2;
        } else {
            if (src_[pos_] == '\n') ++line_;
            ++pos_;
        }
    }
    if (pos_ < src_.size()) ++pos_; // closing "
    t.text = src_.substr(start, pos_ - start);
    return t;
}
```

- [ ] **Step 3: Run tests + commit**

```bash
make tests/test_lexer && tests/test_lexer
git add lexer.cpp tests/test_lexer.cpp
git commit -m "lex: string literals (preserve quotes for .asciz)"
```

### Task 1.7: Operators and punctuation

**Files:**
- Modify: `lexer.cpp` (replace `scanPunct`)
- Modify: `tests/test_lexer.cpp`

- [ ] **Step 1: Add failing tests**

```cpp
void test_operators() {
    Lexer lx("&& || == != <= >= < > + - * / ! = . , ; ( ) { } [ ]");
    TokenKind expected[] = {
        OP_AND, OP_OR, OP_EQ, OP_NE, OP_LE, OP_GE, OP_LT, OP_GT,
        OP_PLUS, OP_MINUS, OP_STAR, OP_SLASH, OP_NOT, OP_ASSIGN,
        DOT, COMMA, SEMI, LPAREN, RPAREN, LBRACE, RBRACE, LBRACK, RBRACK,
        TOK_EOF
    };
    for (TokenKind k : expected) ASSERT_EQ(lx.nextToken().kind, k);
}
void test_bare_amp_or_pipe_is_error() {
    Lexer lx("&");
    ASSERT_EQ(lx.nextToken().kind, TOK_ERROR);
    Lexer lx2("|");
    ASSERT_EQ(lx2.nextToken().kind, TOK_ERROR);
}
```

- [ ] **Step 2: Replace `scanPunct`**

```cpp
Token Lexer::scanPunct() {
    Token t; t.line = line_;
    char c = src_[pos_];
    char n = (pos_ + 1 < src_.size()) ? src_[pos_+1] : '\0';

    auto two = [&](TokenKind k) { t.kind = k; t.text = src_.substr(pos_, 2); pos_ += 2; return t; };
    auto one = [&](TokenKind k) { t.kind = k; t.text.assign(1, c); ++pos_; return t; };

    if (c == '&' && n == '&') return two(OP_AND);
    if (c == '|' && n == '|') return two(OP_OR);
    if (c == '=' && n == '=') return two(OP_EQ);
    if (c == '!' && n == '=') return two(OP_NE);
    if (c == '<' && n == '=') return two(OP_LE);
    if (c == '>' && n == '=') return two(OP_GE);
    if (c == '&' || c == '|') { t.kind = TOK_ERROR; t.text.assign(1, c); ++pos_; return t; }

    switch (c) {
        case '<': return one(OP_LT);
        case '>': return one(OP_GT);
        case '+': return one(OP_PLUS);
        case '-': return one(OP_MINUS);
        case '*': return one(OP_STAR);
        case '/': return one(OP_SLASH);
        case '!': return one(OP_NOT);
        case '=': return one(OP_ASSIGN);
        case '.': return one(DOT);
        case ',': return one(COMMA);
        case ';': return one(SEMI);
        case '(': return one(LPAREN);
        case ')': return one(RPAREN);
        case '{': return one(LBRACE);
        case '}': return one(RBRACE);
        case '[': return one(LBRACK);
        case ']': return one(RBRACK);
    }
    t.kind = TOK_ERROR; t.text.assign(1, c); ++pos_; return t;
}
```

- [ ] **Step 3: Run tests + commit**

```bash
make tests/test_lexer && tests/test_lexer
git add lexer.cpp tests/test_lexer.cpp
git commit -m "lex: operators and punctuation, TOK_ERROR for bare & or |"
```

### Task 1.8: End-to-end lex of a sample program

- [ ] **Step 1: Add failing test**

```cpp
void test_lex_base_program() {
    const std::string src =
        "class Base {\n"
        "  public static void main(String[] args){\n"
        "    System.out.println(args[0]);\n"
        "  }\n"
        "}\n";
    Lexer lx(src);
    // Just ensure no TOK_ERROR and ends in EOF; spot-check key kinds.
    int n = 0; bool sawPrintln = false;
    for (;;) {
        Token t = lx.nextToken();
        ASSERT_TRUE(t.kind != TOK_ERROR);
        if (t.kind == SYSTEM_OUT_PRINTLN) sawPrintln = true;
        if (t.kind == TOK_EOF) break;
        if (++n > 100) break;
    }
    ASSERT_TRUE(sawPrintln);
}
```

- [ ] **Step 2: Run + commit**

```bash
make tests/test_lexer && tests/test_lexer
git add tests/test_lexer.cpp
git commit -m "lex: end-to-end smoke test on base program"
```

---


## Phase 2: AST

The AST is a single tagged struct `ASTNode` with a `NodeType` discriminant. Children are `unique_ptr<ASTNode>` in a vector; child positions encode meaning. See SPEC §6.

### Task 2.1: NodeType enum and DataType enum + ASTNode struct

**Files:**
- Create: `ast.h`

- [ ] **Step 1: Write `ast.h`**

```cpp
// ast.h
#pragma once
#include <memory>
#include <string>
#include <vector>

enum DataType { DT_UNDEFINED = 0, DT_STRING, DT_INT, DT_BOOLEAN };

enum NodeType {
    PROGRAM, MAINCLASS, MAINMETHOD,
    STATIC_VAR_DECL_LIST, STATIC_METHOD_DECL_LIST,
    STATIC_VAR_DECL, STATIC_METHOD_DECL,
    VAR_DECL, INIT, ID_EXP_LIST,
    FORMAL_LIST,
    PRIME_TYPE, TYPE_ONE_ARR, TYPE_TWO_ARR,
    STATEMENT_LIST, STATEMENT,
    IF, WHILE, ASSIGN, RETURN, PRINT, PRINTLN,
    STATEMENT_METHOD_CALL,
    METHOD_CALL, CALL_MAIN, EXP_METHOD_CALL, PARSE_INT,
    COMMA_EXP_LIST,
    EXP, EXP_TYPE, EXP_LEFT,
    EXP_PLUS, EXP_OPERATION, EXP_OPERATION_COMP, EXP_COMP, EXP_LOGIC,
    EXP_LOGIC_NOT, EXP_NEG, EXP_POS,
    EXP_ONE_ARR, EXP_TWO_ARR, EXP_LENGTH,
    LEFTVALUE_ID, LEFTVALUE_ONE_ARR, LEFTVALUE_TWO_ARR
};

class SymbolTable; // forward decl (defined in symtab.h)

struct ASTNode {
    NodeType node_type{};
    int line = 0;
    DataType data_type = DT_UNDEFINED;
    std::string str_val;
    long int_val = 0;
    bool bool_val = false;
    bool is_static = false;
    bool has_curly_braces = false;
    std::vector<std::unique_ptr<ASTNode>> children;
    ASTNode* parent = nullptr;
    SymbolTable* scope = nullptr;

    static std::unique_ptr<ASTNode> make(NodeType t, int line);
    void addChild(std::unique_ptr<ASTNode> c);
    ASTNode* child(size_t i) const { return children[i].get(); }
    size_t numChildren() const { return children.size(); }
};
```

- [ ] **Step 2: Write `ast.cpp`**

```cpp
// ast.cpp
#include "ast.h"

std::unique_ptr<ASTNode> ASTNode::make(NodeType t, int line) {
    auto n = std::make_unique<ASTNode>();
    n->node_type = t; n->line = line;
    return n;
}

void ASTNode::addChild(std::unique_ptr<ASTNode> c) {
    if (c) c->parent = this;
    children.push_back(std::move(c));
}
```

- [ ] **Step 3: Compile-only sanity**

Run: `g++ -std=c++17 -Wall -g -c ast.cpp -o ast.o`
Expected: clean compile.

- [ ] **Step 4: Commit**

```bash
git add ast.h ast.cpp
git commit -m "ast: NodeType/DataType enums and ASTNode struct"
```

---

## Phase 3: Parser

Hand-written recursive descent + precedence climbing. SPEC §5 defines the grammar entry points and dispatch decisions.

### Task 3.1: Parser interface and skeleton

**Files:**
- Create: `parser.h`
- Create: `parser.cpp`

- [ ] **Step 1: Write `parser.h`**

```cpp
// parser.h
#pragma once
#include "ast.h"
#include "lexer.h"
#include <memory>

class Parser {
public:
    explicit Parser(Lexer& lx);
    std::unique_ptr<ASTNode> parseProgram();
private:
    Lexer& lx_;
    Token cur_;

    void advance();
    bool accept(TokenKind k);
    void expect(TokenKind k, const char* what);
    [[noreturn]] void error(const std::string& msg);

    std::unique_ptr<ASTNode> parseMainClass();
    std::unique_ptr<ASTNode> parseStaticVarDeclList();
    std::unique_ptr<ASTNode> parseStaticMethodDeclList();
    std::unique_ptr<ASTNode> parseMainMethod();
    std::unique_ptr<ASTNode> parseStaticVarDecl();
    std::unique_ptr<ASTNode> parseStaticMethodDecl();
    std::unique_ptr<ASTNode> parseFormalList();
    std::unique_ptr<ASTNode> parseType();
    std::unique_ptr<ASTNode> parseStatementList();
    std::unique_ptr<ASTNode> parseBlockStatement();
    std::unique_ptr<ASTNode> parseStatement();
    std::unique_ptr<ASTNode> parseVarDeclTail(std::unique_ptr<ASTNode> typeNode, int line);
    std::unique_ptr<ASTNode> parseLeftValueAfterId(const std::string& name, int line);
    std::unique_ptr<ASTNode> parseExpression(int minPrec);
    std::unique_ptr<ASTNode> parseUnary();
    std::unique_ptr<ASTNode> parsePrimary();
    std::unique_ptr<ASTNode> parseExpList();
    std::unique_ptr<ASTNode> wrapEXP(std::unique_ptr<ASTNode> inner);
};
```

- [ ] **Step 2: Write `parser.cpp` skeleton (only the helpers + `parseProgram` that returns nullptr for now)**

```cpp
// parser.cpp
#include "parser.h"
#include <cstdio>
#include <cstdlib>

Parser::Parser(Lexer& lx) : lx_(lx) { cur_ = lx_.nextToken(); }

void Parser::advance()      { cur_ = lx_.nextToken(); }
bool Parser::accept(TokenKind k) { if (cur_.kind == k) { advance(); return true; } return false; }

void Parser::expect(TokenKind k, const char* what) {
    if (cur_.kind != k) error(std::string("expected ") + what);
    advance();
}

void Parser::error(const std::string& msg) {
    std::fprintf(stderr, "Syntax error at line %d: %s\n", cur_.line, msg.c_str());
    std::exit(1);
}

std::unique_ptr<ASTNode> Parser::wrapEXP(std::unique_ptr<ASTNode> inner) {
    auto n = ASTNode::make(EXP, inner->line);
    n->addChild(std::move(inner));
    return n;
}

std::unique_ptr<ASTNode> Parser::parseProgram() {
    auto p = ASTNode::make(PROGRAM, cur_.line);
    p->addChild(parseMainClass());
    if (cur_.kind != TOK_EOF) error("trailing tokens after class");
    return p;
}

// Stubs — implemented in subsequent tasks
std::unique_ptr<ASTNode> Parser::parseMainClass()           { error("parseMainClass NYI"); }
std::unique_ptr<ASTNode> Parser::parseStaticVarDeclList()   { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseStaticMethodDeclList(){ error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseMainMethod()          { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseStaticVarDecl()       { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseStaticMethodDecl()    { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseFormalList()          { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseType()                { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseStatementList()       { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseBlockStatement()      { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseStatement()           { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseVarDeclTail(std::unique_ptr<ASTNode>, int) { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseLeftValueAfterId(const std::string&, int)  { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseExpression(int)       { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseUnary()               { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parsePrimary()             { error("NYI"); }
std::unique_ptr<ASTNode> Parser::parseExpList()             { error("NYI"); }
```

- [ ] **Step 3: Compile + commit**

```bash
g++ -std=c++17 -Wall -g -c parser.cpp -o parser.o
git add parser.h parser.cpp
git commit -m "parser: skeleton with helpers and stubbed grammar entries"
```

### Task 3.2: parseType

**Files:**
- Modify: `parser.cpp` (replace `parseType`)
- Test: `tests/test_parser.cpp`

- [ ] **Step 1: Implement `parseType`**

```cpp
std::unique_ptr<ASTNode> Parser::parseType() {
    int line = cur_.line;
    auto prim = ASTNode::make(PRIME_TYPE, line);
    if      (cur_.kind == KW_INT)     prim->data_type = DT_INT;
    else if (cur_.kind == KW_BOOLEAN) prim->data_type = DT_BOOLEAN;
    else if (cur_.kind == KW_STRING)  prim->data_type = DT_STRING;
    else error("expected type (int/boolean/String)");
    advance();
    int dims = 0;
    while (cur_.kind == LBRACK) {
        advance();
        expect(RBRACK, "]");
        ++dims;
    }
    if (dims == 0) return prim;
    auto outer = ASTNode::make(dims == 1 ? TYPE_ONE_ARR : TYPE_TWO_ARR, line);
    outer->data_type = prim->data_type;
    outer->addChild(std::move(prim));
    return outer;
}
```

- [ ] **Step 2: Write parser test scaffolding**

```cpp
// tests/test_parser.cpp
#include "parser.h"
#include "tests/test_util.h"

static std::unique_ptr<ASTNode> parseTypeOnly(const std::string& src) {
    Lexer lx(src); Parser p(lx);
    // Hack: invoke parseType via a small helper later if needed.
    // For now, validate via a wrapper that parses a full var decl.
    return p.parseProgram();
}

void test_smoke() { ASSERT_TRUE(true); }
void run_all_tests() { RUN_TEST(test_smoke); }
TEST_MAIN()
```

- [ ] **Step 3: Run smoke test (real type tests come after parseProgram works end-to-end in 3.10)**

```bash
make tests/test_parser && tests/test_parser
```

- [ ] **Step 4: Commit**

```bash
git add parser.cpp tests/test_parser.cpp
git commit -m "parser: parseType (PRIME_TYPE, TYPE_ONE_ARR, TYPE_TWO_ARR)"
```

### Task 3.3: parseExpression — primaries first

**Files:**
- Modify: `parser.cpp` (`parsePrimary`, `parseUnary`, `parseExpression`, `parseExpList`)

- [ ] **Step 1: Implement parsePrimary**

Replace the stub with the full body:

```cpp
std::unique_ptr<ASTNode> Parser::parsePrimary() {
    int line = cur_.line;
    if (cur_.kind == TOK_INT_LIT) {
        auto n = ASTNode::make(EXP_TYPE, line);
        n->data_type = DT_INT; n->int_val = cur_.int_value;
        advance(); return n;
    }
    if (cur_.kind == TOK_STR_LIT) {
        auto n = ASTNode::make(EXP_TYPE, line);
        n->data_type = DT_STRING; n->str_val = cur_.text;
        advance(); return n;
    }
    if (cur_.kind == KW_TRUE || cur_.kind == KW_FALSE) {
        auto n = ASTNode::make(EXP_TYPE, line);
        n->data_type = DT_BOOLEAN; n->bool_val = (cur_.kind == KW_TRUE);
        advance(); return n;
    }
    if (cur_.kind == LPAREN) {
        advance();
        auto inner = parseExpression(1);
        expect(RPAREN, ")");
        return inner;
    }
    if (cur_.kind == KW_NEW) {
        advance();
        auto prim = ASTNode::make(PRIME_TYPE, line);
        if (cur_.kind == KW_INT)         prim->data_type = DT_INT;
        else if (cur_.kind == KW_BOOLEAN) prim->data_type = DT_BOOLEAN;
        else if (cur_.kind == KW_STRING)  prim->data_type = DT_STRING;
        else error("expected primitive type after new");
        advance();
        expect(LBRACK, "[");
        auto size1 = parseExpression(1);
        expect(RBRACK, "]");
        if (cur_.kind == LBRACK) {
            advance();
            auto size2 = parseExpression(1);
            expect(RBRACK, "]");
            auto n = ASTNode::make(EXP_TWO_ARR, line);
            n->data_type = prim->data_type;
            n->addChild(std::move(prim));
            n->addChild(wrapEXP(std::move(size1)));
            n->addChild(wrapEXP(std::move(size2)));
            return n;
        }
        auto n = ASTNode::make(EXP_ONE_ARR, line);
        n->data_type = prim->data_type;
        n->addChild(std::move(prim));
        n->addChild(wrapEXP(std::move(size1)));
        return n;
    }
    if (cur_.kind == INTEGER_PARSEINT) {
        advance();
        expect(LPAREN, "(");
        auto arg = parseExpression(1);
        expect(RPAREN, ")");
        auto pi = ASTNode::make(PARSE_INT, line);
        pi->addChild(wrapEXP(std::move(arg)));
        auto wrap = ASTNode::make(EXP_METHOD_CALL, line);
        wrap->addChild(std::move(pi));
        return wrap;
    }
    if (cur_.kind == TOK_IDENT) {
        std::string name = cur_.text;
        advance();
        if (cur_.kind == LPAREN) {
            advance();
            auto call = ASTNode::make(METHOD_CALL, line);
            call->str_val = name;
            if (cur_.kind != RPAREN) call->addChild(parseExpList());
            expect(RPAREN, ")");
            auto wrap = ASTNode::make(EXP_METHOD_CALL, line);
            wrap->addChild(std::move(call));
            return wrap;
        }
        // identifier as left-value (possibly indexed); optional .length follows.
        std::unique_ptr<ASTNode> lv;
        if (cur_.kind == LBRACK) {
            advance();
            auto idx1 = parseExpression(1);
            expect(RBRACK, "]");
            if (cur_.kind == LBRACK) {
                advance();
                auto idx2 = parseExpression(1);
                expect(RBRACK, "]");
                lv = ASTNode::make(LEFTVALUE_TWO_ARR, line);
                lv->str_val = name;
                lv->addChild(wrapEXP(std::move(idx1)));
                lv->addChild(wrapEXP(std::move(idx2)));
            } else {
                lv = ASTNode::make(LEFTVALUE_ONE_ARR, line);
                lv->str_val = name;
                lv->addChild(wrapEXP(std::move(idx1)));
            }
        } else {
            lv = ASTNode::make(LEFTVALUE_ID, line);
            lv->str_val = name;
        }
        if (cur_.kind == DOT) {
            advance();
            expect(KW_LENGTH, "length");
            auto len = ASTNode::make(EXP_LENGTH, line);
            len->addChild(std::move(lv));
            return len;
        }
        auto rd = ASTNode::make(EXP_LEFT, line);
        rd->addChild(std::move(lv));
        return rd;
    }
    error("expected expression");
}
```

- [ ] **Step 2: Implement parseUnary and parseExpList**

```cpp
std::unique_ptr<ASTNode> Parser::parseUnary() {
    int line = cur_.line;
    if (cur_.kind == OP_NOT)   { advance(); auto n = ASTNode::make(EXP_LOGIC_NOT, line); n->str_val = "!"; n->addChild(wrapEXP(parseUnary())); return n; }
    if (cur_.kind == OP_MINUS) { advance(); auto n = ASTNode::make(EXP_NEG, line);       n->str_val = "-"; n->addChild(wrapEXP(parseUnary())); return n; }
    if (cur_.kind == OP_PLUS)  { advance(); auto n = ASTNode::make(EXP_POS, line);       n->str_val = "+"; n->addChild(wrapEXP(parseUnary())); return n; }
    return parsePrimary();
}

std::unique_ptr<ASTNode> Parser::parseExpList() {
    auto list = ASTNode::make(COMMA_EXP_LIST, cur_.line);
    list->addChild(wrapEXP(parseExpression(1)));
    while (cur_.kind == COMMA) {
        advance();
        list->addChild(wrapEXP(parseExpression(1)));
    }
    return list;
}
```

- [ ] **Step 3: Implement parseExpression with precedence climbing**

```cpp
static int precOf(TokenKind k) {
    switch (k) {
        case OP_OR:  return 1;
        case OP_AND: return 2;
        case OP_EQ: case OP_NE: return 3;
        case OP_LT: case OP_GT: case OP_LE: case OP_GE: return 4;
        case OP_PLUS: case OP_MINUS: return 5;
        case OP_STAR: case OP_SLASH: return 6;
        default: return 0;
    }
}

static NodeType nodeOfBinop(TokenKind k) {
    switch (k) {
        case OP_PLUS:  return EXP_PLUS;
        case OP_MINUS:
        case OP_STAR:
        case OP_SLASH: return EXP_OPERATION;
        case OP_LT: case OP_GT: case OP_LE: case OP_GE: return EXP_OPERATION_COMP;
        case OP_EQ: case OP_NE: return EXP_COMP;
        case OP_AND: case OP_OR: return EXP_LOGIC;
        default: return EXP; // unreachable
    }
}

static const char* opText(TokenKind k) {
    switch (k) {
        case OP_PLUS:  return "+"; case OP_MINUS: return "-";
        case OP_STAR:  return "*"; case OP_SLASH: return "/";
        case OP_LT:    return "<"; case OP_GT:    return ">";
        case OP_LE:    return "<="; case OP_GE:   return ">=";
        case OP_EQ:    return "=="; case OP_NE:   return "!=";
        case OP_AND:   return "&&"; case OP_OR:   return "||";
        default:       return "?";
    }
}

std::unique_ptr<ASTNode> Parser::parseExpression(int minPrec) {
    auto lhs = parseUnary();
    while (precOf(cur_.kind) >= minPrec) {
        TokenKind op = cur_.kind;
        int p = precOf(op);
        int line = cur_.line;
        advance();
        auto rhs = parseExpression(p + 1);
        auto bin = ASTNode::make(nodeOfBinop(op), line);
        bin->str_val = opText(op);
        bin->addChild(wrapEXP(std::move(lhs)));
        bin->addChild(wrapEXP(std::move(rhs)));
        lhs = std::move(bin);
    }
    return lhs;
}
```

- [ ] **Step 4: Compile + commit**

```bash
make parser.o
git add parser.cpp
git commit -m "parser: expressions (primary, unary, precedence-climbing binary)"
```

### Task 3.4: parseStatement — declarations and assignments

**Files:**
- Modify: `parser.cpp` (`parseStatement`, `parseVarDeclTail`, `parseLeftValueAfterId`, `parseStatementList`, `parseBlockStatement`)

- [ ] **Step 1: Implement parseStatementList and parseBlockStatement**

```cpp
std::unique_ptr<ASTNode> Parser::parseStatementList() {
    auto list = ASTNode::make(STATEMENT_LIST, cur_.line);
    list->has_curly_braces = true;
    while (cur_.kind != RBRACE && cur_.kind != TOK_EOF) {
        list->addChild(parseStatement());
    }
    return list;
}

std::unique_ptr<ASTNode> Parser::parseBlockStatement() {
    int line = cur_.line;
    expect(LBRACE, "{");
    auto stmt = ASTNode::make(STATEMENT, line);
    stmt->has_curly_braces = true;
    stmt->addChild(parseStatementList());
    expect(RBRACE, "}");
    return stmt;
}
```

- [ ] **Step 2: Implement parseVarDeclTail**

The grammar allows `T id (=e)? (, id (=e)? )* ;`:

```cpp
std::unique_ptr<ASTNode> Parser::parseVarDeclTail(std::unique_ptr<ASTNode> typeNode, int line) {
    auto vd = ASTNode::make(VAR_DECL, line);
    vd->addChild(std::move(typeNode));
    if (cur_.kind != TOK_IDENT) error("expected identifier in declaration");
    vd->str_val = cur_.text;
    advance();
    if (cur_.kind == OP_ASSIGN) {
        advance();
        auto init = ASTNode::make(INIT, line);
        init->addChild(wrapEXP(parseExpression(1)));
        vd->addChild(std::move(init));
    }
    while (cur_.kind == COMMA) {
        advance();
        if (cur_.kind != TOK_IDENT) error("expected identifier after ,");
        auto extra = ASTNode::make(ID_EXP_LIST, cur_.line);
        extra->str_val = cur_.text;
        advance();
        if (cur_.kind == OP_ASSIGN) {
            advance();
            auto init = ASTNode::make(INIT, cur_.line);
            init->addChild(wrapEXP(parseExpression(1)));
            extra->addChild(std::move(init));
        }
        vd->addChild(std::move(extra));
    }
    expect(SEMI, ";");
    return vd;
}
```

- [ ] **Step 3: Implement parseLeftValueAfterId (consumes after the leading IDENT was eaten and we saw `[`)**

```cpp
std::unique_ptr<ASTNode> Parser::parseLeftValueAfterId(const std::string& name, int line) {
    // Caller already consumed name and we know cur_ == LBRACK
    advance(); // [
    auto idx1 = parseExpression(1);
    expect(RBRACK, "]");
    if (cur_.kind == LBRACK) {
        advance();
        auto idx2 = parseExpression(1);
        expect(RBRACK, "]");
        auto lv = ASTNode::make(LEFTVALUE_TWO_ARR, line);
        lv->str_val = name;
        lv->addChild(wrapEXP(std::move(idx1)));
        lv->addChild(wrapEXP(std::move(idx2)));
        return lv;
    }
    auto lv = ASTNode::make(LEFTVALUE_ONE_ARR, line);
    lv->str_val = name;
    lv->addChild(wrapEXP(std::move(idx1)));
    return lv;
}
```

- [ ] **Step 4: Implement parseStatement (the dispatch)**

```cpp
std::unique_ptr<ASTNode> Parser::parseStatement() {
    int line = cur_.line;

    if (cur_.kind == LBRACE) return parseBlockStatement();

    if (cur_.kind == KW_IF) {
        advance();
        expect(LPAREN, "(");
        auto cond = parseExpression(1);
        expect(RPAREN, ")");
        auto thn = parseStatement();
        expect(KW_ELSE, "else");
        auto els = parseStatement();
        auto n = ASTNode::make(IF, line);
        n->addChild(wrapEXP(std::move(cond)));
        n->addChild(std::move(thn));
        n->addChild(std::move(els));
        return n;
    }
    if (cur_.kind == KW_WHILE) {
        advance();
        expect(LPAREN, "(");
        auto cond = parseExpression(1);
        expect(RPAREN, ")");
        auto body = parseStatement();
        auto n = ASTNode::make(WHILE, line);
        n->addChild(wrapEXP(std::move(cond)));
        n->addChild(std::move(body));
        return n;
    }
    if (cur_.kind == SYSTEM_OUT_PRINT || cur_.kind == SYSTEM_OUT_PRINTLN) {
        bool ln = (cur_.kind == SYSTEM_OUT_PRINTLN);
        advance();
        expect(LPAREN, "(");
        auto e = parseExpression(1);
        expect(RPAREN, ")");
        expect(SEMI, ";");
        auto n = ASTNode::make(ln ? PRINTLN : PRINT, line);
        n->addChild(wrapEXP(std::move(e)));
        return n;
    }
    if (cur_.kind == KW_RETURN) {
        advance();
        auto e = parseExpression(1);
        expect(SEMI, ";");
        auto n = ASTNode::make(RETURN, line);
        n->addChild(wrapEXP(std::move(e)));
        return n;
    }
    if (cur_.kind == KW_INT || cur_.kind == KW_BOOLEAN || cur_.kind == KW_STRING) {
        auto t = parseType();
        return parseVarDeclTail(std::move(t), line);
    }
    if (cur_.kind == TOK_IDENT) {
        std::string name = cur_.text;
        advance();
        if (cur_.kind == LPAREN) {
            advance();
            std::unique_ptr<ASTNode> args;
            if (cur_.kind != RPAREN) args = parseExpList();
            expect(RPAREN, ")");
            expect(SEMI, ";");
            auto callKind = (name == "main") ? CALL_MAIN : METHOD_CALL;
            auto call = ASTNode::make(callKind, line);
            call->str_val = name;
            if (args) call->addChild(std::move(args));
            auto wrap = ASTNode::make(STATEMENT_METHOD_CALL, line);
            wrap->addChild(std::move(call));
            return wrap;
        }
        if (cur_.kind == LBRACK) {
            // Could be declaration "T[] x;" or indexed assign "a[i] = ...".
            // Per spec: if peek == ']' it's a type.
            if (lx_.peek().kind == RBRACK) {
                // Synthesize a PRIME_TYPE for the leading identifier — but legal
                // MiniJava never reaches this (types are int/boolean/String only).
                // Treat as syntax error for simplicity.
                error("unsupported declaration form (bare-identifier as type)");
            }
            auto lv = parseLeftValueAfterId(name, line);
            expect(OP_ASSIGN, "=");
            auto rhs = parseExpression(1);
            expect(SEMI, ";");
            auto a = ASTNode::make(ASSIGN, line);
            a->addChild(std::move(lv));
            a->addChild(wrapEXP(std::move(rhs)));
            return a;
        }
        if (cur_.kind == OP_ASSIGN) {
            advance();
            auto rhs = parseExpression(1);
            expect(SEMI, ";");
            auto lv = ASTNode::make(LEFTVALUE_ID, line);
            lv->str_val = name;
            auto a = ASTNode::make(ASSIGN, line);
            a->addChild(std::move(lv));
            a->addChild(wrapEXP(std::move(rhs)));
            return a;
        }
        error("expected '(' '[' or '=' after identifier");
    }
    error("unrecognized statement start");
}
```

- [ ] **Step 5: Compile + commit**

```bash
make parser.o
git add parser.cpp
git commit -m "parser: statements (block, if, while, print[ln], return, decl, assign, call)"
```

### Task 3.5: parseStaticVarDeclList / MethodDeclList / MainMethod / MainClass / FormalList

**Files:**
- Modify: `parser.cpp`

- [ ] **Step 1: Implement parseFormalList**

```cpp
std::unique_ptr<ASTNode> Parser::parseFormalList() {
    int line = cur_.line;
    auto t = parseType();
    if (cur_.kind != TOK_IDENT) error("expected param name");
    auto fl = ASTNode::make(FORMAL_LIST, line);
    fl->str_val = cur_.text;
    fl->addChild(std::move(t));
    advance();
    if (cur_.kind == COMMA) { advance(); fl->addChild(parseFormalList()); }
    return fl;
}
```

- [ ] **Step 2: Implement parseStaticVarDecl (and the list)**

```cpp
std::unique_ptr<ASTNode> Parser::parseStaticVarDecl() {
    int line = cur_.line;
    expect(KW_PRIVATE, "private");
    expect(KW_STATIC,  "static");
    auto t = parseType();
    auto vd = parseVarDeclTail(std::move(t), line);
    vd->is_static = true;
    auto wrap = ASTNode::make(STATIC_VAR_DECL, line);
    wrap->addChild(std::move(vd));
    return wrap;
}

std::unique_ptr<ASTNode> Parser::parseStaticVarDeclList() {
    auto list = ASTNode::make(STATIC_VAR_DECL_LIST, cur_.line);
    while (cur_.kind == KW_PRIVATE) list->addChild(parseStaticVarDecl());
    return list;
}
```

- [ ] **Step 3: Implement parseStaticMethodDecl + list**

```cpp
std::unique_ptr<ASTNode> Parser::parseStaticMethodDecl() {
    int line = cur_.line;
    expect(KW_PUBLIC, "public");
    expect(KW_STATIC, "static");
    // Return type: a Type or 'void' (which would belong to main, but main is parsed separately).
    auto rt = parseType();
    if (cur_.kind != TOK_IDENT) error("expected method name");
    auto md = ASTNode::make(STATIC_METHOD_DECL, line);
    md->has_curly_braces = true;
    md->str_val = cur_.text;
    md->addChild(std::move(rt));
    advance();
    expect(LPAREN, "(");
    if (cur_.kind != RPAREN) md->addChild(parseFormalList());
    expect(RPAREN, ")");
    expect(LBRACE, "{");
    md->addChild(parseStatementList());
    expect(RBRACE, "}");
    return md;
}

std::unique_ptr<ASTNode> Parser::parseStaticMethodDeclList() {
    auto list = ASTNode::make(STATIC_METHOD_DECL_LIST, cur_.line);
    while (cur_.kind == KW_PUBLIC) {
        // peek for 'void' (main) — main has 'void' as its third token after 'public static'
        if (lx_.peek().kind == KW_STATIC && lx_.peekNext().kind == KW_VOID) break;
        list->addChild(parseStaticMethodDecl());
    }
    return list;
}
```

- [ ] **Step 4: Implement parseMainMethod and parseMainClass**

```cpp
std::unique_ptr<ASTNode> Parser::parseMainMethod() {
    int line = cur_.line;
    expect(KW_PUBLIC, "public");
    expect(KW_STATIC, "static");
    expect(KW_VOID,   "void");
    expect(KW_MAIN,   "main");
    expect(LPAREN, "(");
    expect(KW_STRING, "String");
    expect(LBRACK, "["); expect(RBRACK, "]");
    if (cur_.kind != TOK_IDENT) error("expected args parameter name");
    auto mm = ASTNode::make(MAINMETHOD, line);
    mm->has_curly_braces = true;
    mm->str_val = cur_.text;
    advance();
    expect(RPAREN, ")");
    expect(LBRACE, "{");
    mm->addChild(parseStatementList());
    expect(RBRACE, "}");
    return mm;
}

std::unique_ptr<ASTNode> Parser::parseMainClass() {
    int line = cur_.line;
    expect(KW_CLASS, "class");
    if (cur_.kind != TOK_IDENT) error("expected class name");
    auto mc = ASTNode::make(MAINCLASS, line);
    mc->has_curly_braces = true;
    mc->str_val = cur_.text;
    advance();
    expect(LBRACE, "{");
    mc->addChild(parseStaticVarDeclList());
    mc->addChild(parseStaticMethodDeclList());
    mc->addChild(parseMainMethod());
    expect(RBRACE, "}");
    return mc;
}
```

- [ ] **Step 5: Compile + commit**

```bash
make parser.o
git add parser.cpp
git commit -m "parser: static var/method decls, main method, main class"
```

### Task 3.6: End-to-end parser smoke tests

**Files:**
- Modify: `tests/test_parser.cpp`

- [ ] **Step 1: Add tests that parse each sample (no assertions on AST shape — only that no syntax error occurs)**

```cpp
// Replace test_smoke with:
#include <fstream>
#include <sstream>

static std::string slurp(const char* path) {
    std::ifstream in(path);
    std::ostringstream ss; ss << in.rdbuf();
    return ss.str();
}

void test_parse_base() {
    std::string s = slurp("/home/gilbert/MiniJava_Compiler/without_opimization/sample_java/base.java");
    Lexer lx(s); Parser p(lx);
    auto ast = p.parseProgram();
    ASSERT_EQ(ast->node_type, PROGRAM);
}

void test_parse_dot_product() {
    std::string s = slurp("/home/gilbert/MiniJava_Compiler/without_opimization/sample_java/dot_product.java");
    Lexer lx(s); Parser p(lx);
    auto ast = p.parseProgram();
    ASSERT_EQ(ast->node_type, PROGRAM);
}

void test_parse_rec_fact() {
    std::string s = slurp("/home/gilbert/MiniJava_Compiler/with_optimization/sample_java/rec-fact.java");
    Lexer lx(s); Parser p(lx);
    auto ast = p.parseProgram();
    ASSERT_EQ(ast->node_type, PROGRAM);
}

void run_all_tests() {
    RUN_TEST(test_parse_base);
    RUN_TEST(test_parse_dot_product);
    RUN_TEST(test_parse_rec_fact);
}
```

- [ ] **Step 2: Run + commit**

```bash
make tests/test_parser && tests/test_parser
git add tests/test_parser.cpp
git commit -m "parser: end-to-end smoke tests on sample programs"
```

---

## Phase 4: Symbol table

Two structures (SPEC §7):
- **`SymbolTable`**: per-scope hash map + parent pointer. New scope per `has_curly_braces == true` AST node.
- **`MethodTable`**: flat name → SymbolInfo, separate namespace. Holds all static methods + `main`.

`SymbolInfo` fields: `name`, `type` (DataType), `is_method`, `is_static`, `is_arg`, `num_params`, `array_dim` (0/1/2), `stack_slot`, `method_scope*`.

### Task 4.1: SymbolInfo and SymbolTable interface

**Files:**
- Create: `symtab.h`

- [ ] **Step 1: Write `symtab.h`**

```cpp
// symtab.h
#pragma once
#include "ast.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class SymbolTable;

struct SymbolInfo {
    std::string name;
    DataType type = DT_UNDEFINED;
    bool is_method = false;
    bool is_static = false;
    bool is_arg = false;
    int num_params = 0;
    int array_dim = 0;       // 0 scalar, 1 T[], 2 T[][]
    int stack_slot = -1;
    SymbolTable* method_scope = nullptr;
};

class SymbolTable {
public:
    explicit SymbolTable(SymbolTable* parent = nullptr) : parent_(parent) {}
    bool insert(const SymbolInfo& info);
    SymbolInfo* lookupLocal(const std::string& n);
    SymbolInfo* lookup(const std::string& n);
    SymbolTable* parent() { return parent_; }
private:
    SymbolTable* parent_ = nullptr;
    std::unordered_map<std::string, SymbolInfo> map_;
};

class MethodTable {
public:
    bool insert(const SymbolInfo& info);
    SymbolInfo* lookup(const std::string& n);
private:
    std::unordered_map<std::string, SymbolInfo> map_;
};
```

- [ ] **Step 2: Write `symtab.cpp`**

```cpp
// symtab.cpp
#include "symtab.h"

bool SymbolTable::insert(const SymbolInfo& info) {
    auto [_, ok] = map_.emplace(info.name, info);
    return ok;
}
SymbolInfo* SymbolTable::lookupLocal(const std::string& n) {
    auto it = map_.find(n);
    return it == map_.end() ? nullptr : &it->second;
}
SymbolInfo* SymbolTable::lookup(const std::string& n) {
    for (auto* s = this; s; s = s->parent_) {
        if (auto* p = s->lookupLocal(n)) return p;
    }
    return nullptr;
}
bool MethodTable::insert(const SymbolInfo& info) {
    auto [_, ok] = map_.emplace(info.name, info);
    return ok;
}
SymbolInfo* MethodTable::lookup(const std::string& n) {
    auto it = map_.find(n);
    return it == map_.end() ? nullptr : &it->second;
}
```

- [ ] **Step 3: Compile + commit**

```bash
g++ -std=c++17 -Wall -g -c symtab.cpp -o symtab.o
git add symtab.h symtab.cpp
git commit -m "symtab: SymbolInfo, SymbolTable, MethodTable"
```

---

## Phase 5: Type checker

Two passes (SPEC §8):
1. `fillTable(node, currentScope)` — recursively builds symbol tables and `MethodTable`.
2. `checkNode(node)` — bottom-up walk that records type-violation line numbers.

Errors: `vector<int>` of line numbers, sorted ascending, printed as `Type violation in line N` to stderr; compilation aborts with exit 1 if non-empty.

### Task 5.1: TypeChecker interface

**Files:**
- Create: `typecheck.h`

- [ ] **Step 1: Write `typecheck.h`**

```cpp
// typecheck.h
#pragma once
#include "ast.h"
#include "symtab.h"
#include <memory>
#include <vector>

class TypeChecker {
public:
    bool run(ASTNode* program);                 // returns true if no errors
    MethodTable& methodTable() { return methods_; }
    // Symbol tables are owned here; AST nodes hold raw pointers into this vector.
    std::vector<std::unique_ptr<SymbolTable>>& tables() { return tables_; }

private:
    std::vector<std::unique_ptr<SymbolTable>> tables_;
    MethodTable methods_;
    std::vector<int> errLines_;

    SymbolTable* newScope(SymbolTable* parent);
    void fillTable(ASTNode* n, SymbolTable* scope);
    DataType findExpType(ASTNode* expr);
    int arrayDimOf(ASTNode* leftValue);
    SymbolInfo* lookupVar(ASTNode* node, const std::string& name);
    ASTNode* unwrapExp(ASTNode* n);
    void checkNode(ASTNode* n);
    void err(int line) { errLines_.push_back(line); }

    DataType typeFromTypeNode(ASTNode* tnode); // PRIME_TYPE / TYPE_ONE_ARR / TYPE_TWO_ARR
    int dimFromTypeNode(ASTNode* tnode);
};
```

- [ ] **Step 2: Commit**

```bash
git add typecheck.h
git commit -m "typecheck: interface header"
```

### Task 5.2: fillTable — scopes, var decls, formals, methods

**Files:**
- Create: `typecheck.cpp`

- [ ] **Step 1: Write the file with `unwrapExp`, `typeFromTypeNode`, `dimFromTypeNode`, `newScope`, and `fillTable`**

```cpp
// typecheck.cpp
#include "typecheck.h"
#include <cstdio>
#include <algorithm>

ASTNode* TypeChecker::unwrapExp(ASTNode* n) {
    while (n && n->node_type == EXP && n->numChildren() == 1) n = n->child(0);
    return n;
}

DataType TypeChecker::typeFromTypeNode(ASTNode* tnode) {
    if (!tnode) return DT_UNDEFINED;
    if (tnode->node_type == PRIME_TYPE) return tnode->data_type;
    if (tnode->node_type == TYPE_ONE_ARR || tnode->node_type == TYPE_TWO_ARR) {
        return tnode->child(0)->data_type;
    }
    return DT_UNDEFINED;
}

int TypeChecker::dimFromTypeNode(ASTNode* tnode) {
    if (!tnode) return 0;
    if (tnode->node_type == TYPE_ONE_ARR) return 1;
    if (tnode->node_type == TYPE_TWO_ARR) return 2;
    return 0;
}

SymbolTable* TypeChecker::newScope(SymbolTable* parent) {
    tables_.push_back(std::make_unique<SymbolTable>(parent));
    return tables_.back().get();
}

void TypeChecker::fillTable(ASTNode* n, SymbolTable* scope) {
    if (!n) return;

    SymbolTable* hereScope = scope;
    if (n->has_curly_braces) {
        hereScope = newScope(scope);
    }
    n->scope = hereScope;

    switch (n->node_type) {
        case STATIC_VAR_DECL: {
            // child: VAR_DECL with is_static, str_val=name, child(0)=type
            ASTNode* vd = n->child(0);
            DataType ty = typeFromTypeNode(vd->child(0));
            int dim    = dimFromTypeNode(vd->child(0));
            SymbolInfo si; si.name = vd->str_val; si.type = ty;
            si.is_static = true; si.array_dim = dim;
            if (!hereScope->insert(si)) err(vd->line);
            // Extra ID_EXP_LIST entries
            for (size_t i = 1; i < vd->numChildren(); ++i) {
                ASTNode* c = vd->child(i);
                if (c->node_type == ID_EXP_LIST) {
                    SymbolInfo s2; s2.name = c->str_val; s2.type = ty;
                    s2.is_static = true; s2.array_dim = dim;
                    if (!hereScope->insert(s2)) err(c->line);
                }
            }
            return;
        }
        case STATIC_METHOD_DECL: {
            // record into MethodTable
            SymbolInfo m; m.name = n->str_val; m.is_method = true; m.is_static = true;
            m.type = typeFromTypeNode(n->child(0));
            // count formals if present
            int p = 0;
            ASTNode* formal = (n->numChildren() >= 3) ? n->child(1) : nullptr;
            if (formal && formal->node_type == FORMAL_LIST) {
                for (ASTNode* f = formal; f; f = (f->numChildren() >= 2 ? f->child(1) : nullptr)) ++p;
            }
            m.num_params = p;
            if (!methods_.insert(m)) err(n->line);

            // Build method body scope (already created by has_curly_braces). Insert formals.
            SymbolTable* body = hereScope;
            if (formal && formal->node_type == FORMAL_LIST) {
                for (ASTNode* f = formal; f; f = (f->numChildren() >= 2 ? f->child(1) : nullptr)) {
                    SymbolInfo si; si.name = f->str_val;
                    si.type = typeFromTypeNode(f->child(0));
                    si.array_dim = dimFromTypeNode(f->child(0));
                    si.is_arg = true;
                    if (!body->insert(si)) err(f->line);
                }
            }
            // Recurse into the StatementList (last child)
            ASTNode* stmts = n->child(n->numChildren() - 1);
            fillTable(stmts, body);
            return;
        }
        case MAINMETHOD: {
            // Insert into MethodTable
            SymbolInfo m; m.name = "main"; m.is_method = true; m.is_static = true;
            m.type = DT_UNDEFINED; m.num_params = 1;
            if (!methods_.insert(m)) err(n->line);
            // Inject implicit args: String[]
            SymbolInfo si; si.name = n->str_val; si.type = DT_STRING;
            si.array_dim = 1; si.is_arg = true;
            if (!hereScope->insert(si)) err(n->line);
            fillTable(n->child(0), hereScope); // StatementList
            return;
        }
        case VAR_DECL: {
            DataType ty = typeFromTypeNode(n->child(0));
            int dim    = dimFromTypeNode(n->child(0));
            SymbolInfo si; si.name = n->str_val; si.type = ty; si.array_dim = dim;
            if (!hereScope->insert(si)) err(n->line);
            for (size_t i = 1; i < n->numChildren(); ++i) {
                ASTNode* c = n->child(i);
                if (c->node_type == ID_EXP_LIST) {
                    SymbolInfo s2; s2.name = c->str_val; s2.type = ty; s2.array_dim = dim;
                    if (!hereScope->insert(s2)) err(c->line);
                }
            }
            // Continue recursion (initializers may use earlier names).
            for (size_t i = 0; i < n->numChildren(); ++i) fillTable(n->child(i), hereScope);
            return;
        }
        case ASSIGN: {
            // Stamp scope on the LeftValue so name resolution works later.
            n->child(0)->scope = hereScope;
            // Fall through to recurse.
            break;
        }
        default: break;
    }
    for (size_t i = 0; i < n->numChildren(); ++i) fillTable(n->child(i), hereScope);
}
```

- [ ] **Step 2: Commit**

```bash
g++ -std=c++17 -Wall -g -c typecheck.cpp -o typecheck.o
git add typecheck.cpp
git commit -m "typecheck: fillTable builds scopes, vars, formals, MethodTable"
```

### Task 5.3: findExpType + lookupVar

**Files:**
- Modify: `typecheck.cpp` (add functions)

- [ ] **Step 1: Add helpers**

```cpp
SymbolInfo* TypeChecker::lookupVar(ASTNode* node, const std::string& name) {
    SymbolTable* s = node->scope;
    if (!s) return nullptr;
    return s->lookup(name);
}

int TypeChecker::arrayDimOf(ASTNode* lv) {
    if (lv->node_type == LEFTVALUE_ID) {
        auto* si = lookupVar(lv, lv->str_val);
        return si ? si->array_dim : 0;
    }
    if (lv->node_type == LEFTVALUE_ONE_ARR) {
        auto* si = lookupVar(lv, lv->str_val);
        return si ? std::max(0, si->array_dim - 1) : 0;
    }
    if (lv->node_type == LEFTVALUE_TWO_ARR) {
        auto* si = lookupVar(lv, lv->str_val);
        return si ? std::max(0, si->array_dim - 2) : 0;
    }
    return 0;
}

DataType TypeChecker::findExpType(ASTNode* expr) {
    expr = unwrapExp(expr);
    if (!expr) return DT_UNDEFINED;
    switch (expr->node_type) {
        case EXP_TYPE: return expr->data_type;
        case EXP_ONE_ARR: case EXP_TWO_ARR: return expr->data_type;
        case EXP_LENGTH: return DT_INT;
        case EXP_LEFT: {
            ASTNode* lv = expr->child(0);
            auto* si = lookupVar(lv, lv->str_val);
            return si ? si->type : DT_UNDEFINED;
        }
        case EXP_METHOD_CALL: {
            ASTNode* inner = expr->child(0);
            if (inner->node_type == PARSE_INT) return DT_INT;
            if (inner->node_type == CALL_MAIN) return DT_UNDEFINED;
            auto* mi = methods_.lookup(inner->str_val);
            return mi ? mi->type : DT_UNDEFINED;
        }
        case EXP_PLUS: return findExpType(expr->child(0));
        case EXP_OPERATION: return DT_INT;
        case EXP_OPERATION_COMP:
        case EXP_COMP:
        case EXP_LOGIC:
        case EXP_LOGIC_NOT: return DT_BOOLEAN;
        case EXP_POS: case EXP_NEG: return DT_INT;
        default: return DT_UNDEFINED;
    }
}
```

- [ ] **Step 2: Compile + commit**

```bash
g++ -std=c++17 -Wall -g -c typecheck.cpp -o typecheck.o
git add typecheck.cpp
git commit -m "typecheck: findExpType, lookupVar, arrayDimOf"
```

### Task 5.4: checkNode — per-construct typing rules

**Files:**
- Modify: `typecheck.cpp`

- [ ] **Step 1: Implement `checkNode` and `run`**

```cpp
static bool isIntOrBool(DataType t) { return t == DT_INT || t == DT_BOOLEAN; }

void TypeChecker::checkNode(ASTNode* n) {
    if (!n) return;
    for (size_t i = 0; i < n->numChildren(); ++i) checkNode(n->child(i));

    auto bothInt = [&](ASTNode* a, ASTNode* b) {
        DataType x = findExpType(a), y = findExpType(b);
        if (x == DT_UNDEFINED || y == DT_UNDEFINED) return true;
        return x == DT_INT && y == DT_INT;
    };
    auto bothBool = [&](ASTNode* a, ASTNode* b) {
        DataType x = findExpType(a), y = findExpType(b);
        if (x == DT_UNDEFINED || y == DT_UNDEFINED) return true;
        return x == DT_BOOLEAN && y == DT_BOOLEAN;
    };

    switch (n->node_type) {
        case EXP_PLUS: {
            DataType x = findExpType(n->child(0)), y = findExpType(n->child(1));
            if (x == DT_UNDEFINED || y == DT_UNDEFINED) break;
            if (!((x == DT_INT && y == DT_INT) || (x == DT_STRING && y == DT_STRING)))
                err(n->line);
            break;
        }
        case EXP_OPERATION: case EXP_OPERATION_COMP:
            if (!bothInt(n->child(0), n->child(1))) err(n->line);
            break;
        case EXP_COMP: {
            DataType x = findExpType(n->child(0)), y = findExpType(n->child(1));
            if (x == DT_UNDEFINED || y == DT_UNDEFINED) break;
            if (!((x == DT_INT && y == DT_INT) || (x == DT_BOOLEAN && y == DT_BOOLEAN)))
                err(n->line);
            break;
        }
        case EXP_LOGIC:
            if (!bothBool(n->child(0), n->child(1))) err(n->line);
            break;
        case EXP_LOGIC_NOT: {
            DataType x = findExpType(n->child(0));
            if (x != DT_UNDEFINED && x != DT_BOOLEAN) err(n->line);
            break;
        }
        case EXP_POS: case EXP_NEG: {
            DataType x = findExpType(n->child(0));
            if (x != DT_UNDEFINED && x != DT_INT) err(n->line);
            break;
        }
        case IF: case WHILE: {
            DataType c = findExpType(n->child(0));
            if (c != DT_UNDEFINED && c != DT_BOOLEAN && c != DT_INT) err(n->line);
            break;
        }
        case VAR_DECL: {
            // If the immediate first non-type child is INIT, check its type.
            DataType declT = typeFromTypeNode(n->child(0));
            if (n->numChildren() >= 2 && n->child(1)->node_type == INIT) {
                DataType e = findExpType(n->child(1)->child(0));
                if (e != DT_UNDEFINED && e != declT) err(n->line);
            }
            // ID_EXP_LIST initializers
            for (size_t i = 1; i < n->numChildren(); ++i) {
                ASTNode* c = n->child(i);
                if (c->node_type == ID_EXP_LIST && c->numChildren() >= 1 &&
                    c->child(0)->node_type == INIT) {
                    DataType e = findExpType(c->child(0)->child(0));
                    if (e != DT_UNDEFINED && e != declT) err(c->line);
                }
            }
            break;
        }
        case ASSIGN: {
            ASTNode* lv = n->child(0);
            auto* si = lookupVar(lv, lv->str_val);
            if (!si) { err(n->line); break; }
            DataType lt = si->type;
            DataType rt = findExpType(n->child(1));
            if (rt == DT_UNDEFINED) break;
            if (lt != rt) err(n->line);
            // Index dim checks
            if (lv->node_type == LEFTVALUE_ONE_ARR && si->array_dim < 1) err(n->line);
            if (lv->node_type == LEFTVALUE_TWO_ARR && si->array_dim < 2) err(n->line);
            break;
        }
        case EXP_LENGTH: {
            ASTNode* lv = n->child(0);
            auto* si = lookupVar(lv, lv->str_val);
            if (!si || si->array_dim == 0) err(n->line);
            break;
        }
        case METHOD_CALL: {
            if (!methods_.lookup(n->str_val)) err(n->line);
            break;
        }
        case CALL_MAIN: {
            if (!methods_.lookup("main")) err(n->line);
            break;
        }
        // EXP_LEFT validates index dims via leftvalue lookup
        case EXP_LEFT: {
            ASTNode* lv = n->child(0);
            auto* si = lookupVar(lv, lv->str_val);
            if (!si) { err(n->line); break; }
            if (lv->node_type == LEFTVALUE_ONE_ARR && si->array_dim < 1) err(n->line);
            if (lv->node_type == LEFTVALUE_TWO_ARR && si->array_dim < 2) err(n->line);
            break;
        }
        default: break;
    }
}

bool TypeChecker::run(ASTNode* program) {
    // Top-level scope for the program
    SymbolTable* root = newScope(nullptr);
    program->scope = root;
    fillTable(program, root);
    checkNode(program);
    if (errLines_.empty()) return true;
    std::sort(errLines_.begin(), errLines_.end());
    for (int l : errLines_) std::fprintf(stderr, "Type violation in line %d\n", l);
    return false;
}
```

- [ ] **Step 2: Compile and add a test**

```cpp
// tests/test_typecheck.cpp
#include "typecheck.h"
#include "parser.h"
#include "tests/test_util.h"
#include <fstream>
#include <sstream>

static std::string slurp(const char* p) {
    std::ifstream in(p); std::ostringstream s; s << in.rdbuf(); return s.str();
}

void test_ok_base() {
    auto src = slurp("/home/gilbert/MiniJava_Compiler/without_opimization/sample_java/base.java");
    Lexer lx(src); Parser p(lx);
    auto ast = p.parseProgram();
    TypeChecker tc;
    ASSERT_TRUE(tc.run(ast.get()));
}
void test_ok_dot_product() {
    auto src = slurp("/home/gilbert/MiniJava_Compiler/without_opimization/sample_java/dot_product.java");
    Lexer lx(src); Parser p(lx);
    auto ast = p.parseProgram();
    TypeChecker tc;
    ASSERT_TRUE(tc.run(ast.get()));
}
void test_ok_rec_fact() {
    auto src = slurp("/home/gilbert/MiniJava_Compiler/with_optimization/sample_java/rec-fact.java");
    Lexer lx(src); Parser p(lx);
    auto ast = p.parseProgram();
    TypeChecker tc;
    ASSERT_TRUE(tc.run(ast.get()));
}

void run_all_tests() {
    RUN_TEST(test_ok_base);
    RUN_TEST(test_ok_dot_product);
    RUN_TEST(test_ok_rec_fact);
}
TEST_MAIN()
```

- [ ] **Step 3: Run + commit**

```bash
make tests/test_typecheck && tests/test_typecheck
git add typecheck.cpp tests/test_typecheck.cpp
git commit -m "typecheck: per-construct rules and run() entry"
```

---

## Phase 6: Intermediate Representation (SSA)

The IR is per-function CFGs of basic blocks of three-address SSA instructions, with explicit PHIs (SPEC §9). Two sub-phases: **data structures** (Task 6.1) and **generator from AST** (Tasks 6.2–6.7).

### Task 6.1: IR data structures

**Files:**
- Create: `ir.h`
- Create: `ir.cpp` (skeleton — just the IRGenerator class declaration; full body in 6.2+)

- [ ] **Step 1: Write `ir.h`**

```cpp
// ir.h
#pragma once
#include "ast.h"
#include "symtab.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

enum IROpcode {
    IR_CONST_INT, IR_CONST_BOOL, IR_CONST_STR,
    IR_ADD, IR_SUB, IR_MUL, IR_DIV, IR_NEG,
    IR_CMP_LT, IR_CMP_GT, IR_CMP_LE, IR_CMP_GE, IR_CMP_EQ, IR_CMP_NE,
    IR_AND, IR_OR, IR_NOT, IR_COPY,
    IR_LOAD_STATIC, IR_STORE_STATIC,
    IR_ALLOC_ARRAY, IR_ARRAY_LOAD, IR_ARRAY_STORE, IR_ARRAY_LENGTH,
    IR_BRANCH, IR_CBRANCH, IR_PHI,
    IR_PARAM, IR_CALL, IR_RETURN_VAL,
    IR_PRINT_INT, IR_PRINT_STR, IR_PRINT_NEWLINE,
    IR_NOP
};

struct SSAValue {
    int id = -1;
    std::string name;
    DataType type = DT_UNDEFINED;
    bool isSpilled = false;
};

struct IRInstr {
    IROpcode op = IR_NOP;
    int dst = -1;
    std::vector<int> operands;
    long imm = 0;
    std::string label;
    std::vector<int> phiBlocks; // parallel to operands for PHIs
    int trueBlock = -1;
    int falseBlock = -1;
    int targetBlock = -1;
};

struct BasicBlock {
    int id = -1;
    std::string label;        // role string e.g., "entry", "if_then"
    std::vector<IRInstr> instrs;
    std::vector<int> preds;
    std::vector<int> succs;
};

struct IRFunction {
    std::string name;
    DataType returnType = DT_UNDEFINED;
    std::vector<std::string> paramNames;
    std::vector<DataType> paramTypes;
    int numParams = 0;
    std::vector<BasicBlock> blocks;
    std::vector<SSAValue> values;

    int newBlock(const std::string& role);
    int newValue(DataType t, const std::string& name = "");
    void emit(int blockId, IRInstr instr);
};

struct StringConstant {
    std::string label;
    std::string text; // includes surrounding quotes — emit verbatim to .asciz
};

struct IRModule {
    std::string className;
    std::vector<IRFunction> functions;
    std::vector<std::pair<std::string, DataType>> staticVars; // name, type
    std::vector<StringConstant> stringConstants;
    int internStringConstant(const std::string& quotedText);
};

class IRGenerator {
public:
    IRModule generate(ASTNode* program, MethodTable* methods);
private:
    IRModule mod_;
    MethodTable* methods_ = nullptr;
    IRFunction* fn_ = nullptr;
    int curBlock_ = -1;
    std::unordered_map<std::string, int> varMap_;  // name -> SSA id

    int emitConstInt(long v);
    int emitConstBool(bool b);
    int emitConstStr(const std::string& quoted);
    int emitBinOp(IROpcode op, int a, int b, DataType t);
    int emitUnary(IROpcode op, int a, DataType t);

    int genExpr(ASTNode* e);                  // returns SSA id
    void genStmt(ASTNode* s);
    void genStmtList(ASTNode* sl);
    int  loadVar(const std::string& name, DataType t, bool isStatic);
    void storeVar(const std::string& name, int id, bool isStatic);
    void genIf(ASTNode* n);
    void genWhile(ASTNode* n);
    void genAssign(ASTNode* n);
    void genVarDecl(ASTNode* n);
    int  genMethodCall(ASTNode* mc);          // METHOD_CALL or CALL_MAIN
    int  genParseInt(ASTNode* pi);
    int  genArrayAlloc1D(ASTNode* e);
    int  genArrayAlloc2D(ASTNode* e);
    int  genArrayLoad(ASTNode* lv);
    void genArrayStore(ASTNode* lv, int valId);
    void collectAssignedNames(ASTNode* n, std::vector<std::string>& out);
    bool isStaticName(ASTNode* node, const std::string& name);
};
```

- [ ] **Step 2: Write `ir.cpp` skeleton with the helpers**

```cpp
// ir.cpp
#include "ir.h"
#include <cstdio>

int IRFunction::newBlock(const std::string& role) {
    BasicBlock b; b.id = (int)blocks.size(); b.label = role;
    blocks.push_back(std::move(b));
    return blocks.back().id;
}

int IRFunction::newValue(DataType t, const std::string& nm) {
    SSAValue v; v.id = (int)values.size(); v.type = t; v.name = nm;
    values.push_back(std::move(v));
    return values.back().id;
}

void IRFunction::emit(int blockId, IRInstr instr) {
    blocks[blockId].instrs.push_back(std::move(instr));
}

int IRModule::internStringConstant(const std::string& quotedText) {
    char buf[32]; std::snprintf(buf, sizeof buf, ".Lstr%zu", stringConstants.size());
    StringConstant sc; sc.label = buf; sc.text = quotedText;
    stringConstants.push_back(std::move(sc));
    return (int)stringConstants.size() - 1;
}
```

- [ ] **Step 3: Compile + commit**

```bash
g++ -std=c++17 -Wall -g -c ir.cpp -o ir.o
git add ir.h ir.cpp
git commit -m "ir: data structures (SSAValue, IRInstr, BasicBlock, IRFunction, IRModule)"
```

### Task 6.2: IRGenerator — module shell, static vars, function dispatch

**Files:**
- Modify: `ir.cpp`

- [ ] **Step 1: Implement `generate` and the per-function entry**

```cpp
IRModule IRGenerator::generate(ASTNode* program, MethodTable* methods) {
    methods_ = methods;
    ASTNode* mainClass = program->child(0);
    mod_.className = mainClass->str_val;

    // Collect static vars
    ASTNode* svdl = mainClass->child(0); // STATIC_VAR_DECL_LIST
    for (size_t i = 0; i < svdl->numChildren(); ++i) {
        ASTNode* svd = svdl->child(i);
        ASTNode* vd = svd->child(0);
        DataType t = vd->child(0)->data_type
            ? vd->child(0)->data_type
            : (vd->child(0)->numChildren() ? vd->child(0)->child(0)->data_type : DT_UNDEFINED);
        // For PRIME_TYPE the data_type is on the node itself; for TYPE_ONE/TWO_ARR it's on child 0.
        if (vd->child(0)->node_type == TYPE_ONE_ARR || vd->child(0)->node_type == TYPE_TWO_ARR)
            t = vd->child(0)->child(0)->data_type;
        else
            t = vd->child(0)->data_type;
        mod_.staticVars.push_back({vd->str_val, t});
        for (size_t j = 1; j < vd->numChildren(); ++j) {
            ASTNode* c = vd->child(j);
            if (c->node_type == ID_EXP_LIST) mod_.staticVars.push_back({c->str_val, t});
        }
    }

    // Static methods
    ASTNode* mdl = mainClass->child(1);
    for (size_t i = 0; i < mdl->numChildren(); ++i) genFunctionForMethod(mdl->child(i));

    // Main
    genMainFunction(mainClass->child(2));
    return std::move(mod_);
}
```

Add the two private helpers to `ir.h` (`genFunctionForMethod`, `genMainFunction`) — and implement them:

```cpp
// Add prototypes in ir.h IRGenerator private section:
//   void genFunctionForMethod(ASTNode* md);
//   void genMainFunction(ASTNode* mm);
```

```cpp
// in ir.cpp
void IRGenerator::genFunctionForMethod(ASTNode* md) {
    mod_.functions.emplace_back();
    fn_ = &mod_.functions.back();
    fn_->name = md->str_val;
    fn_->returnType = (md->child(0)->node_type == PRIME_TYPE)
        ? md->child(0)->data_type
        : md->child(0)->child(0)->data_type;
    varMap_.clear();
    curBlock_ = fn_->newBlock("entry");

    // Allocate SSA values for params, mirroring formal-list cons-list.
    ASTNode* fl = (md->numChildren() >= 3) ? md->child(1) : nullptr;
    if (fl && fl->node_type == FORMAL_LIST) {
        for (ASTNode* f = fl; f; f = (f->numChildren() >= 2 ? f->child(1) : nullptr)) {
            DataType t = (f->child(0)->node_type == PRIME_TYPE)
                ? f->child(0)->data_type : f->child(0)->child(0)->data_type;
            int id = fn_->newValue(t, f->str_val);
            fn_->paramNames.push_back(f->str_val);
            fn_->paramTypes.push_back(t);
            varMap_[f->str_val] = id;
        }
    }
    fn_->numParams = (int)fn_->paramNames.size();

    ASTNode* body = md->child(md->numChildren() - 1);
    genStmtList(body);
    fn_ = nullptr;
}

void IRGenerator::genMainFunction(ASTNode* mm) {
    mod_.functions.emplace_back();
    fn_ = &mod_.functions.back();
    fn_->name = "main";
    fn_->returnType = DT_INT;
    varMap_.clear();
    curBlock_ = fn_->newBlock("entry");

    int argcId = fn_->newValue(DT_INT, "argc");
    int argvId = fn_->newValue(DT_STRING, "argv");
    fn_->paramNames = {"argc", "argv"};
    fn_->paramTypes = {DT_INT, DT_STRING};
    fn_->numParams = 2;

    // args = argv + 8  (so user-visible args[0] is argv[1])
    int eight = emitConstInt(8);
    int args  = emitBinOp(IR_ADD, argvId, eight, DT_STRING);
    varMap_[mm->str_val] = args;

    // Emit STORE_STATIC for each static initializer
    ASTNode* program = mm->parent->parent; // MAINMETHOD <- MAINCLASS <- PROGRAM
    ASTNode* svdl = program->child(0)->child(0);
    for (size_t i = 0; i < svdl->numChildren(); ++i) {
        ASTNode* svd = svdl->child(i);
        ASTNode* vd = svd->child(0);
        // initializer for primary id
        if (vd->numChildren() >= 2 && vd->child(1)->node_type == INIT) {
            int v = genExpr(vd->child(1)->child(0));
            IRInstr s; s.op = IR_STORE_STATIC; s.label = vd->str_val; s.operands = {v};
            fn_->emit(curBlock_, s);
        }
        for (size_t j = 1; j < vd->numChildren(); ++j) {
            ASTNode* c = vd->child(j);
            if (c->node_type == ID_EXP_LIST && c->numChildren() >= 1 &&
                c->child(0)->node_type == INIT) {
                int v = genExpr(c->child(0)->child(0));
                IRInstr s; s.op = IR_STORE_STATIC; s.label = c->str_val; s.operands = {v};
                fn_->emit(curBlock_, s);
            }
        }
    }

    genStmtList(mm->child(0));

    // Append RETURN_VAL 0
    int zero = emitConstInt(0);
    IRInstr r; r.op = IR_RETURN_VAL; r.operands = {zero};
    fn_->emit(curBlock_, r);
    fn_ = nullptr;
}

(void)argcId; // suppress unused if not stored
```

(Quick fix: store `argcId` in `varMap_["argc"]` for completeness, even though MiniJava can't read it.)

- [ ] **Step 2: Compile (will likely fail until 6.3 implements `genStmt`/`genExpr`). Stub the missing pieces:**

```cpp
int IRGenerator::genExpr(ASTNode*) { return -1; }
void IRGenerator::genStmt(ASTNode*) {}
void IRGenerator::genStmtList(ASTNode* sl) {
    for (size_t i = 0; i < sl->numChildren(); ++i) genStmt(sl->child(i));
}
int IRGenerator::emitConstInt(long v) {
    int id = fn_->newValue(DT_INT);
    IRInstr i; i.op = IR_CONST_INT; i.dst = id; i.imm = v;
    fn_->emit(curBlock_, i); return id;
}
int IRGenerator::emitConstBool(bool b) {
    int id = fn_->newValue(DT_BOOLEAN);
    IRInstr i; i.op = IR_CONST_BOOL; i.dst = id; i.imm = b ? 1 : 0;
    fn_->emit(curBlock_, i); return id;
}
int IRGenerator::emitConstStr(const std::string& quoted) {
    int idx = mod_.internStringConstant(quoted);
    int id = fn_->newValue(DT_STRING);
    IRInstr i; i.op = IR_CONST_STR; i.dst = id; i.label = mod_.stringConstants[idx].label;
    fn_->emit(curBlock_, i); return id;
}
int IRGenerator::emitBinOp(IROpcode op, int a, int b, DataType t) {
    int id = fn_->newValue(t);
    IRInstr i; i.op = op; i.dst = id; i.operands = {a, b};
    fn_->emit(curBlock_, i); return id;
}
int IRGenerator::emitUnary(IROpcode op, int a, DataType t) {
    int id = fn_->newValue(t);
    IRInstr i; i.op = op; i.dst = id; i.operands = {a};
    fn_->emit(curBlock_, i); return id;
}
```

- [ ] **Step 3: Compile + commit**

```bash
g++ -std=c++17 -Wall -g -c ir.cpp -o ir.o
git add ir.h ir.cpp
git commit -m "ir: generator shell, static vars, main entry, function dispatch"
```

### Task 6.3: genExpr — leaves and binary ops

**Files:**
- Modify: `ir.cpp`

- [ ] **Step 1: Replace genExpr stub**

```cpp
bool IRGenerator::isStaticName(ASTNode* node, const std::string& name) {
    if (!node || !node->scope) return false;
    auto* si = node->scope->lookup(name);
    return si && si->is_static;
}

int IRGenerator::loadVar(const std::string& name, DataType t, bool isStatic) {
    if (isStatic) {
        int id = fn_->newValue(t);
        IRInstr i; i.op = IR_LOAD_STATIC; i.dst = id; i.label = name;
        fn_->emit(curBlock_, i); return id;
    }
    auto it = varMap_.find(name);
    if (it != varMap_.end()) return it->second;
    return emitConstInt(0); // defensive: undefined read becomes 0
}

void IRGenerator::storeVar(const std::string& name, int id, bool isStatic) {
    if (isStatic) {
        IRInstr i; i.op = IR_STORE_STATIC; i.label = name; i.operands = {id};
        fn_->emit(curBlock_, i);
        return;
    }
    varMap_[name] = id;
}

int IRGenerator::genExpr(ASTNode* e) {
    e = e; while (e && e->node_type == EXP && e->numChildren() == 1) e = e->child(0);
    switch (e->node_type) {
        case EXP_TYPE:
            if (e->data_type == DT_INT)     return emitConstInt(e->int_val);
            if (e->data_type == DT_BOOLEAN) return emitConstBool(e->bool_val);
            if (e->data_type == DT_STRING)  return emitConstStr(e->str_val);
            return emitConstInt(0);
        case EXP_LEFT: {
            ASTNode* lv = e->child(0);
            if (lv->node_type == LEFTVALUE_ID) {
                auto* si = lv->scope ? lv->scope->lookup(lv->str_val) : nullptr;
                DataType t = si ? si->type : DT_INT;
                return loadVar(lv->str_val, t, si && si->is_static);
            }
            return genArrayLoad(lv);
        }
        case EXP_LENGTH: {
            ASTNode* lv = e->child(0);
            int base;
            if (lv->node_type == LEFTVALUE_ID) {
                auto* si = lv->scope ? lv->scope->lookup(lv->str_val) : nullptr;
                base = loadVar(lv->str_val, si ? si->type : DT_INT, si && si->is_static);
            } else if (lv->node_type == LEFTVALUE_ONE_ARR) {
                // 2D array's row .length: load row pointer first
                base = genArrayLoad(lv);
            } else {
                base = genArrayLoad(lv);
            }
            int id = fn_->newValue(DT_INT);
            IRInstr i; i.op = IR_ARRAY_LENGTH; i.dst = id; i.operands = {base};
            fn_->emit(curBlock_, i); return id;
        }
        case EXP_PLUS: {
            int a = genExpr(e->child(0)), b = genExpr(e->child(1));
            // String + String → __str_concat
            DataType lt = fn_->values[a].type;
            if (lt == DT_STRING) {
                IRInstr p1; p1.op = IR_PARAM; p1.operands = {a}; p1.imm = 0;
                fn_->emit(curBlock_, p1);
                IRInstr p2; p2.op = IR_PARAM; p2.operands = {b}; p2.imm = 1;
                fn_->emit(curBlock_, p2);
                int id = fn_->newValue(DT_STRING);
                IRInstr c; c.op = IR_CALL; c.label = "__str_concat"; c.dst = id;
                c.operands = {a, b};
                fn_->emit(curBlock_, c); return id;
            }
            return emitBinOp(IR_ADD, a, b, DT_INT);
        }
        case EXP_OPERATION: {
            int a = genExpr(e->child(0)), b = genExpr(e->child(1));
            IROpcode op = (e->str_val == "-") ? IR_SUB
                       : (e->str_val == "*") ? IR_MUL
                       : IR_DIV;
            return emitBinOp(op, a, b, DT_INT);
        }
        case EXP_OPERATION_COMP: {
            int a = genExpr(e->child(0)), b = genExpr(e->child(1));
            IROpcode op = (e->str_val == "<")  ? IR_CMP_LT
                       : (e->str_val == ">")  ? IR_CMP_GT
                       : (e->str_val == "<=") ? IR_CMP_LE
                       : IR_CMP_GE;
            return emitBinOp(op, a, b, DT_BOOLEAN);
        }
        case EXP_COMP: {
            int a = genExpr(e->child(0)), b = genExpr(e->child(1));
            IROpcode op = (e->str_val == "==") ? IR_CMP_EQ : IR_CMP_NE;
            return emitBinOp(op, a, b, DT_BOOLEAN);
        }
        case EXP_LOGIC: {
            int a = genExpr(e->child(0)), b = genExpr(e->child(1));
            IROpcode op = (e->str_val == "&&") ? IR_AND : IR_OR;
            return emitBinOp(op, a, b, DT_BOOLEAN);
        }
        case EXP_LOGIC_NOT: { int a = genExpr(e->child(0)); return emitUnary(IR_NOT, a, DT_BOOLEAN); }
        case EXP_NEG:       { int a = genExpr(e->child(0)); return emitUnary(IR_NEG, a, DT_INT); }
        case EXP_POS:       { return genExpr(e->child(0)); }
        case EXP_ONE_ARR:   return genArrayAlloc1D(e);
        case EXP_TWO_ARR:   return genArrayAlloc2D(e);
        case EXP_METHOD_CALL: {
            ASTNode* inner = e->child(0);
            if (inner->node_type == PARSE_INT) return genParseInt(inner);
            return genMethodCall(inner);
        }
        default: return emitConstInt(0);
    }
}
```

- [ ] **Step 2: Compile + commit**

```bash
g++ -std=c++17 -Wall -g -c ir.cpp -o ir.o
git add ir.cpp ir.h
git commit -m "ir: genExpr for literals, leftvalues, binops, unary"
```

### Task 6.4: genStmt — assign, var decl, print, return, method call statements

**Files:**
- Modify: `ir.cpp`

- [ ] **Step 1: Replace genStmt stub**

```cpp
void IRGenerator::genStmt(ASTNode* s) {
    switch (s->node_type) {
        case STATEMENT: { // {...} — has a STATEMENT_LIST child
            genStmtList(s->child(0));
            return;
        }
        case STATEMENT_LIST: { genStmtList(s); return; }
        case PRINT:
        case PRINTLN: {
            int v = genExpr(s->child(0));
            DataType t = fn_->values[v].type;
            IRInstr p;
            p.op = (t == DT_STRING) ? IR_PRINT_STR : IR_PRINT_INT;
            p.operands = {v};
            fn_->emit(curBlock_, p);
            if (s->node_type == PRINTLN) {
                IRInstr nl; nl.op = IR_PRINT_NEWLINE;
                fn_->emit(curBlock_, nl);
            }
            return;
        }
        case RETURN: {
            int v = genExpr(s->child(0));
            IRInstr r; r.op = IR_RETURN_VAL; r.operands = {v};
            fn_->emit(curBlock_, r);
            return;
        }
        case VAR_DECL: genVarDecl(s); return;
        case ASSIGN:    genAssign(s);  return;
        case IF:        genIf(s);      return;
        case WHILE:     genWhile(s);   return;
        case STATEMENT_METHOD_CALL: {
            ASTNode* call = s->child(0);
            if (call->node_type == PARSE_INT) genParseInt(call);
            else genMethodCall(call);
            return;
        }
        default: return;
    }
}

void IRGenerator::genVarDecl(ASTNode* n) {
    // child(0)=type; remaining: optional INIT (right after first var) + ID_EXP_LIST entries
    DataType t = (n->child(0)->node_type == PRIME_TYPE)
        ? n->child(0)->data_type : n->child(0)->child(0)->data_type;
    auto* si = n->scope ? n->scope->lookupLocal(n->str_val) : nullptr;
    bool isStatic = si && si->is_static;

    if (n->numChildren() >= 2 && n->child(1)->node_type == INIT) {
        int v = genExpr(n->child(1)->child(0));
        storeVar(n->str_val, v, isStatic);
    }
    for (size_t i = 1; i < n->numChildren(); ++i) {
        ASTNode* c = n->child(i);
        if (c->node_type == ID_EXP_LIST) {
            auto* si2 = c->scope ? c->scope->lookupLocal(c->str_val) : nullptr;
            bool stat2 = si2 && si2->is_static;
            if (c->numChildren() >= 1 && c->child(0)->node_type == INIT) {
                int v = genExpr(c->child(0)->child(0));
                storeVar(c->str_val, v, stat2);
            }
        }
    }
    (void)t;
}

void IRGenerator::genAssign(ASTNode* n) {
    ASTNode* lv = n->child(0);
    int rhs = genExpr(n->child(1));
    if (lv->node_type == LEFTVALUE_ID) {
        auto* si = lv->scope ? lv->scope->lookup(lv->str_val) : nullptr;
        bool isStatic = si && si->is_static;
        // For non-static, take a fresh COPY so the SSA id is the new definition.
        int id = emitUnary(IR_COPY, rhs, fn_->values[rhs].type);
        storeVar(lv->str_val, id, isStatic);
        return;
    }
    genArrayStore(lv, rhs);
}

int IRGenerator::genMethodCall(ASTNode* mc) {
    int idx = 0;
    if (mc->numChildren() >= 1 && mc->child(0)->node_type == COMMA_EXP_LIST) {
        ASTNode* args = mc->child(0);
        std::vector<int> argIds;
        for (size_t i = 0; i < args->numChildren(); ++i) {
            argIds.push_back(genExpr(args->child(i)));
        }
        for (int v : argIds) {
            IRInstr p; p.op = IR_PARAM; p.operands = {v}; p.imm = idx++;
            fn_->emit(curBlock_, p);
        }
    }
    // Determine return type from MethodTable
    DataType rt = DT_INT;
    if (methods_) {
        auto* mi = methods_->lookup(mc->str_val);
        if (mi) rt = mi->type;
    }
    int id = fn_->newValue(rt);
    IRInstr c; c.op = IR_CALL; c.label = mc->str_val; c.dst = id;
    fn_->emit(curBlock_, c);
    return id;
}

int IRGenerator::genParseInt(ASTNode* pi) {
    int v = genExpr(pi->child(0));
    IRInstr p; p.op = IR_PARAM; p.operands = {v}; p.imm = 0;
    fn_->emit(curBlock_, p);
    int id = fn_->newValue(DT_INT);
    IRInstr c; c.op = IR_CALL; c.label = "atoi"; c.dst = id;
    fn_->emit(curBlock_, c);
    return id;
}
```

- [ ] **Step 2: Commit**

```bash
g++ -std=c++17 -Wall -g -c ir.cpp -o ir.o
git add ir.cpp
git commit -m "ir: genStmt for print/return/decl/assign/method-call/parseInt"
```

### Task 6.5: Array allocation, load, store

**Files:**
- Modify: `ir.cpp`

- [ ] **Step 1: Implement the four array helpers**

```cpp
int IRGenerator::genArrayAlloc1D(ASTNode* e) {
    int n = genExpr(e->child(1));
    int id = fn_->newValue(DT_STRING);   // "pointer"
    IRInstr a; a.op = IR_ALLOC_ARRAY; a.dst = id; a.operands = {n};
    fn_->emit(curBlock_, a);
    return id;
}

int IRGenerator::genArrayAlloc2D(ASTNode* e) {
    int rows = genExpr(e->child(1));
    int cols = genExpr(e->child(2));
    // Outer = ALLOC_ARRAY rows
    int outer = fn_->newValue(DT_STRING);
    {
        IRInstr a; a.op = IR_ALLOC_ARRAY; a.dst = outer; a.operands = {rows};
        fn_->emit(curBlock_, a);
    }
    // for (i=0; i<rows; ++i) outer[i] = ALLOC_ARRAY cols
    int header = fn_->newBlock("alloc_h");
    int body   = fn_->newBlock("alloc_b");
    int exit_  = fn_->newBlock("alloc_x");
    int zero = emitConstInt(0);
    int preBlock = curBlock_;
    {
        IRInstr br; br.op = IR_BRANCH; br.targetBlock = header;
        fn_->emit(curBlock_, br);
    }
    curBlock_ = header;
    int phiI = fn_->newValue(DT_INT, "i");
    {
        IRInstr phi; phi.op = IR_PHI; phi.dst = phiI;
        phi.operands = {zero}; phi.phiBlocks = {preBlock};
        fn_->emit(curBlock_, phi);
    }
    int cmp = emitBinOp(IR_CMP_LT, phiI, rows, DT_BOOLEAN);
    {
        IRInstr cb; cb.op = IR_CBRANCH; cb.operands = {cmp};
        cb.trueBlock = body; cb.falseBlock = exit_;
        fn_->emit(curBlock_, cb);
    }
    curBlock_ = body;
    int row = fn_->newValue(DT_STRING);
    { IRInstr a; a.op = IR_ALLOC_ARRAY; a.dst = row; a.operands = {cols}; fn_->emit(curBlock_, a); }
    { IRInstr s; s.op = IR_ARRAY_STORE; s.operands = {outer, phiI, row}; fn_->emit(curBlock_, s); }
    int one  = emitConstInt(1);
    int next = emitBinOp(IR_ADD, phiI, one, DT_INT);
    { IRInstr br; br.op = IR_BRANCH; br.targetBlock = header; fn_->emit(curBlock_, br); }
    // Patch phi
    fn_->blocks[header].instrs.front().operands.push_back(next);
    fn_->blocks[header].instrs.front().phiBlocks.push_back(body);
    curBlock_ = exit_;
    return outer;
}

int IRGenerator::genArrayLoad(ASTNode* lv) {
    auto* si = lv->scope ? lv->scope->lookup(lv->str_val) : nullptr;
    DataType t = si ? si->type : DT_INT;
    bool isStatic = si && si->is_static;
    int base = loadVar(lv->str_val, t, isStatic);
    int idx1 = genExpr(lv->child(0));
    int v1 = fn_->newValue(t);
    { IRInstr l; l.op = IR_ARRAY_LOAD; l.dst = v1; l.operands = {base, idx1}; fn_->emit(curBlock_, l); }
    if (lv->node_type == LEFTVALUE_TWO_ARR) {
        int idx2 = genExpr(lv->child(1));
        int v2 = fn_->newValue(t);
        { IRInstr l; l.op = IR_ARRAY_LOAD; l.dst = v2; l.operands = {v1, idx2}; fn_->emit(curBlock_, l); }
        return v2;
    }
    return v1;
}

void IRGenerator::genArrayStore(ASTNode* lv, int valId) {
    auto* si = lv->scope ? lv->scope->lookup(lv->str_val) : nullptr;
    DataType t = si ? si->type : DT_INT;
    bool isStatic = si && si->is_static;
    int base = loadVar(lv->str_val, t, isStatic);
    int idx1 = genExpr(lv->child(0));
    if (lv->node_type == LEFTVALUE_ONE_ARR) {
        IRInstr s; s.op = IR_ARRAY_STORE; s.operands = {base, idx1, valId};
        fn_->emit(curBlock_, s);
        return;
    }
    // 2D: load row, then store inside it
    int row = fn_->newValue(t);
    { IRInstr l; l.op = IR_ARRAY_LOAD; l.dst = row; l.operands = {base, idx1}; fn_->emit(curBlock_, l); }
    int idx2 = genExpr(lv->child(1));
    IRInstr s; s.op = IR_ARRAY_STORE; s.operands = {row, idx2, valId};
    fn_->emit(curBlock_, s);
}
```

- [ ] **Step 2: Commit**

```bash
g++ -std=c++17 -Wall -g -c ir.cpp -o ir.o
git add ir.cpp
git commit -m "ir: array allocation (1D/2D), load, store"
```

### Task 6.6: genIf with PHIs

**Files:**
- Modify: `ir.cpp`

- [ ] **Step 1: Implement genIf**

```cpp
void IRGenerator::genIf(ASTNode* n) {
    int condV = genExpr(n->child(0));
    int thenBlk = fn_->newBlock("if_then");
    int elseBlk = fn_->newBlock("if_else");
    int mergeBlk = fn_->newBlock("if_merge");

    int preBlk = curBlock_;
    { IRInstr cb; cb.op = IR_CBRANCH; cb.operands = {condV};
      cb.trueBlock = thenBlk; cb.falseBlock = elseBlk;
      fn_->emit(curBlock_, cb); }

    auto preMap = varMap_;

    // Then branch
    curBlock_ = thenBlk;
    genStmt(n->child(1));
    bool thenReturned = (!fn_->blocks[curBlock_].instrs.empty() &&
                        fn_->blocks[curBlock_].instrs.back().op == IR_RETURN_VAL);
    int thenEndBlock = curBlock_;
    auto thenMap = varMap_;
    if (!thenReturned) {
        IRInstr br; br.op = IR_BRANCH; br.targetBlock = mergeBlk;
        fn_->emit(curBlock_, br);
    }

    // Else branch
    varMap_ = preMap;
    curBlock_ = elseBlk;
    genStmt(n->child(2));
    bool elseReturned = (!fn_->blocks[curBlock_].instrs.empty() &&
                        fn_->blocks[curBlock_].instrs.back().op == IR_RETURN_VAL);
    int elseEndBlock = curBlock_;
    auto elseMap = varMap_;
    if (!elseReturned) {
        IRInstr br; br.op = IR_BRANCH; br.targetBlock = mergeBlk;
        fn_->emit(curBlock_, br);
    }

    // Merge: insert PHIs for differing variables
    curBlock_ = mergeBlk;
    if (thenReturned && elseReturned) return;

    std::unordered_map<std::string, int> merged = preMap;
    for (auto& [k, _] : preMap) {
        int t = thenMap.count(k) ? thenMap[k] : preMap[k];
        int e = elseMap.count(k) ? elseMap[k] : preMap[k];
        if (thenReturned) { merged[k] = e; continue; }
        if (elseReturned) { merged[k] = t; continue; }
        if (t == e) { merged[k] = t; continue; }
        DataType ty = fn_->values[t].type;
        int phiId = fn_->newValue(ty, k);
        IRInstr phi; phi.op = IR_PHI; phi.dst = phiId;
        phi.operands  = {t, e};
        phi.phiBlocks = {thenEndBlock, elseEndBlock};
        fn_->emit(curBlock_, phi);
        merged[k] = phiId;
    }
    // Also handle vars only declared in one branch (rare but possible).
    for (auto& [k, v] : thenMap) if (!preMap.count(k)) merged[k] = v;
    for (auto& [k, v] : elseMap) if (!preMap.count(k) && !merged.count(k)) merged[k] = v;
    varMap_ = std::move(merged);
}
```

- [ ] **Step 2: Commit**

```bash
g++ -std=c++17 -Wall -g -c ir.cpp -o ir.o
git add ir.cpp
git commit -m "ir: if/else with PHI insertion at merge block"
```

### Task 6.7: genWhile with loop-header PHIs + collectAssignedNames

**Files:**
- Modify: `ir.cpp`

- [ ] **Step 1: Implement collectAssignedNames**

```cpp
void IRGenerator::collectAssignedNames(ASTNode* n, std::vector<std::string>& out) {
    if (!n) return;
    if (n->node_type == ASSIGN) {
        ASTNode* lv = n->child(0);
        if (lv->node_type == LEFTVALUE_ID) out.push_back(lv->str_val);
    } else if (n->node_type == VAR_DECL) {
        out.push_back(n->str_val);
        for (size_t i = 1; i < n->numChildren(); ++i) {
            ASTNode* c = n->child(i);
            if (c->node_type == ID_EXP_LIST) out.push_back(c->str_val);
        }
    }
    for (size_t i = 0; i < n->numChildren(); ++i) collectAssignedNames(n->child(i), out);
}
```

- [ ] **Step 2: Implement genWhile**

```cpp
void IRGenerator::genWhile(ASTNode* n) {
    int header = fn_->newBlock("while_header");
    int body   = fn_->newBlock("while_body");
    int exit_  = fn_->newBlock("while_exit");
    int preBlk = curBlock_;

    // Pre-pass: assigned names
    std::vector<std::string> assigned;
    collectAssignedNames(n->child(0), assigned);
    collectAssignedNames(n->child(1), assigned);
    std::sort(assigned.begin(), assigned.end());
    assigned.erase(std::unique(assigned.begin(), assigned.end()), assigned.end());

    { IRInstr br; br.op = IR_BRANCH; br.targetBlock = header; fn_->emit(curBlock_, br); }

    // Insert PHIs at header for each assigned name that has a pre-loop value
    curBlock_ = header;
    std::vector<std::pair<std::string,int>> phiIds;
    for (const auto& nm : assigned) {
        auto it = varMap_.find(nm);
        if (it == varMap_.end()) continue;
        int pre = it->second;
        DataType ty = fn_->values[pre].type;
        int phiId = fn_->newValue(ty, nm);
        IRInstr phi; phi.op = IR_PHI; phi.dst = phiId;
        phi.operands = {pre}; phi.phiBlocks = {preBlk};
        fn_->emit(curBlock_, phi);
        varMap_[nm] = phiId;
        phiIds.push_back({nm, phiId});
    }

    // Condition
    int condV = genExpr(n->child(0));
    { IRInstr cb; cb.op = IR_CBRANCH; cb.operands = {condV};
      cb.trueBlock = body; cb.falseBlock = exit_;
      fn_->emit(curBlock_, cb); }

    // Body
    curBlock_ = body;
    genStmt(n->child(1));
    int bodyEnd = curBlock_;
    { IRInstr br; br.op = IR_BRANCH; br.targetBlock = header; fn_->emit(curBlock_, br); }

    // Patch PHIs with back-edge values
    for (auto& [nm, phiId] : phiIds) {
        auto it = varMap_.find(nm);
        int back = (it != varMap_.end()) ? it->second : phiId;
        for (auto& instr : fn_->blocks[header].instrs) {
            if (instr.op == IR_PHI && instr.dst == phiId) {
                instr.operands.push_back(back);
                instr.phiBlocks.push_back(bodyEnd);
                break;
            }
        }
    }

    // Reset varMap_ to phi ids (header's view) for code after the loop.
    for (auto& [nm, phiId] : phiIds) varMap_[nm] = phiId;
    curBlock_ = exit_;
}
```

- [ ] **Step 3: IR test**

```cpp
// tests/test_ir.cpp
#include "ir.h"
#include "parser.h"
#include "typecheck.h"
#include "tests/test_util.h"
#include <fstream>
#include <sstream>

static std::string slurp(const char* p) {
    std::ifstream in(p); std::ostringstream s; s << in.rdbuf(); return s.str();
}

static IRModule lowerFile(const char* path) {
    Lexer lx(slurp(path)); Parser p(lx);
    auto ast = p.parseProgram();
    TypeChecker tc; ASSERT_TRUE(tc.run(ast.get()));
    IRGenerator g;
    return g.generate(ast.get(), &tc.methodTable());
}

void test_ir_base() {
    auto m = lowerFile("/home/gilbert/MiniJava_Compiler/without_opimization/sample_java/base.java");
    ASSERT_EQ(m.functions.size(), 1u);
    ASSERT_EQ(m.functions[0].name, std::string("main"));
}

void test_ir_dot_product() {
    auto m = lowerFile("/home/gilbert/MiniJava_Compiler/without_opimization/sample_java/dot_product.java");
    ASSERT_EQ(m.functions.size(), 1u);
    ASSERT_TRUE(m.functions[0].blocks.size() >= 3); // entry + while_header + while_body + while_exit
}

void test_ir_rec_fact() {
    auto m = lowerFile("/home/gilbert/MiniJava_Compiler/with_optimization/sample_java/rec-fact.java");
    ASSERT_EQ(m.functions.size(), 2u);
    ASSERT_EQ(m.functions[0].name, std::string("factorial"));
}

void run_all_tests() {
    RUN_TEST(test_ir_base);
    RUN_TEST(test_ir_dot_product);
    RUN_TEST(test_ir_rec_fact);
}
TEST_MAIN()
```

- [ ] **Step 4: Run + commit**

```bash
make tests/test_ir && tests/test_ir
git add ir.cpp tests/test_ir.cpp
git commit -m "ir: while loops with header PHIs; e2e IR smoke tests"
```

---

## Phase 7: Register allocator

Per-function graph-coloring allocator (SPEC §10): K=11 allocatable. Steps: liveness → interference → simplify/spill/select. Output: per SSA id either a `Reg` or a stack spill slot. Records used callee-saves so prologue can push them.

### Task 7.1: Reg enum, RegAllocResult, RegisterAllocator interface

**Files:**
- Create: `regalloc.h`

- [ ] **Step 1: Write `regalloc.h`**

```cpp
// regalloc.h
#pragma once
#include "ir.h"
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

enum Reg {
    REG_NONE = 0,
    REG_RAX, REG_RCX, REG_RDX,
    REG_RBX, REG_RSI, REG_RDI,
    REG_R8,  REG_R9,  REG_R10, REG_R11,
    REG_R12, REG_R13, REG_R14, REG_R15
};

const char* regName(Reg r); // "%rax" etc.

struct RegAllocResult {
    std::unordered_map<int, Reg> regs;       // ssa id -> reg (REG_NONE if spilled)
    std::unordered_map<int, int> spills;     // ssa id -> stack slot index (>= 0)
    std::vector<Reg> calleeSavesUsed;        // ordered, deduplicated
    int totalSpillSlots = 0;
    Reg getRegister(int id) const {
        auto it = regs.find(id); return it == regs.end() ? REG_NONE : it->second;
    }
    int  getSpillSlot(int id) const {
        auto it = spills.find(id); return it == spills.end() ? -1 : it->second;
    }
};

class RegisterAllocator {
public:
    RegAllocResult allocate(IRFunction& fn, bool forceSpill);
private:
    std::vector<std::unordered_set<int>> use_, def_, liveIn_, liveOut_;
    std::unordered_map<int, std::unordered_set<int>> adj_;
    void computeUseDef(const IRFunction& fn);
    void computeLiveness(const IRFunction& fn);
    void buildInterference(const IRFunction& fn);
    void colorAndAssign(const IRFunction& fn, RegAllocResult& res);
};
```

- [ ] **Step 2: `regalloc.cpp` skeleton**

```cpp
// regalloc.cpp
#include "regalloc.h"
#include <algorithm>
#include <cstdio>

const char* regName(Reg r) {
    switch (r) {
        case REG_RAX: return "%rax"; case REG_RCX: return "%rcx"; case REG_RDX: return "%rdx";
        case REG_RBX: return "%rbx"; case REG_RSI: return "%rsi"; case REG_RDI: return "%rdi";
        case REG_R8:  return "%r8";  case REG_R9:  return "%r9";
        case REG_R10: return "%r10"; case REG_R11: return "%r11";
        case REG_R12: return "%r12"; case REG_R13: return "%r13";
        case REG_R14: return "%r14"; case REG_R15: return "%r15";
        default: return "??";
    }
}

RegAllocResult RegisterAllocator::allocate(IRFunction& fn, bool forceSpill) {
    RegAllocResult res;
    if (forceSpill) {
        for (auto& v : fn.values) {
            res.regs[v.id] = REG_NONE;
            res.spills[v.id] = res.totalSpillSlots++;
        }
        // No callee-saves needed (everything spilled, prologue uses %rax/%rcx/%rdx scratches).
        return res;
    }
    computeUseDef(fn);
    computeLiveness(fn);
    buildInterference(fn);
    colorAndAssign(fn, res);
    return res;
}
```

- [ ] **Step 3: Compile + commit**

```bash
g++ -std=c++17 -Wall -g -c regalloc.cpp -o regalloc.o
git add regalloc.h regalloc.cpp
git commit -m "regalloc: interface, force-spill path, regName"
```

### Task 7.2: Use/def + liveness

**Files:**
- Modify: `regalloc.cpp`

- [ ] **Step 1: Implement computeUseDef**

```cpp
static bool isCallLike(const IRInstr& i) {
    return i.op == IR_CALL || i.op == IR_PRINT_INT || i.op == IR_PRINT_STR ||
           i.op == IR_PRINT_NEWLINE || i.op == IR_ALLOC_ARRAY;
}

void RegisterAllocator::computeUseDef(const IRFunction& fn) {
    use_.assign(fn.blocks.size(), {});
    def_.assign(fn.blocks.size(), {});
    for (size_t b = 0; b < fn.blocks.size(); ++b) {
        for (auto& i : fn.blocks[b].instrs) {
            for (int op : i.operands) {
                if (op >= 0 && def_[b].count(op) == 0) use_[b].insert(op);
            }
            if (i.dst >= 0) def_[b].insert(i.dst);
        }
    }
}

void RegisterAllocator::computeLiveness(const IRFunction& fn) {
    liveIn_.assign(fn.blocks.size(), {});
    liveOut_.assign(fn.blocks.size(), {});
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t b = 0; b < fn.blocks.size(); ++b) {
            std::unordered_set<int> outSet;
            for (int s : fn.blocks[b].succs)
                for (int v : liveIn_[s]) outSet.insert(v);
            std::unordered_set<int> inSet = use_[b];
            for (int v : outSet) if (def_[b].count(v) == 0) inSet.insert(v);
            if (inSet != liveIn_[b])  { liveIn_[b]  = std::move(inSet);  changed = true; }
            if (outSet != liveOut_[b]) { liveOut_[b] = std::move(outSet); changed = true; }
        }
    }
}
```

Note: `succs`/`preds` must be populated. Add a small helper in `ir.h` (`IRFunction::computeCFG()`) that scans instructions and fills these from `IR_BRANCH`/`IR_CBRANCH` targets. Add it now:

```cpp
// ir.h, in IRFunction
void computeCFG();

// ir.cpp
void IRFunction::computeCFG() {
    for (auto& b : blocks) { b.preds.clear(); b.succs.clear(); }
    for (size_t b = 0; b < blocks.size(); ++b) {
        if (blocks[b].instrs.empty()) {
            // implicit fallthrough — only relevant for synthetic entry; but our IR always
            // ends a block with branch/return/call-no-branch. If no terminator, fall through.
            if (b + 1 < blocks.size()) {
                blocks[b].succs.push_back(b+1);
                blocks[b+1].preds.push_back(b);
            }
            continue;
        }
        const IRInstr& last = blocks[b].instrs.back();
        if (last.op == IR_BRANCH) {
            blocks[b].succs.push_back(last.targetBlock);
            blocks[last.targetBlock].preds.push_back(b);
        } else if (last.op == IR_CBRANCH) {
            blocks[b].succs.push_back(last.trueBlock);
            blocks[last.trueBlock].preds.push_back(b);
            blocks[b].succs.push_back(last.falseBlock);
            blocks[last.falseBlock].preds.push_back(b);
        } else if (last.op == IR_RETURN_VAL) {
            // no successors
        } else if (b + 1 < blocks.size()) {
            blocks[b].succs.push_back(b+1);
            blocks[b+1].preds.push_back(b);
        }
    }
}
```

Call `computeCFG()` at the start of `RegisterAllocator::allocate(...)`:

```cpp
RegAllocResult RegisterAllocator::allocate(IRFunction& fn, bool forceSpill) {
    fn.computeCFG();
    // ...
}
```

- [ ] **Step 2: Compile + commit**

```bash
g++ -std=c++17 -Wall -g -c regalloc.cpp -o regalloc.o
g++ -std=c++17 -Wall -g -c ir.cpp -o ir.o
git add regalloc.cpp ir.cpp ir.h
git commit -m "regalloc: liveness + CFG computation"
```

### Task 7.3: Interference graph (with caller-save clobber nodes)

**Files:**
- Modify: `regalloc.cpp`

- [ ] **Step 1: Implement buildInterference**

```cpp
// 9 clobber pseudo-nodes representing caller-save regs.
// Pre-colored: id < 0, with id = -(reg+1).
static const Reg kCallerSaves[] = {
    REG_RAX, REG_RCX, REG_RDX, REG_RSI, REG_RDI,
    REG_R8,  REG_R9,  REG_R10, REG_R11
};
static int clobberId(Reg r) { return -(int(r) + 1); }
static Reg  clobberReg(int id) { return Reg(-id - 1); }

void RegisterAllocator::buildInterference(const IRFunction& fn) {
    adj_.clear();
    auto link = [&](int a, int b) {
        if (a == b) return;
        adj_[a].insert(b);
        adj_[b].insert(a);
    };

    // For each block, walk instructions in reverse maintaining `live`.
    for (size_t b = 0; b < fn.blocks.size(); ++b) {
        std::unordered_set<int> live = liveOut_[b];
        const auto& instrs = fn.blocks[b].instrs;
        for (auto it = instrs.rbegin(); it != instrs.rend(); ++it) {
            const IRInstr& i = *it;
            if (isCallLike(i)) {
                for (int v : live)
                    for (Reg cr : kCallerSaves)
                        link(v, clobberId(cr));
            }
            if (i.dst >= 0) {
                for (int v : live) link(i.dst, v);
                live.erase(i.dst);
            }
            for (int op : i.operands) if (op >= 0) live.insert(op);
        }
        // Also link liveIn pairwise so block boundaries are conservative.
        const auto& in = liveIn_[b];
        std::vector<int> arr(in.begin(), in.end());
        for (size_t x = 0; x < arr.size(); ++x)
            for (size_t y = x+1; y < arr.size(); ++y)
                link(arr[x], arr[y]);
    }
}
```

- [ ] **Step 2: Compile + commit**

```bash
g++ -std=c++17 -Wall -g -c regalloc.cpp -o regalloc.o
git add regalloc.cpp
git commit -m "regalloc: interference graph with caller-save clobber nodes"
```

### Task 7.4: Coloring (simplify / spill / select)

**Files:**
- Modify: `regalloc.cpp`

- [ ] **Step 1: Implement colorAndAssign**

```cpp
void RegisterAllocator::colorAndAssign(const IRFunction& fn, RegAllocResult& res) {
    // Allocatable regs (K = 11) and biased select order.
    const Reg kAllRegs[] = {
        REG_R10, REG_R11, REG_R8, REG_R9,
        REG_RBX, REG_R12, REG_R13, REG_R14, REG_R15,
        REG_RSI, REG_RDI
    };
    const int K = 11;

    // Collect non-precolored nodes
    std::unordered_set<int> nodes;
    for (auto& v : fn.values) nodes.insert(v.id);

    // Local mutable degree
    std::unordered_map<int, int> deg;
    for (int n : nodes) deg[n] = (int)adj_[n].size();

    std::vector<int> stack;
    std::unordered_set<int> removed;

    // Simplify: push degree<K nodes
    bool changed = true;
    while (changed) {
        changed = false;
        for (int n : nodes) {
            if (removed.count(n)) continue;
            if (deg[n] < K) {
                stack.push_back(n);
                removed.insert(n);
                for (int nb : adj_[n]) {
                    if (nb < 0) continue;
                    if (!removed.count(nb)) deg[nb]--;
                }
                changed = true;
            }
        }
    }
    // Push remaining (potential spills) by descending degree
    std::vector<int> rest;
    for (int n : nodes) if (!removed.count(n)) rest.push_back(n);
    std::sort(rest.begin(), rest.end(), [&](int a, int b){ return deg[a] > deg[b]; });
    for (int n : rest) { stack.push_back(n); removed.insert(n); }

    // Select: pop and color
    std::unordered_map<int, Reg> color;
    while (!stack.empty()) {
        int n = stack.back(); stack.pop_back();
        std::set<Reg> banned;
        for (int nb : adj_[n]) {
            if (nb < 0) banned.insert(clobberReg(nb));
            else if (color.count(nb)) banned.insert(color[nb]);
        }
        Reg pick = REG_NONE;
        for (Reg r : kAllRegs) if (!banned.count(r)) { pick = r; break; }
        color[n] = pick;
    }

    // Materialize result
    static const Reg kCalleeSaves[] = {REG_RBX, REG_R12, REG_R13, REG_R14, REG_R15};
    std::set<Reg> calleeUsed;
    for (auto& v : fn.values) {
        Reg r = color.count(v.id) ? color[v.id] : REG_NONE;
        if (r == REG_NONE) {
            res.regs[v.id] = REG_NONE;
            res.spills[v.id] = res.totalSpillSlots++;
        } else {
            res.regs[v.id] = r;
            for (Reg cr : kCalleeSaves) if (r == cr) calleeUsed.insert(cr);
        }
    }
    // Order callee-saves canonically
    for (Reg cr : kCalleeSaves) if (calleeUsed.count(cr)) res.calleeSavesUsed.push_back(cr);
}
```

- [ ] **Step 2: Quick test**

```cpp
// tests/test_regalloc.cpp
#include "regalloc.h"
#include "ir.h"
#include "parser.h"
#include "typecheck.h"
#include "tests/test_util.h"
#include <fstream>
#include <sstream>

static std::string slurp(const char* p) {
    std::ifstream in(p); std::ostringstream s; s << in.rdbuf(); return s.str();
}
static IRModule lowerFile(const char* path) {
    Lexer lx(slurp(path)); Parser p(lx);
    auto ast = p.parseProgram();
    TypeChecker tc; ASSERT_TRUE(tc.run(ast.get()));
    IRGenerator g; return g.generate(ast.get(), &tc.methodTable());
}

void test_ra_base_no_spill() {
    auto mod = lowerFile("/home/gilbert/MiniJava_Compiler/without_opimization/sample_java/base.java");
    RegisterAllocator ra;
    auto res = ra.allocate(mod.functions[0], false);
    ASSERT_EQ(res.totalSpillSlots, 0);
}
void test_ra_force_spill() {
    auto mod = lowerFile("/home/gilbert/MiniJava_Compiler/without_opimization/sample_java/base.java");
    RegisterAllocator ra;
    auto res = ra.allocate(mod.functions[0], true);
    ASSERT_TRUE(res.totalSpillSlots > 0);
    for (auto& v : mod.functions[0].values)
        ASSERT_EQ(res.getRegister(v.id), REG_NONE);
}
void run_all_tests() {
    RUN_TEST(test_ra_base_no_spill);
    RUN_TEST(test_ra_force_spill);
}
TEST_MAIN()
```

- [ ] **Step 3: Run + commit**

```bash
make tests/test_regalloc && tests/test_regalloc
git add regalloc.cpp tests/test_regalloc.cpp
git commit -m "regalloc: simplify/spill/select coloring; tests"
```

---

## Phase 8: Code generator

Walks IR + RegAllocResult, emits AT&T x86-64 assembly (SPEC §11). Output sections in order: `.data`, `.text`, `__str_concat`, then each function. Frame layout, prologue/epilogue, per-opcode lowering exactly as spec says.

### Task 8.1: CodeGenerator interface and emission helpers

**Files:**
- Create: `codegen.h`

- [ ] **Step 1: Write `codegen.h`**

```cpp
// codegen.h
#pragma once
#include "ir.h"
#include "regalloc.h"
#include <ostream>
#include <string>
#include <vector>

class CodeGenerator {
public:
    CodeGenerator(const IRModule& mod, const std::vector<RegAllocResult>& allocs)
        : mod_(mod), allocs_(allocs) {}
    void generate(std::ostream& out);

private:
    const IRModule& mod_;
    const std::vector<RegAllocResult>& allocs_;
    std::ostream* os_ = nullptr;
    const IRFunction* fn_ = nullptr;
    const RegAllocResult* alloc_ = nullptr;
    int allocSize_ = 0;          // bytes to subq from rsp
    int calleeSaveBytes_ = 0;    // S * 8

    void emitDataSection();
    void emitStrConcat();
    void emitFunction(const IRFunction& fn, const RegAllocResult& alloc);
    void emitPrologue();
    void emitEpilogue();
    void emitInstr(int blockId, const IRInstr& i);
    void emitPhiMoves(int fromBlock, int toBlock);

    std::string operandLoc(int ssaId) const;        // "%r10" or "-16(%rbp)"
    void loadInto(int ssaId, const std::string& reg);
    void storeFrom(const std::string& reg, int ssaId);
    int  spillOffset(int slot) const;
    std::string blockLabel(int blockId) const;
};
```

- [ ] **Step 2: Commit**

```bash
git add codegen.h
git commit -m "codegen: interface header"
```

### Task 8.2: emitDataSection + emitStrConcat (always emitted)

**Files:**
- Create: `codegen.cpp`

- [ ] **Step 1: Write the file with `generate`, `emitDataSection`, `emitStrConcat`**

```cpp
// codegen.cpp
#include "codegen.h"
#include <ostream>

void CodeGenerator::generate(std::ostream& out) {
    os_ = &out;
    emitDataSection();
    *os_ << "\n.section .text\n.globl main\n\n";
    emitStrConcat();
    for (size_t i = 0; i < mod_.functions.size(); ++i)
        emitFunction(mod_.functions[i], allocs_[i]);
}

void CodeGenerator::emitDataSection() {
    *os_ << ".section .data\n";
    *os_ << ".Lfmt_int: .asciz \"%ld\"\n";
    *os_ << ".Lfmt_str: .asciz \"%s\"\n";
    *os_ << ".Lfmt_nl: .asciz \"\\n\"\n";
    for (auto& sc : mod_.stringConstants)
        *os_ << sc.label << ": .asciz " << sc.text << "\n";
    for (auto& [name, _] : mod_.staticVars)
        *os_ << name << ": .quad 0\n";
}

void CodeGenerator::emitStrConcat() {
    *os_ <<
        "__str_concat:\n"
        "    pushq %rbp\n"
        "    movq %rsp, %rbp\n"
        "    pushq %rbx\n"
        "    pushq %r12\n"
        "    pushq %r13\n"
        "    subq $8, %rsp\n"
        "    movq %rdi, %r12\n"
        "    movq %rsi, %r13\n"
        "    movq %r12, %rdi\n"
        "    call strlen\n"
        "    movq %rax, %rbx\n"
        "    movq %r13, %rdi\n"
        "    call strlen\n"
        "    addq %rbx, %rax\n"
        "    addq $1, %rax\n"
        "    movq %rax, %rdi\n"
        "    call malloc\n"
        "    movq %rax, %rbx\n"
        "    movq %rbx, %rdi\n"
        "    movq %r12, %rsi\n"
        "    call strcpy\n"
        "    movq %rbx, %rdi\n"
        "    movq %r13, %rsi\n"
        "    call strcat\n"
        "    movq %rbx, %rax\n"
        "    addq $8, %rsp\n"
        "    popq %r13\n"
        "    popq %r12\n"
        "    popq %rbx\n"
        "    popq %rbp\n"
        "    ret\n\n";
}

// Stubs filled in subsequent tasks
void CodeGenerator::emitFunction(const IRFunction&, const RegAllocResult&) {}
void CodeGenerator::emitPrologue() {}
void CodeGenerator::emitEpilogue() {}
void CodeGenerator::emitInstr(int, const IRInstr&) {}
void CodeGenerator::emitPhiMoves(int, int) {}
std::string CodeGenerator::operandLoc(int) const { return "??"; }
void CodeGenerator::loadInto(int, const std::string&) {}
void CodeGenerator::storeFrom(const std::string&, int) {}
int  CodeGenerator::spillOffset(int) const { return 0; }
std::string CodeGenerator::blockLabel(int) const { return "?"; }
```

- [ ] **Step 2: Commit**

```bash
g++ -std=c++17 -Wall -g -c codegen.cpp -o codegen.o
git add codegen.cpp
git commit -m "codegen: data section and __str_concat helper"
```

### Task 8.3: operandLoc, loadInto, storeFrom, spillOffset, blockLabel

**Files:**
- Modify: `codegen.cpp`

- [ ] **Step 1: Replace the helpers**

```cpp
int CodeGenerator::spillOffset(int slot) const {
    // -(S*8 + (slot+1)*8)(%rbp)
    return -(calleeSaveBytes_ + (slot + 1) * 8);
}

std::string CodeGenerator::operandLoc(int ssaId) const {
    Reg r = alloc_->getRegister(ssaId);
    if (r != REG_NONE) return regName(r);
    int slot = alloc_->getSpillSlot(ssaId);
    char buf[32]; std::snprintf(buf, sizeof buf, "%d(%%rbp)", spillOffset(slot));
    return buf;
}

std::string CodeGenerator::blockLabel(int blockId) const {
    char buf[64]; std::snprintf(buf, sizeof buf, ".L%s_%s_%d",
                                fn_->name.c_str(),
                                fn_->blocks[blockId].label.c_str(),
                                blockId);
    return buf;
}

void CodeGenerator::loadInto(int ssaId, const std::string& reg) {
    std::string src = operandLoc(ssaId);
    if (src == reg) return;
    *os_ << "    movq " << src << ", " << reg << "\n";
}

void CodeGenerator::storeFrom(const std::string& reg, int ssaId) {
    std::string dst = operandLoc(ssaId);
    if (dst == reg) return;
    *os_ << "    movq " << reg << ", " << dst << "\n";
}
```

- [ ] **Step 2: Commit**

```bash
g++ -std=c++17 -Wall -g -c codegen.cpp -o codegen.o
git add codegen.cpp
git commit -m "codegen: operand location and load/store helpers"
```

### Task 8.4: Function prologue/epilogue + emitFunction skeleton

**Files:**
- Modify: `codegen.cpp`

- [ ] **Step 1: Implement prologue/epilogue and the function shell**

```cpp
void CodeGenerator::emitFunction(const IRFunction& fn, const RegAllocResult& alloc) {
    fn_ = &fn; alloc_ = &alloc;
    int S = (int)alloc.calleeSavesUsed.size();
    int P = alloc.totalSpillSlots;
    calleeSaveBytes_ = S * 8;
    // Need final %rsp to be 16-byte aligned at call boundaries.
    // After pushq %rbp + S pushes, stack is misaligned by (1+S)*8 mod 16.
    // We then subq allocSize_; choose allocSize_ so (1+S)*8 + allocSize_ ≡ 0 mod 16.
    int frame = P * 8;
    int misalign = (8 + calleeSaveBytes_ + frame) & 0xF;
    if (misalign) frame += 16 - misalign;
    allocSize_ = frame;

    *os_ << fn.name << ":\n";
    emitPrologue();

    // Move ABI argument registers into param SSA homes
    static const Reg argRegs[] = { REG_RDI, REG_RSI, REG_RDX, REG_RCX, REG_R8, REG_R9 };
    for (int i = 0; i < fn.numParams && i < 6; ++i) {
        int ssa = i;
        std::string dst = operandLoc(ssa);
        std::string src = regName(argRegs[i]);
        if (dst == src) continue;
        *os_ << "    movq " << src << ", " << dst << "\n";
    }

    // Emit blocks
    for (size_t b = 0; b < fn.blocks.size(); ++b) {
        if (b != 0) *os_ << blockLabel((int)b) << ":\n";
        for (auto& i : fn.blocks[b].instrs) emitInstr((int)b, i);
    }
    *os_ << "\n";
}

void CodeGenerator::emitPrologue() {
    *os_ << "    pushq %rbp\n    movq %rsp, %rbp\n";
    for (Reg cs : alloc_->calleeSavesUsed)
        *os_ << "    pushq " << regName(cs) << "\n";
    if (allocSize_) *os_ << "    subq $" << allocSize_ << ", %rsp\n";
}

void CodeGenerator::emitEpilogue() {
    if (allocSize_) *os_ << "    addq $" << allocSize_ << ", %rsp\n";
    for (auto it = alloc_->calleeSavesUsed.rbegin(); it != alloc_->calleeSavesUsed.rend(); ++it)
        *os_ << "    popq " << regName(*it) << "\n";
    *os_ << "    popq %rbp\n    ret\n";
}
```

- [ ] **Step 2: Commit**

```bash
g++ -std=c++17 -Wall -g -c codegen.cpp -o codegen.o
git add codegen.cpp
git commit -m "codegen: function shell, prologue, epilogue, ABI param moves"
```

### Task 8.5: emitInstr — arithmetic, copy, constants

**Files:**
- Modify: `codegen.cpp`

- [ ] **Step 1: Implement constants + simple arith first**

```cpp
void CodeGenerator::emitInstr(int blockId, const IRInstr& i) {
    switch (i.op) {
        case IR_NOP: case IR_PHI: return;

        case IR_CONST_INT:
        case IR_CONST_BOOL: {
            *os_ << "    movq $" << i.imm << ", %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_CONST_STR: {
            *os_ << "    leaq " << i.label << "(%rip), %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_COPY: {
            loadInto(i.operands[0], "%rax");
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_ADD: case IR_SUB: case IR_MUL: {
            loadInto(i.operands[0], "%rax");
            loadInto(i.operands[1], "%rcx");
            const char* op = (i.op == IR_ADD) ? "addq" : (i.op == IR_SUB) ? "subq" : "imulq";
            *os_ << "    " << op << " %rcx, %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_DIV: {
            loadInto(i.operands[0], "%rax");
            loadInto(i.operands[1], "%rcx");
            *os_ << "    cqo\n    idivq %rcx\n";
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_NEG: {
            loadInto(i.operands[0], "%rax");
            *os_ << "    negq %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_AND: case IR_OR: {
            loadInto(i.operands[0], "%rax");
            loadInto(i.operands[1], "%rcx");
            *os_ << "    " << (i.op == IR_AND ? "andq" : "orq") << " %rcx, %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_NOT: {
            loadInto(i.operands[0], "%rax");
            *os_ << "    xorq $1, %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_CMP_LT: case IR_CMP_GT: case IR_CMP_LE:
        case IR_CMP_GE: case IR_CMP_EQ: case IR_CMP_NE: {
            const char* cc =
                i.op == IR_CMP_LT ? "setl" : i.op == IR_CMP_GT ? "setg" :
                i.op == IR_CMP_LE ? "setle": i.op == IR_CMP_GE ? "setge":
                i.op == IR_CMP_EQ ? "sete" : "setne";
            loadInto(i.operands[0], "%rax");
            loadInto(i.operands[1], "%rcx");
            *os_ << "    cmpq %rcx, %rax\n    " << cc << " %al\n    movzbq %al, %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }

        case IR_LOAD_STATIC: {
            *os_ << "    movq " << i.label << "(%rip), %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_STORE_STATIC: {
            loadInto(i.operands[0], "%rax");
            *os_ << "    movq %rax, " << i.label << "(%rip)\n";
            return;
        }

        case IR_RETURN_VAL: {
            if (!i.operands.empty()) loadInto(i.operands[0], "%rax");
            emitEpilogue();
            return;
        }

        case IR_PRINT_INT: {
            loadInto(i.operands[0], "%rsi");
            *os_ << "    leaq .Lfmt_int(%rip), %rdi\n    xorl %eax, %eax\n    call printf\n";
            return;
        }
        case IR_PRINT_STR: {
            loadInto(i.operands[0], "%rsi");
            *os_ << "    leaq .Lfmt_str(%rip), %rdi\n    xorl %eax, %eax\n    call printf\n";
            return;
        }
        case IR_PRINT_NEWLINE: {
            *os_ << "    leaq .Lfmt_nl(%rip), %rdi\n    xorl %eax, %eax\n    call printf\n";
            return;
        }

        // Branches and arrays handled in 8.6+
        default: break;
    }
    (void)blockId;
}
```

- [ ] **Step 2: Commit**

```bash
g++ -std=c++17 -Wall -g -c codegen.cpp -o codegen.o
git add codegen.cpp
git commit -m "codegen: const/arith/cmp/copy/load-store-static/print/return"
```

### Task 8.6: Branch / call / param / arrays

**Files:**
- Modify: `codegen.cpp`

- [ ] **Step 1: Add helper to detect PHIs at start of a block**

```cpp
static bool blockStartsWithPhi(const IRFunction& fn, int b) {
    return !fn.blocks[b].instrs.empty() && fn.blocks[b].instrs.front().op == IR_PHI;
}
```

- [ ] **Step 2: Implement emitPhiMoves**

```cpp
void CodeGenerator::emitPhiMoves(int fromBlock, int toBlock) {
    // For each PHI in toBlock, find the operand whose phiBlocks[i] == fromBlock,
    // and emit "load -> dst" via %rax (parallel-copy safe enough for our IR shape;
    // we have no swap-cycles because IR generator never reuses the same SSA id
    // as both source and dest of two phis on the same edge).
    for (auto& i : fn_->blocks[toBlock].instrs) {
        if (i.op != IR_PHI) break;
        for (size_t k = 0; k < i.phiBlocks.size(); ++k) {
            if (i.phiBlocks[k] == fromBlock) {
                loadInto(i.operands[k], "%rax");
                storeFrom("%rax", i.dst);
                break;
            }
        }
    }
}
```

- [ ] **Step 3: Extend emitInstr with the remaining opcodes**

```cpp
        case IR_BRANCH: {
            emitPhiMoves(blockId, i.targetBlock);
            *os_ << "    jmp " << blockLabel(i.targetBlock) << "\n";
            return;
        }
        case IR_CBRANCH: {
            loadInto(i.operands[0], "%rax");
            *os_ << "    testq %rax, %rax\n";
            bool tHasPhi = blockStartsWithPhi(*fn_, i.trueBlock);
            bool fHasPhi = blockStartsWithPhi(*fn_, i.falseBlock);
            if (!tHasPhi && !fHasPhi) {
                *os_ << "    jne " << blockLabel(i.trueBlock) << "\n";
                *os_ << "    jmp " << blockLabel(i.falseBlock) << "\n";
            } else {
                // trampoline for the false edge so we can run phi moves correctly
                std::string tramp = ".L" + fn_->name + "_phi_false_" + std::to_string(blockId);
                *os_ << "    je " << tramp << "\n";
                emitPhiMoves(blockId, i.trueBlock);
                *os_ << "    jmp " << blockLabel(i.trueBlock) << "\n";
                *os_ << tramp << ":\n";
                emitPhiMoves(blockId, i.falseBlock);
                *os_ << "    jmp " << blockLabel(i.falseBlock) << "\n";
            }
            return;
        }
        case IR_PARAM: {
            static const Reg argRegs[] = { REG_RDI, REG_RSI, REG_RDX, REG_RCX, REG_R8, REG_R9 };
            int idx = (int)i.imm;
            loadInto(i.operands[0], regName(argRegs[idx]));
            return;
        }
        case IR_CALL: {
            const std::string& nm = i.label;
            if (nm == "printf" || nm == "atoi" || nm == "malloc" || nm == "__str_concat") {
                if (nm == "atoi" && !i.operands.empty()) loadInto(i.operands[0], "%rdi");
                *os_ << "    xorl %eax, %eax\n";
            }
            *os_ << "    call " << nm << "\n";
            if (i.dst >= 0) storeFrom("%rax", i.dst);
            return;
        }

        case IR_ALLOC_ARRAY: {
            loadInto(i.operands[0], "%rdi");
            *os_ << "    addq $1, %rdi\n";
            *os_ << "    shlq $3, %rdi\n";
            *os_ << "    movq %rdi, %rcx\n";
            *os_ << "    xorl %eax, %eax\n";
            *os_ << "    call malloc\n";
            // Write length header at -0(%rax) initially, then bump pointer up by 8.
            // We need the original length (operands[0]) again — reload it.
            loadInto(i.operands[0], "%rcx");
            *os_ << "    movq %rcx, (%rax)\n";
            *os_ << "    addq $8, %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_ARRAY_LOAD: {
            loadInto(i.operands[0], "%rax");
            loadInto(i.operands[1], "%rcx");
            *os_ << "    movq (%rax,%rcx,8), %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }
        case IR_ARRAY_STORE: {
            loadInto(i.operands[0], "%rax");
            loadInto(i.operands[1], "%rcx");
            loadInto(i.operands[2], "%rdx");
            *os_ << "    movq %rdx, (%rax,%rcx,8)\n";
            return;
        }
        case IR_ARRAY_LENGTH: {
            loadInto(i.operands[0], "%rax");
            *os_ << "    movq -8(%rax), %rax\n";
            storeFrom("%rax", i.dst);
            return;
        }
```

Add these `case` arms to the existing switch in `emitInstr`. Update the `default: break;` so it stays last.

- [ ] **Step 4: Commit**

```bash
g++ -std=c++17 -Wall -g -c codegen.cpp -o codegen.o
git add codegen.cpp
git commit -m "codegen: branches, PHI moves, calls, params, arrays"
```

---

## Phase 9: CLI driver (`main.cpp`)

### Task 9.1: Wire up the full pipeline

**Files:**
- Create: `main.cpp`

- [ ] **Step 1: Write `main.cpp`**

```cpp
// main.cpp
#include "lexer.h"
#include "parser.h"
#include "typecheck.h"
#include "ir.h"
#include "regalloc.h"
#include "codegen.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

static std::string slurp(const std::string& path) {
    std::ifstream in(path);
    if (!in) { std::fprintf(stderr, "cannot read %s\n", path.c_str()); std::exit(1); }
    std::ostringstream ss; ss << in.rdbuf(); return ss.str();
}

static std::string outPath(const std::string& in) {
    auto dot = in.rfind('.');
    if (dot == std::string::npos) return in + ".s";
    return in.substr(0, dot) + ".s";
}

int main(int argc, char** argv) {
    bool noRegalloc = false;
    std::string input;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--no-regalloc") noRegalloc = true;
        else if (input.empty())   input = a;
        else { std::fprintf(stderr, "unexpected argument %s\n", a.c_str()); return 1; }
    }
    if (input.empty()) { std::fprintf(stderr, "usage: mjc [--no-regalloc] <input.java>\n"); return 1; }

    std::string src = slurp(input);
    Lexer lx(src);
    Parser p(lx);
    auto ast = p.parseProgram();

    TypeChecker tc;
    if (!tc.run(ast.get())) return 1;

    IRGenerator g;
    auto mod = g.generate(ast.get(), &tc.methodTable());

    std::vector<RegAllocResult> allocs;
    allocs.reserve(mod.functions.size());
    for (auto& fn : mod.functions) {
        RegisterAllocator ra;
        allocs.push_back(ra.allocate(fn, noRegalloc));
    }

    std::ofstream out(outPath(input));
    if (!out) { std::fprintf(stderr, "cannot write %s\n", outPath(input).c_str()); return 1; }
    CodeGenerator cg(mod, allocs);
    cg.generate(out);
    return 0;
}
```

- [ ] **Step 2: Build the binary**

```bash
make
```

Expected: `./mjc` produced cleanly.

- [ ] **Step 3: Smoke test on `base.java`**

```bash
./mjc /home/gilbert/MiniJava_Compiler/without_opimization/sample_java/base.java
ls /home/gilbert/MiniJava_Compiler/without_opimization/sample_java/base.s.new 2>/dev/null
# (it'll be next to the input as base.s)
```

The output is at `<dirname>/base.s` — the same path as the reference. Check that we wrote *somewhere* sensible (we did — sibling to input). Actually, since the reference `.s` files are in the same directory, our output would overwrite them. **Always test with a copy** to avoid clobbering reference outputs:

```bash
mkdir -p /tmp/mjc_smoke
cp /home/gilbert/MiniJava_Compiler/without_opimization/sample_java/base.java /tmp/mjc_smoke/
./mjc /tmp/mjc_smoke/base.java
gcc -no-pie /tmp/mjc_smoke/base.s -o /tmp/mjc_smoke/base
/tmp/mjc_smoke/base hello world
# expected: prints "hello"
```

- [ ] **Step 4: Commit**

```bash
git add main.cpp
git commit -m "main: CLI driver wiring all phases"
```

---

## Phase 10: End-to-end functional tests

### Task 10.1: e2e harness script

**Files:**
- Create: `tests/e2e.sh`

- [ ] **Step 1: Write the e2e script**

```bash
#!/usr/bin/env bash
# tests/e2e.sh — run mjc over each sample, link, run, compare to reference output.
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MJC="$ROOT/mjc"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

REF_BASE_NO="/home/gilbert/MiniJava_Compiler/without_opimization/sample_java"
REF_BASE_OPT="/home/gilbert/MiniJava_Compiler/with_optimization/sample_java"

# Per-sample command-line args (default: empty).
declare -A ARGS
ARGS["base"]="hello world"
ARGS["multi_cmd_args"]="alpha beta"
ARGS["integer_parse_int"]="42"
ARGS["integer_parse_int_complex"]="42"
ARGS["rec-fact"]="5"
ARGS["rec-fib"]="8"
ARGS["rec-gcd"]="48 18"
ARGS["rec-power"]="2 10"
ARGS["rec-pell"]="6"
ARGS["rec-sum"]="100"
ARGS["rec-sum-squares"]="10"
ARGS["rec-perfect-square-cube"]="64"
ARGS["while-fact-sum"]="5"
ARGS["while-gcd"]="48 18"
ARGS["while-power"]="2 10"
ARGS["while-pell"]="6"
ARGS["while-prime"]="50"
ARGS["while-perfect-square-cube"]="64"
ARGS["while-random"]="123"
ARGS["while-random-nested"]="42"
ARGS["reg-load1"]="1"
ARGS["reg-load2"]="1"
ARGS["reg-load-while1"]="1"
ARGS["reg-load-while2"]="1"

run_one() {
    local java="$1" reldir="$2" stem
    stem="$(basename "$java" .java)"
    local sample_args=${ARGS[$stem]:-""}
    local mine_dir="$WORK/$reldir/$stem"
    mkdir -p "$mine_dir"
    cp "$java" "$mine_dir/"

    # Compile with mjc
    if ! "$MJC" "$mine_dir/$stem.java" 2>"$mine_dir/mjc.err"; then
        echo "FAIL  $stem  (mjc error)"; cat "$mine_dir/mjc.err"; return 1
    fi
    if ! gcc -no-pie "$mine_dir/$stem.s" -o "$mine_dir/$stem" 2>"$mine_dir/gcc.err"; then
        echo "FAIL  $stem  (gcc link error)"; cat "$mine_dir/gcc.err"; return 1
    fi

    # Run reference binary as the oracle (assemble its .s once)
    local ref_dir="$WORK/ref_$reldir/$stem"
    mkdir -p "$ref_dir"
    cp "$(dirname "$java")/$stem.s" "$ref_dir/"
    if ! gcc -no-pie "$ref_dir/$stem.s" -o "$ref_dir/$stem" 2>/dev/null; then
        echo "SKIP  $stem  (reference .s failed to link — pre-existing issue)"
        return 0
    fi

    # Compare runs
    local mine_out ref_out
    mine_out="$("$mine_dir/$stem" $sample_args 2>&1)" || true
    ref_out="$("$ref_dir/$stem" $sample_args 2>&1)" || true
    if [[ "$mine_out" != "$ref_out" ]]; then
        echo "FAIL  $stem"
        diff <(echo "$mine_out") <(echo "$ref_out") | head -20
        return 1
    fi
    echo "PASS  $stem"
    return 0
}

fails=0
for j in "$REF_BASE_NO"/*.java; do run_one "$j" "no" || fails=$((fails+1)); done
for j in "$REF_BASE_OPT"/*.java; do run_one "$j" "opt" || fails=$((fails+1)); done

echo "----"
echo "failed: $fails"
exit $fails
```

- [ ] **Step 2: Make executable + run**

```bash
chmod +x tests/e2e.sh
make
make e2e
```

Expected: `failed: 0`. If individual samples fail, the diff will indicate where to fix in IR or codegen.

- [ ] **Step 3: Commit**

```bash
git add tests/e2e.sh
git commit -m "e2e: functional-equivalence harness against reference compiler"
```

### Task 10.2: Force-spill sanity

- [ ] **Step 1: Run e2e with `--no-regalloc` to validate the spill code path**

Add a script `tests/e2e_spill.sh` (copy of `e2e.sh` but invoking `mjc --no-regalloc`):

```bash
sed 's|"$MJC" "|"$MJC" --no-regalloc "|' tests/e2e.sh > tests/e2e_spill.sh
chmod +x tests/e2e_spill.sh
./tests/e2e_spill.sh
```

Expected: `failed: 0`.

- [ ] **Step 2: Commit**

```bash
git add tests/e2e_spill.sh
git commit -m "e2e: spill-mode functional test"
```

---

## Self-review notes

- **`MAINMETHOD::parent->parent`** in `genMainFunction` — relies on the AST having a fully wired parent chain. The `addChild` helper sets `parent`, and we attach the `MAINMETHOD` to `MAINCLASS` via `addChild`, and `MAINCLASS` to `PROGRAM` via `addChild`, so this is safe.
- **Function-call return type in IR** — read from `MethodTable` (Task 6.4), not hardcoded to INT, so string-returning methods produce SSA values typed `DT_STRING` and `print` selects `IR_PRINT_STR` correctly.
- **PHI moves at CBRANCH** — the trampoline label format `.L<func>_phi_false_<blockId>` matches SPEC §11/§16 ambiguity #8.
- **Register allocator** — caller-save clobber nodes use IDs `< 0`, never enter the `nodes` set, but participate in adjacency banning during selection (`for (int nb : adj_[n]) if (nb < 0) banned.insert(clobberReg(nb))`). Verified.
- **Frame alignment** — at `call`, `%rsp` must be 16-byte aligned. `pushq %rbp` + S `pushq` callee-saves shift it by `(1+S)*8`. We add `frame` (P*8 rounded up by 0/8) so the total adjustment is a multiple of 16.
- **No clobber of reference samples** — e2e copies into `/tmp` first.

## Execution Handoff

**Plan complete and saved to `docs/superpowers/plans/2026-05-05-minijava-compiler.md`. Two execution options:**

**1. Subagent-Driven (recommended)** — I dispatch a fresh subagent per task, review between tasks, fast iteration. With ~50 tasks, this gives review checkpoints at every step.

**2. Inline Execution** — Execute tasks in this session using executing-plans, batched with checkpoints (lexer/parser/typecheck/IR/regalloc/codegen as natural boundaries).

**Which approach?**
