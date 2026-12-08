#include "../src/independent_kind_codegen.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

static void emitScalar() {
    tc::DeclarativeComponent component;
    component.identity = {"test.flat-array", 1};
    component.name = "Flat scalar comparison";
    component.sourcePath = "flat-scalar.si";
    component.inputs = {{0, 0, 16}, {1, 0, 8}, {2, 0, 1}};
    component.outputs = {{3, 0, 8}};
    component.source = R"(
type State Struct {cell: U8,}
def reset($state: State) None { state.cell = U8 0 }
def step($state: State, index: U16, value: U8, enable: U1) None {
    if enable == (U1 1) { state.cell = value }
}
def evaluate(state: State, in0: U16) U8 { return state.cell }
)";
    const auto program = tc::independent_simplex::parse(component, 125);
    std::cout << program.declarations << '\n'
              << tc::independent_codegen::flatDefinitions(program, 7) << R"(
tc_independent_reset_7()
if tc_independent_eval_7(U16 127) != (U8 0) { exit(10) }
tc_independent_step_7(U16 127, U8 0xa5, U1 0)
if tc_independent_eval_7(U16 127) != (U8 0) { exit(11) }
tc_independent_step_7(U16 127, U8 0xa5, U1 1)
if tc_independent_eval_7(U16 127) != (U8 0xa5) { exit(12) }
tc_independent_reset_7()
if tc_independent_eval_7(U16 127) != (U8 0) { exit(13) }
exit(0)
)";
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--scalar") {
        emitScalar();
        return 0;
    }
    if (argc != 5) {
        std::cerr << "usage: declarative-flat-array-dump --scalar or <U1|U8|U16|U32|U64> "
                     "<capacity> <index> <value>\n";
        return 2;
    }

    const std::string width = argv[1];
    const unsigned capacity = std::stoul(argv[2]);
    const unsigned index = std::stoul(argv[3]);
    const std::string value = argv[4];

    tc::DeclarativeComponent component;
    component.identity = {"test.flat-array", 1};
    component.name = "Flat array probe";
    component.sourcePath = "flat.si";
    component.inputs = {
        {0, 0, 16},
        {1, 0, static_cast<uint8_t>(std::stoul(width.substr(1)))},
        {2, 0, 1},
    };
    component.outputs = {{3, 0, static_cast<uint8_t>(std::stoul(width.substr(1)))}};
    component.source =
        "type State Struct {\n"
        "    cells: Arr[" + width + "],\n"
        "}\n"
        "def reset($state: State) None {\n"
        "    state.cells = array(<" + width + ">, " + std::to_string(capacity) + ")\n"
        "}\n"
        "def step($state: State, index: U16, value: " + width + ", enable: U1) None {\n"
        "    if enable == (U1 1) {\n"
        "        state.cells[Int index] = value\n"
        "    }\n"
        "}\n"
        "def evaluate(state: State, in0: U16) " + width + " {\n"
        "    return state.cells[Int in0]\n"
        "}\n";

    const auto program = tc::independent_simplex::parse(component, 125);
    if (program.stateFields.size() != 1 ||
        program.stateFields[0].type != "Arr[" + width + "]") {
        std::cerr << "native array type was not preserved\n";
        return 3;
    }
    const auto flat = tc::independent_codegen::flatDefinitions(program, 7);
    if (flat.find("U64") != std::string::npos && width != "U64") {
        std::cerr << "generated source still contains an unexpected U64 transform\n";
        return 4;
    }

    std::cout << program.declarations << '\n' << flat << '\n'
              << "tc_independent_reset_7()\n"
              << "if tc_independent_eval_7(U16 " << index << ") != " << width << " 0 {\n"
              << "    exit(10)\n"
              << "}\n"
              << "tc_independent_step_7(U16 " << index << ", " << width << " " << value
              << ", U1 0)\n"
              << "if tc_independent_eval_7(U16 " << index << ") != " << width << " 0 {\n"
              << "    exit(11)\n"
              << "}\n"
              << "tc_independent_step_7(U16 " << index << ", " << width << " " << value
              << ", U1 1)\n"
              << "if tc_independent_eval_7(U16 " << index << ") != " << width << " " << value
              << " {\n"
              << "    exit(12)\n"
              << "}\n"
              << "tc_independent_reset_7()\n"
              << "if tc_independent_eval_7(U16 " << index << ") != " << width << " 0 {\n"
              << "    exit(13)\n"
              << "}\n"
              << "exit(0)\n";
    return 0;
}
