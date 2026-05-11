CXX      := g++
CXXFLAGS := -std=c++17 -Wall -g -MMD -MP
SRCS     := main.cpp lexer.cpp parser.cpp ast.cpp symtab.cpp \
            typecheck.cpp ir.cpp regalloc.cpp codegen.cpp
OBJS     := $(SRCS:.cpp=.o)
DEPS     := $(OBJS:.o=.d)
BIN      := mjc

# Per-test object dependencies — each test lists only what it needs
TEST_DEPS_test_lexer      := lexer.o
TEST_DEPS_test_ast         := ast.o
TEST_DEPS_test_parser      := lexer.o ast.o parser.o
TEST_DEPS_test_symtab      := ast.o symtab.o lexer.o parser.o
TEST_DEPS_test_typecheck   := lexer.o ast.o parser.o symtab.o typecheck.o
TEST_DEPS_test_ir          := lexer.o ast.o parser.o symtab.o typecheck.o ir.o
TEST_DEPS_test_regalloc    := ir.o ast.o regalloc.o symtab.o
TEST_DEPS_test_codegen     := ast.o ir.o regalloc.o codegen.o symtab.o

TEST_SRCS := $(wildcard tests/test_*.cpp)
TEST_BINS := $(TEST_SRCS:.cpp=)

.PHONY: all clean test e2e
all: $(BIN)

$(BIN): $(OBJS)
	$(CXX) $(CXXFLAGS) $^ -o $@

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -I. -c $< -o $@

define MAKE_TEST_RULE
$(1): $(1).cpp $(2)
	$$(CXX) $$(CXXFLAGS) -I. -Itests $$^ -o $$@
endef

$(foreach tbin,$(TEST_BINS),$(eval $(call MAKE_TEST_RULE,$(tbin),$(TEST_DEPS_$(notdir $(tbin))))))

test: $(TEST_BINS)
	@for t in $(TEST_BINS); do echo "==> $$t"; ./$$t || exit 1; done

e2e: $(BIN)
	bash tests/e2e.sh

clean:
	rm -f $(OBJS) $(DEPS) $(BIN) *.s tests/test_*[!.cpp] tests/test_*.o tests/test_*.d

-include $(DEPS)
