// tests/test_lexer.cpp
#include "lexer.h"
#include "test_util.h"

DECLARE_TESTS();

static void test_whitespace_and_comments() {
    Lexer l("   \t  // line comment\n  /* block */  \n  x");
    Token t = l.nextToken();
    ASSERT_EQ(t.kind, TOK_IDENT);
    ASSERT_EQ(t.text, "x");
}

static void test_line_counter() {
    Lexer l("a\nb\n// comment\nc");
    Token a = l.nextToken();
    ASSERT_EQ(a.line, 1);
    Token b = l.nextToken();
    ASSERT_EQ(b.line, 2);
    Token c = l.nextToken();
    ASSERT_EQ(c.line, 4);
}

static void test_keywords_and_identifiers() {
    Lexer l("class boolean int String void public static private main return if while new length else true false _myVar42");
    auto tokens = [&]() {
        std::vector<Token> out;
        for (;;) {
            Token t = l.nextToken();
            if (t.kind == TOK_EOF) break;
            out.push_back(t);
        }
        return out;
    }();
    ASSERT_EQ(tokens.size(), 18u);
    ASSERT_EQ(tokens[0].kind, KW_CLASS);
    ASSERT_EQ(tokens[1].kind, KW_BOOLEAN);
    ASSERT_EQ(tokens[2].kind, KW_INT);
    ASSERT_EQ(tokens[3].kind, KW_STRING);
    ASSERT_EQ(tokens[4].kind, KW_VOID);
    ASSERT_EQ(tokens[5].kind, KW_PUBLIC);
    ASSERT_EQ(tokens[6].kind, KW_STATIC);
    ASSERT_EQ(tokens[7].kind, KW_PRIVATE);
    ASSERT_EQ(tokens[8].kind, KW_MAIN);
    ASSERT_EQ(tokens[9].kind, KW_RETURN);
    ASSERT_EQ(tokens[10].kind, KW_IF);
    ASSERT_EQ(tokens[11].kind, KW_WHILE);
    ASSERT_EQ(tokens[12].kind, KW_NEW);
    ASSERT_EQ(tokens[13].kind, KW_LENGTH);
    ASSERT_EQ(tokens[14].kind, KW_ELSE);
    ASSERT_EQ(tokens[15].kind, KW_TRUE);
    ASSERT_EQ(tokens[16].kind, KW_FALSE);
    ASSERT_EQ(tokens[17].kind, TOK_IDENT);
    ASSERT_EQ(tokens[17].text, "_myVar42");
}

static void test_integer_literals() {
    Lexer l("0 42 1000");
    Token t = l.nextToken();
    ASSERT_EQ(t.kind, TOK_INT_LIT);
    ASSERT_EQ(t.int_value, 0L);
    t = l.nextToken();
    ASSERT_EQ(t.kind, TOK_INT_LIT);
    ASSERT_EQ(t.int_value, 42L);
    t = l.nextToken();
    ASSERT_EQ(t.kind, TOK_INT_LIT);
    ASSERT_EQ(t.int_value, 1000L);
    ASSERT_EQ(l.nextToken().kind, TOK_EOF);
}

static void test_string_literals() {
    Lexer l("\"hello\" \"bye\"");
    Token t = l.nextToken();
    ASSERT_EQ(t.kind, TOK_STR_LIT);
    ASSERT_EQ(t.text, "\"hello\"");
    t = l.nextToken();
    ASSERT_EQ(t.kind, TOK_STR_LIT);
    ASSERT_EQ(t.text, "\"bye\"");
}

static void test_operators() {
    Lexer l("&& || == != <= >= < > + - * / ! =");
    auto check = [&](TokenKind expected, const std::string& expectedText) {
        Token t = l.nextToken();
        ASSERT_EQ(t.kind, expected);
        ASSERT_EQ(t.text, expectedText);
    };
    check(OP_AND, "&&");
    check(OP_OR, "||");
    check(OP_EQ, "==");
    check(OP_NE, "!=");
    check(OP_LE, "<=");
    check(OP_GE, ">=");
    check(OP_LT, "<");
    check(OP_GT, ">");
    check(OP_PLUS, "+");
    check(OP_MINUS, "-");
    check(OP_STAR, "*");
    check(OP_SLASH, "/");
    check(OP_NOT, "!");
    check(OP_ASSIGN, "=");
    ASSERT_EQ(l.nextToken().kind, TOK_EOF);
}

