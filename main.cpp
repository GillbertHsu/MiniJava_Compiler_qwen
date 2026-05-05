// main.cpp -- CLI entry point for MiniJava compiler (mjc)
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

#include "lexer.h"
#include "parser.h"
#include "typecheck.h"
#include "ir.h"
#include "codegen.h"

static std::string replaceExtension(const std::string& path, const std::string& oldExt, const std::string& newExt) {
    if (path.size() >= oldExt.size() && path.substr(path.size() - oldExt.size()) == oldExt)
        return path.substr(0, path.size() - oldExt.size()) + newExt;
    return path + newExt;
}

int main(int argc, char* argv[]) {
    bool noRegAlloc = false;
    std::string inputPath;

    // Parse arguments
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--no-regalloc") {
            noRegAlloc = true;
        } else if (arg[0] == '-') {
            std::cerr << "Unknown option: " << arg << "\n";
            return 1;
        } else {
            inputPath = arg;
        }
    }

    if (inputPath.empty()) {
        std::cerr << "Usage: mjc [--no-regalloc] <input.java>\n";
        return 1;
    }

    // Read input file
    std::ifstream infile(inputPath);
    if (!infile) {
        std::cerr << "Error: cannot open file: " << inputPath << "\n";
        return 1;
    }
    std::string source(std::istreambuf_iterator<char>(infile), {});
    infile.close();

    // Pipeline: Lexer -> Parser -> TypeChecker -> IRGenerator -> CodeGenerator
    Lexer lexer(source);
    Parser parser(lexer);
    ASTNode* ast = parser.parseProgram();

    TypeChecker checker(ast);
    if (!checker.check()) {
        // TypeChecker already printed errors to stderr
        return 1;
    }

    IRGenerator irGen(ast, checker.methodTable());
    IRModule module = irGen.generate();

    CodeGenerator codeGen(module, noRegAlloc);
    std::string asmOutput = codeGen.generate();

    // Write output assembly file
    std::string outputPath = replaceExtension(inputPath, ".java", ".s");
    std::ofstream outfile(outputPath);
    if (!outfile) {
        std::cerr << "Error: cannot write file: " << outputPath << "\n";
        return 1;
    }
    outfile << asmOutput;
    outfile.close();

    return 0;
}
