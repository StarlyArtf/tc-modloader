#include "../src/independent_kind_simplex.hpp"
#include "../src/independent_kind_codegen.hpp"

#include <iostream>
#include <stdexcept>

namespace {

using tc::DeclarativeComponent;
using tc::DeclarativePin;
using tc::independent_simplex::Program;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

DeclarativeComponent notComponent() {
    DeclarativeComponent component;
    component.identity = {"test.dynamic-width", 20};
    component.name = "Dynamic NOT";
    component.declarationPath = "components/dynamic-not/component.yaml";
    component.inputs.push_back({-2, 0, 1, 1});
    component.outputs.push_back({2, 0, 1, 1});
    component.source = "def evaluate(a: TemplateU1) TemplateU1 { return ~a }\n";
    return component;
}

DeclarativeComponent splitterComponent() {
    DeclarativeComponent component;
    component.identity = {"test.dynamic-width", 21};
    component.name = "Dynamic Splitter x2";
    component.declarationPath = "components/dynamic-splitter/component.yaml";
    component.inputs.push_back({-2, 0, 2, 2});
    component.outputs.push_back({2, -1, 1, 1});
    component.outputs.push_back({2, 1, 1, 1});
    component.source =
        "type Outputs Struct {out0: TemplateU1, out1: TemplateU1,}\n"
        "def evaluate(a: TemplateU2) Outputs {\n"
        "    return Outputs {out0: a, out1: a >> U1 BASE_BITS}\n"
        "}\n";
    return component;
}

DeclarativeComponent mixedComponent() {
    DeclarativeComponent component;
    component.identity = {"test.dynamic-width", 22};
    component.name = "Dynamic and fixed pins";
    component.declarationPath = "components/dynamic-mixed/component.yaml";
    component.inputs.push_back({-2, -1, 1, 1});
    component.inputs.push_back({-2, 1, 1, 0});
    component.outputs.push_back({2, -1, 1, 1});
    component.outputs.push_back({2, 1, 2, 0});
    component.source =
        "type Outputs Struct {out0: TemplateU1, out1: U2,}\n"
        "def evaluate(a: TemplateU1, fixed: U1) Outputs {\n"
        "    let dynamic = ~a\n"
        "    let untouched = U1 fixed\n"
        "    return Outputs {out0: dynamic, out1: U2 ((U2 untouched << U1 1) | U2 fixed)}\n"
        "}\n";
    return component;
}

DeclarativeComponent dynamic2WithFixedComponent() {
    DeclarativeComponent component;
    component.identity = {"test.dynamic-width", 23};
    component.name = "Dynamic two and fixed two";
    component.declarationPath = "components/dynamic-two/component.yaml";
    component.inputs.push_back({-2, 0, 2, 2});
    component.inputs.push_back({-2, 2, 2, 0});
    component.outputs.push_back({2, 0, 1, 0});
    component.source =
        "def evaluate(a: TemplateU2, fixed: U2) U1 {\n"
        "    return U1 ((a ^ fixed) != (U2 0))\n"
        "}\n";
    return component;
}

void contains(const std::string& text, const std::string& needle, const char* message) {
    if (text.find(needle) == std::string::npos)
        throw std::runtime_error(std::string(message) + "\n" + text);
}

} // namespace

int main() {
    try {
        const auto notBase = tc::independent_simplex::parse(notComponent(), 125);
        require(notBase.inputWidths == std::vector<uint8_t>{1}, "NOT template input is not U1");
        require(notBase.inputScales == std::vector<uint8_t>{1}, "NOT input scale is not x1");
        require(notBase.outputScales == std::vector<uint8_t>{1}, "NOT output scale is not x1");

        const auto not3 = notBase.specialize({3}, {3});
        const auto not8 = notBase.specialize({8}, {8});
        require(not3.entry != not8.entry, "different NOT widths shared one function");
        contains(not3.declarations, "(a: U3) U3", "NOT3 signature stayed U1");
        contains(not8.declarations, "(a: U8) U8", "NOT8 signature stayed U1");
        require(notBase.inputWidths == std::vector<uint8_t>{1},
                "specializing NOT mutated the shared base program");

        const auto splitBase = tc::independent_simplex::parse(splitterComponent(), 126);
        const auto split3 = splitBase.specialize({6}, {3, 3});
        const auto split7 = splitBase.specialize({14}, {7, 7});
        contains(split3.declarations, "(a: U6)", "Splitter3 input signature is not U6");
        contains(split3.declarations, "out0: U3", "Splitter3 first output type is not U3");
        contains(split3.declarations, "out1: U3", "Splitter3 second output type is not U3");
        contains(split3.declarations, ">> U1 3", "Splitter3 did not receive base 3");
        contains(split7.declarations, "(a: U14)", "Splitter7 input signature is not U14");
        contains(split7.declarations, ">> U1 7", "Splitter7 did not receive base 7");
        require(split3.entry != split7.entry,
                "different Splitter signatures shared one function");
        require(splitBase.inputWidths == std::vector<uint8_t>{2},
                "specializing Splitter mutated the shared base program");

        const auto mixedBase = tc::independent_simplex::parse(mixedComponent(), 127);
        const auto mixed3 = mixedBase.specialize({3, 1}, {3, 2});
        contains(mixed3.declarations,
                 "(a: U3, fixed: U1) TcKind127TypeOutputs_w3_1_o3_2_",
                 "dynamic and fixed U1 pins were not distinguished");
        contains(mixed3.declarations, "let untouched = U1 fixed",
                 "specialization rewrote a fixed U1 intermediate");
        contains(mixed3.declarations, "out1: U2",
                 "specialization rewrote a fixed U2 result field");
        contains(mixed3.declarations, "| U2 fixed",
                 "specialization rewrote a fixed U1 conversion");

        const auto dynamic2Base =
            tc::independent_simplex::parse(dynamic2WithFixedComponent(), 128);
        const auto dynamic2 = dynamic2Base.specialize({6, 2}, {1});
        contains(dynamic2.declarations, "(a: U6, fixed: U2) U1",
                 "dynamic U2 and fixed U2 pins were not distinguished");

        tc::independent_codegen::set(125,
            std::make_shared<const Program>(notBase));
        std::string compiled =
            std::string(tc::independent_codegen::marker) + "125 7 1 3 1 3\n";
        require(tc::independent_codegen::injectDeclarations(compiled),
                "the compiler marker did not reconstruct its specialized program");
        contains(compiled, "(a: U3) U3",
                 "marker signature was not carried across compilation");
        tc::independent_codegen::set(125, {});

        bool ambiguous = false;
        try {
            auto ambiguousComponent = notComponent();
            ambiguousComponent.source = "def evaluate(a: U1) U1 { return ~a }\n";
            (void)tc::independent_simplex::parse(ambiguousComponent, 129);
        } catch (const std::runtime_error& error) {
            ambiguous = std::string(error.what()).find("TemplateU1") != std::string::npos;
        }
        require(ambiguous, "a dynamic pin accepted an ambiguous fixed U1 signature");

        bool rejected = false;
        try {
            (void)notBase.specialize({0}, {3});
        } catch (const std::runtime_error& error) {
            rejected = std::string(error.what()).find("width") != std::string::npos;
        }
        require(rejected, "zero effective width was not diagnosed");

        std::cout << "PASS independent dynamic width specialization: explicit template types, "
                     "fixed pin isolation, NOT U3/U8 and Splitter x2 U6->U3/U3, U14->U7/U7\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL independent dynamic width specialization: " << error.what() << '\n';
        return 1;
    }
}