static void test_booleans() {
    Lexer l("true false");
    Token t = l.nextToken();
    ASSERT_EQ(t.kind, KW_TRUE);
    ASSERT_EQ(t.text, "true");
    t = l.nextToken();
    ASSERT_EQ(t.kind, KW_FALSE);
    ASSERT_EQ(t.text, "false");
}

static void test_punctuation() {
    Lexer l("{ } ( ) [ ] ; , .");
    auto check = [&](TokenKind expected, const std::string& expectedText) {
        Token t = l.nextToken();
        ASSERT_EQ(t.kind, expected);
        ASSERT_EQ(t.text, expectedText);
    };
    check(LBRACE, "{");
    check(RBRACE, "}");
    check(LPAREN, "(");
    check(RPAREN, ")");
    check(LBRACK, "[");
    check(RBRACK, "]");
    check(SEMI, ";");
    check(COMMA, ",");
    check(DOT, ".");
    ASSERT_EQ(l.nextToken().kind, TOK_EOF);
}

static void test_compound_tokens() {
    // System.out.println
    {
        Lexer l("System.out.println(x)");
        Token t = l.nextToken();
        ASSERT_EQ(t.kind, SYSTEM_OUT_PRINTLN);
        ASSERT_EQ(t.text, "System.out.println");
    }
    // System.out.print (not println)
    {
        Lexer l("System.out.print(x)");
        Token t = l.nextToken();
        ASSERT_EQ(t.kind, SYSTEM_OUT_PRINT);
        ASSERT_EQ(t.text, "System.out.print");
    }
    // Integer.parseInt
    {
        Lexer l("Integer.parseInt(s)");
        Token t = l.nextToken();
        ASSERT_EQ(t.kind, INTEGER_PARSEINT);
        ASSERT_EQ(t.text, "Integer.parseInt");
    }
}

static void test_compound_word_boundary() {
    // "printlnx" should NOT match System.out.println -- compound fails, falls back to ident
    {
        Lexer l("System.out.printlnx");
        Token t = l.nextToken();
        ASSERT_EQ(t.kind, TOK_IDENT);
        ASSERT_EQ(t.text, "System");
        t = l.nextToken();
        ASSERT_EQ(t.kind, DOT);
        t = l.nextToken();
        ASSERT_EQ(t.kind, TOK_IDENT);
        ASSERT_EQ(t.text, "out");
        t = l.nextToken();
        ASSERT_EQ(t.kind, DOT);
        t = l.nextToken();
        ASSERT_EQ(t.kind, TOK_IDENT);
        ASSERT_EQ(t.text, "printlnx");
        ASSERT_EQ(l.nextToken().kind, TOK_EOF);
    }
    // "printx" should NOT match System.out.print
    {
        Lexer l("System.out.printx");
        Token t = l.nextToken();
        ASSERT_EQ(t.kind, TOK_IDENT);
        ASSERT_EQ(t.text, "System");
    }
    // "parseIntx" should NOT match Integer.parseInt
    {
        Lexer l("Integer.parseIntx");
        Token t = l.nextToken();
        ASSERT_EQ(t.kind, TOK_IDENT);
        ASSERT_EQ(t.text, "Integer");
    }
}

static void test_lookahead() {
    Lexer l("a b c");
    ASSERT_EQ(l.peek().text, "a");
    ASSERT_EQ(l.peek().text, "a");            // same result on repeated call
    ASSERT_EQ(l.peekNext().text, "b");
    ASSERT_EQ(l.peek().text, "a");            // peek still returns first
    Token t = l.nextToken();                  // consume "a"
    ASSERT_EQ(t.text, "a");
    ASSERT_EQ(l.peek().text, "b");            // now first is "b"
    ASSERT_EQ(l.peekNext().text, "c");
}

