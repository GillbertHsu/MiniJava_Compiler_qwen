// tests/test_util.h
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sstream>
#include <vector>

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

// Test registration: each test file must call DECLARE_TESTS() exactly once.
// After that, call REGISTER_TEST(fn) for each test function.
#define DECLARE_TESTS() \
    static std::vector<void(*)()> _tests; \
    static void _register_test(void(*fn)()) { _tests.push_back(fn); } \
    static void run_all_tests() { for (auto& f : _tests) f(); } \
    static const int _test_guard = ([]() { \
        /* no-op, just ensures static init */ return 0; })()

#define REGISTER_TEST(fn) \
    static const int _reg_##fn = ([]() { _register_test(fn); return 0; })()

#define TEST_MAIN() \
    int main() { \
        run_all_tests(); \
        std::fprintf(stderr, "[ DONE ] %d / %d passed\n", \
                     test_total() - test_failures(), test_total()); \
        return test_failures() ? 1 : 0; \
    }
