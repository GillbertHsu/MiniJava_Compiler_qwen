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