static void test_eof() {
    Lexer l("");
    ASSERT_EQ(l.nextToken().kind, TOK_EOF);
}

static void test_block_comment_newlines() {
    // Newlines inside block comments must increment line counter.
    Lexer l("a /* line1\nline2\nline3 */ b");
    Token a = l.nextToken();
    ASSERT_EQ(a.line, 1);
    Token b = l.nextToken();
    ASSERT_EQ(b.line, 3);
    ASSERT_EQ(l.nextToken().kind, TOK_EOF);
}

static void test_bare_ampersand_error() {
    // Bare '&' must return TOK_ERROR, not call exit(1).
    Lexer l("a & b");
    Token a = l.nextToken();
    ASSERT_EQ(a.kind, TOK_IDENT);
    ASSERT_EQ(a.text, "a");
    Token err = l.nextToken();
    ASSERT_EQ(err.kind, TOK_ERROR);
    ASSERT_EQ(err.text, "&");
    Token b = l.nextToken();
    ASSERT_EQ(b.kind, TOK_IDENT);
    ASSERT_EQ(b.text, "b");
}

static void test_bare_pipe_error() {
    // Bare '|' must return TOK_ERROR, not call exit(1).
    Lexer l("x | y");
    Token x = l.nextToken();
    ASSERT_EQ(x.kind, TOK_IDENT);
    ASSERT_EQ(x.text, "x");
    Token err = l.nextToken();
    ASSERT_EQ(err.kind, TOK_ERROR);
    ASSERT_EQ(err.text, "|");
    Token y = l.nextToken();
    ASSERT_EQ(y.kind, TOK_IDENT);
    ASSERT_EQ(y.text, "y");
}

static void test_unknown_punctuation_error() {
    // Unknown punctuation like '@' must return TOK_ERROR.
    Lexer l("foo @ bar");
    Token foo = l.nextToken();
    ASSERT_EQ(foo.kind, TOK_IDENT);
    ASSERT_EQ(foo.text, "foo");
    Token err = l.nextToken();
    ASSERT_EQ(err.kind, TOK_ERROR);
    ASSERT_EQ(err.text, "@");
    Token bar = l.nextToken();
    ASSERT_EQ(bar.kind, TOK_IDENT);
    ASSERT_EQ(bar.text, "bar");
}

static void test_embedded_newline_in_string() {
    // Embedded newline inside a string literal must increment line counter.
    Lexer l("a \"hello\nworld\" b");
    Token a = l.nextToken();
    ASSERT_EQ(a.kind, TOK_IDENT);
    ASSERT_EQ(a.line, 1);
    Token s = l.nextToken();
    ASSERT_EQ(s.kind, TOK_STR_LIT);
    ASSERT_EQ(s.line, 1);
    Token b = l.nextToken();
    ASSERT_EQ(b.kind, TOK_IDENT);
    ASSERT_EQ(b.text, "b");
    ASSERT_EQ(b.line, 2);  // line should have advanced past the embedded newline
}

REGISTER_TEST(test_whitespace_and_comments);
REGISTER_TEST(test_line_counter);
REGISTER_TEST(test_keywords_and_identifiers);
REGISTER_TEST(test_integer_literals);
REGISTER_TEST(test_string_literals);
REGISTER_TEST(test_operators);
REGISTER_TEST(test_booleans);
REGISTER_TEST(test_punctuation);
REGISTER_TEST(test_compound_tokens);
REGISTER_TEST(test_compound_word_boundary);
REGISTER_TEST(test_lookahead);
REGISTER_TEST(test_eof);
REGISTER_TEST(test_block_comment_newlines);
REGISTER_TEST(test_bare_ampersand_error);
REGISTER_TEST(test_bare_pipe_error);
REGISTER_TEST(test_unknown_punctuation_error);
REGISTER_TEST(test_embedded_newline_in_string);

TEST_MAIN()
