#include "../src/independent_kind_codegen.hpp"

#include <iostream>

int main() {
    tc::DeclarativeComponent component;
    component.identity = {"test.local-alias-rebind", 1};
    component.name = "Local alias rebind";
    component.sourcePath = "local-alias-rebind.si";
    component.inputs = {{0, 0, 1}, {1, 0, 1}};
    component.outputs = {{2, 0, 1}};
    component.source = R"(
type State Struct { cells: Arr[U8], status: U1, }
def reset($state: State) None {
    state.cells = array(<U8>, 8)
    state.status = U1 0
}
def step($state: State, a: U1, b: U1) None {
    state.cells[0] = U8 0x11
    var cells = state.cells
    if b == (U1 1) {
        var cells = U8 0x99
        state.cells[3] = cells
    }
    cells[2] = U8 0x45
    var alias = state.cells
    alias = array(<U8>, 4)
    alias[0] = U8 0x66
    state.status = U1 1
    if state.cells[0] != U8 0x11 { state.status = U1 0 }
    if state.cells.len() != 8 { state.status = U1 0 }
    if alias[0] != U8 0x66 { state.status = U1 0 }
    if alias.len() != 4 { state.status = U1 0 }
}
def evaluate(state: State) U1 { return state.status }
)";

    const auto program = tc::independent_simplex::parse(component, 130);
    std::cout << program.declarations << '\n'
              << tc::independent_codegen::flatDefinitions(program, 12) << '\n'
              << "tc_independent_reset_12()\n"
              << "tc_independent_step_12(U1 1, U1 1)\n"
              << "if tc_independent_field_12_cells[0] != U8 0x11 { exit(79) }\n"
              << "if tc_independent_alias_130_step_alias_1[0] != U8 0x66 { exit(80) }\n"
              << "if tc_independent_field_12_cells.len() != 8 { exit(82) }\n"
              << "if tc_independent_alias_130_step_alias_1.len() != 4 { exit(83) }\n"
              << "if tc_independent_field_12_cells[2] != U8 0x45 { exit(84) }\n"
              << "if tc_independent_field_12_cells[3] != U8 0x99 { exit(85) }\n"
              << "if tc_independent_eval_12() != U1 1 { exit(81) }\n"
              << "exit(0)\n";
    return 0;
}
