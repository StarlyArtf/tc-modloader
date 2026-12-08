#include "../src/independent_kind_codegen.hpp"

#include <iostream>

int main() {
    tc::DeclarativeComponent component;
    component.identity = {"test.local-alias", 1};
    component.name = "Local alias compatibility";
    component.sourcePath = "local-alias.si";
    component.inputs = {{0, 0, 1}, {1, 0, 1}};
    component.outputs = {{2, 0, 1}};
    component.source = R"(
type State Struct { cells: Arr[U8], status: U1, }

def write_direct($target: Arr[U8], index: Int, value: U8) None {
    var local_alias = target
    local_alias[index] = value
}

def write_ref($target: Arr[U8], index: Int, value: U8) None {
    target[index] = value
}

def write_via_ref($target: Arr[U8], index: Int, value: U8) None {
    var local_alias = target
    write_ref($local_alias, index, value)
}

def cross_middle($target: Arr[U8], index: Int, value: U8) None {
    var local_alias = target
    write_ref($local_alias, index, value)
}

def cross_outer($target: Arr[U8], index: Int, value: U8) None {
    var local_alias = target
    cross_middle($local_alias, index, value)
}

def reset($state: State) None {
    state.cells = array(<U8>, 8)
    state.status = U1 0
}

def step($state: State, a: U1, b: U1) None {
    var direct = state.cells
    direct[0] = U8 0x11
    var second = direct
    second[1] = U8 0x22
    write_direct($state.cells, 2, U8 0x33)
    var ref_alias = state.cells
    write_via_ref($ref_alias, 3, U8 0x44)
    var first_local = state.cells
    var second_local = state.cells
    first_local[5] = U8 0x77
    second_local[6] = U8 0x88
    cross_outer($state.cells, 7, U8 0x99)
    state.status = U1 1
    if state.cells[0] != U8 0x11 { state.status = U1 0 }
    if state.cells[1] != U8 0x22 { state.status = U1 0 }
    if state.cells[2] != U8 0x33 { state.status = U1 0 }
    if state.cells[3] != U8 0x44 { state.status = U1 0 }
    if state.cells[5] != U8 0x77 { state.status = U1 0 }
    if state.cells[6] != U8 0x88 { state.status = U1 0 }
    if state.cells[7] != U8 0x99 { state.status = U1 0 }
}

def evaluate(state: State) U1 {
    return state.status
}
)";

    const auto program = tc::independent_simplex::parse(component, 129);
    std::cout << program.declarations << '\n'
              << tc::independent_codegen::flatDefinitions(program, 11) << '\n'
              << "tc_independent_reset_11()\n"
              << "tc_independent_step_11(U1 1, U1 0)\n"
              << "if tc_independent_field_11_cells[0] != U8 0x11 { exit(71) }\n"
              << "if tc_independent_field_11_cells[1] != U8 0x22 { exit(72) }\n"
              << "if tc_independent_field_11_cells[2] != U8 0x33 { exit(73) }\n"
              << "if tc_independent_field_11_cells[3] != U8 0x44 { exit(74) }\n"
              << "if tc_independent_field_11_cells[5] != U8 0x77 { exit(75) }\n"
              << "if tc_independent_field_11_cells[6] != U8 0x88 { exit(76) }\n"
              << "if tc_independent_field_11_cells[7] != U8 0x99 { exit(77) }\n"
              << "if tc_independent_eval_11() != U1 1 {\n"
              << "    exit(70)\n"
              << "}\n"
              << "exit(0)\n";
    return 0;
}
