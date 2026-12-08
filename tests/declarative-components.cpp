#include "../src/declarative_components.hpp"
#include "../src/independent_kind_prototype.hpp"
#include "../src/independent_kind_simplex.hpp"
#include "../src/independent_kind_codegen.hpp"
#include <cassert>
#include <iostream>

using namespace tc;
using namespace tc::independent_kinds;

constexpr const char* example=R"(
kind:
  id: 9
  name: CustomComponent
  geometry:
    rectangles:
      - { x: 0, y: -1, width: 5, height: 3 }
    inputs:
      - { x: -1, y: -2, bits: 1 }
      - { x: -1, y: -1, bits: 1 }
      - { x: -1, y: 0, bits: 1 }
      - { x: -1, y: 1, bits: 1 }
    outputs:
      - { x: 5, y: -1, bits: 1 }
      - { x: 5, y: 1, bits: 1 }
  sprite:
    resource: sprite
  simulation:
    simplex:
      source: logic.si
)";

static Mod fixture() {
    Mod mod;
    mod.id="test.components";
    for (std::string name : {"first", "second"}) {
        const auto root="components/"+name+"/";
        mod.components[root+"component.yaml"]=example;
        mod.components[root+"sprite.png"]=name+" PNG bytes";
        mod.components[root+"logic.si"]=name+" Simplex bytes";
    }
    auto& second=mod.components.at("components/second/component.yaml");
    second.replace(second.find("id: 9"),5,"id: 10");
    mod.components["components/first/nested/component.yaml"]="ignored";
    return mod;
}

static void replaceSecond(Mod& mod, const std::string& before, const std::string& after) {
    auto& yaml=mod.components.at("components/second/component.yaml");
    yaml.replace(yaml.find(before),before.size(),after);
}

template<typename Change>
static void refuses(Change change, const std::string& message) {
    auto mod=fixture();
    change(mod);
    bool rejected=false;
    try { parseComponents(mod); }
    catch (const std::runtime_error& error) {
        const std::string text=error.what();
        rejected=text.find("components/second/component.yaml")!=text.npos &&
                 text.find(message)!=text.npos;
        if (!rejected) std::cerr << text << '\n';
    }
    assert(rejected);
}

int main() {
    const auto definitions=parseComponents(fixture());
    assert(definitions.size()==2);
    const auto& first=definitions.front();
    assert(first.identity.modId=="test.components" && first.identity.localId==9);
    const auto& rectangle=first.rectangles.at(0);
    assert(rectangle.x==0 && rectangle.y==-1 && rectangle.width==5 && rectangle.height==3);
    assert(first.inputs.size()==4 && first.outputs.size()==2);
    assert(first.inputs[0].x==-1 && first.inputs[0].y==-2);
    assert(first.base_prototype==0x04 && !first.inputs[0].variable());
    assert(first.sprite=="first PNG bytes" && first.source=="first Simplex bytes");
    assert(definitions.back().sprite=="second PNG bytes" && definitions.back().source=="second Simplex bytes");
    refuses([](Mod& m) { replaceSecond(m,"id: 10","id: 9"); }, "duplicate");
    refuses([](Mod& m) { replaceSecond(m,"bits: 1","bits: 65"); }, "bits");
    refuses([](Mod& m) { m.components.erase("components/second/sprite.png"); }, "sprite.png");
    refuses([](Mod& m) { replaceSecond(m,"source: logic.si","source: ../first/logic.si"); }, "source");
    refuses([](Mod& m) { replaceSecond(m,"id: 10","id: 10\n  id: 11"); }, "duplicate");
    refuses([](Mod& m) { replaceSecond(m,"    simplex:","    handler: custom_logic\n    simplex:"); }, "simulation");
    refuses([](Mod& m) { replaceSecond(m,"source: logic.si","source: logic.si\n      outputs: [in0, in1]"); }, "simplex");

    auto dynamic=fixture();
    auto& dynamicYaml=dynamic.components.at("components/second/component.yaml");
    dynamicYaml.replace(dynamicYaml.find("  name: CustomComponent"),
                        std::string("  name: CustomComponent").size(),
                        "  name: Dynamic gate\n  prototype: not");
    size_t cursor=0;
    while ((cursor=dynamicYaml.find("bits: 1",cursor))!=std::string::npos) {
        dynamicYaml.replace(cursor,std::string("bits: 1").size(),"bits: variable");
        cursor+=std::string("bits: variable").size();
    }
    const auto dynamicDefinitions=parseComponents(dynamic);
    const auto dynamicType=std::find_if(dynamicDefinitions.begin(),dynamicDefinitions.end(),
        [](const DeclarativeComponent& value) { return value.identity.localId==10; });
    assert(dynamicType!=dynamicDefinitions.end());
    assert(dynamicType->base_prototype==0x12);
    assert(std::all_of(dynamicType->inputs.begin(),dynamicType->inputs.end(),
        [](const DeclarativePin& pin) { return pin.variable_scale==1; }));
    assert(std::all_of(dynamicType->outputs.begin(),dynamicType->outputs.end(),
        [](const DeclarativePin& pin) { return pin.raw_word_size()==0x7fffffffffffffffULL; }));
    refuses([](Mod& m) {
        replaceSecond(m,"bits: 1","bits: auto");
    }, "AUTO_SIZE");
    refuses([](Mod& m) {
        replaceSecond(m,"bits: 1","bits: variable4");
    }, "expected 1..64");

    TCPrototype base{};
    // The prototype points at a sequence payload whose capacity precedes
    // the first 56-byte descriptor.
    uint64_t basePins[8]{};
    auto* pinTemplate=reinterpret_cast<TCPin*>(basePins);
    basePins[0]=1;
    basePins[2]=1;
    prototypeSetInputCount(base,1);
    prototypeSetOutputCount(base,1);
    prototypeSetInputPins(base,pinTemplate);
    prototypeSetOutputPins(base,pinTemplate);
    DeclarativePrototype materialized(base,first);
    const auto& prototype=materialized.get();
    assert(prototypeInputCount(prototype)==4 && prototypeOutputCount(prototype)==2);
    assert(prototypeInputPinPoint(prototype,0).x==-1 && prototypeInputPinPoint(prototype,0).y==-2);
    assert(prototypeOutputPinPoint(prototype,1).x==5 && prototypeOutputPinPoint(prototype,1).y==1);
    assert(prototypeOutputPinWordSize(prototype,1)==1);
    uint64_t shapeCount=0;
    const uint64_t* shape=nullptr;
    memcpy(&shapeCount,prototype.bytes+component_geometry::kShapeSequenceOffset,sizeof(shapeCount));
    memcpy(&shape,prototype.bytes+component_geometry::kShapeStorageOffset,sizeof(shape));
    assert(shapeCount==1 && shape[1]==component_geometry::pack(rectangle));

    auto source = first;
    source.source = R"(
type Outputs Struct { out0: U1, out1: U1, }
def helper(x: U1, y: U1) U1 {
    return x | y
}
def evaluate(a: U1, b: U1, c: U1, d: U1) Outputs {
    return Outputs {out0: a & b, out1: helper(c,d)}
}
)";
    const auto program = independent_simplex::parse(source,125);
    const auto contender = independent_simplex::parse(source,126);
    assert(program.entry != contender.entry);
    assert(program.declarations.find("out1: TcKind125_helper(c,d)") != std::string::npos ||
           program.declarations.find("out1: tc_kind125_helper(c,d)") != std::string::npos);
    assert(program.declarations.find("type TcKind125TypeOutputs Struct") != std::string::npos);
    const auto output = program.outputs({"U1 0", "U1 1", "U1 0", "U1 1"}, "local");
    assert(output.values.size()==2 && output.values[1]=="local.out1");
    assert(output.setup.find(program.entry+"(U1 0, U1 1, U1 0, U1 1)") != std::string::npos);
    auto single = source;
    single.outputs.resize(1);
    single.source = "def evaluate(a: U1,b: U1,c: U1,d: U1) U1 { return a & b }";
    assert(independent_simplex::parse(single,125).outputs({"0","0","0","0"},"local").values[0]=="local");
    auto inlined = source;
    inlined.source.clear();
    inlined.expressions = {"in0 & in1", "(in2 | in3)"};
    assert(independent_simplex::parse(inlined,125).outputs({"a","b","c","d"},"local").values[1]=="((c) | (d))");
    try {
        source.source = "def evaluate(a: U1) U8 { return a }";
        independent_simplex::parse(source,125);
        assert(false);
    } catch (const std::runtime_error&) { }

    auto stateful = single;
    stateful.inputs.resize(2);
    stateful.source = R"(
type State Struct { q: U1, previous_clock: U1, }
def reset($state: State) None {state.q = U1 0}
def step($state: State, data: U1, clock: U1) None {state.q = data}
def evaluate(state: State) U1 {return state.q}
)";
    const auto registerProgram = independent_simplex::parse(stateful,125);
    assert(registerProgram.stateInitializer ==
        "TcKind125TypeState {previous_clock: U1 0, q: U1 0}");
    assert(registerProgram.immediateDependencies == 0);
    const auto evaluation = registerProgram.outputs({"a","b"},"local","reg_state");
    assert(evaluation.setup.find("tc_kind125_evaluate(reg_state)") != std::string::npos);
    assert(registerProgram.update("reg_state", {"a","b"}) == "tc_kind125_step($reg_state, a, b)");
    const auto registerFlat = independent_codegen::flatDefinitions(registerProgram,7);
    assert(registerFlat.find("var tc_independent_field_7_q = U1 0") != std::string::npos);
    assert(registerFlat.find("def tc_independent_step_7(data: U1, clock: U1)") !=
           std::string::npos);
    assert(registerFlat.find("tc_independent_field_7_q = data") != std::string::npos);
    assert(registerFlat.find("def tc_independent_eval_7() U1") != std::string::npos);

    auto ram = source;
    ram.inputs.resize(3);
    ram.outputs.resize(2);
    ram.source = R"(
type State Struct { cells: Arr[U1], }
def reset($state: State) None {state.cells = array(<U1>,4)}
def step($state: State, d: U1, address: U1, enable: U1) None {state.cells[Int address] = d}
def evaluate_out0(state: State, in1: U1) U1 {return state.cells[Int in1]}
def evaluate_out1(state: State, in2: U1) U1 {return state.cells[Int in2]}
)";
    const auto ramProgram = independent_simplex::parse(ram,126);
    assert(ramProgram.immediateDependencies==6 && ramProgram.outputEntries.size()==2);
    assert(ramProgram.stateFields.at(0).type == "Arr[U1]");
    assert(ramProgram.declarations.find("cells: Arr[U1]") != std::string::npos);
    assert(ramProgram.declarations.find("tc_kind126_get_cells") == std::string::npos);
    assert(ramProgram.declarations.find("tc_kind126_set_cells") == std::string::npos);
    assert(ramProgram.declarations.find("array(<U1>,4)") != std::string::npos);
    assert(ramProgram.stateInitializer.find("cells: array(<U1>, 0)") != std::string::npos);
    const auto ramFlat = independent_codegen::flatDefinitions(ramProgram,8);
    assert(ramFlat.find("var tc_independent_field_8_cells = array(<U1>, 4)") !=
           std::string::npos);
    assert(ramFlat.find("tc_independent_field_8_cells = array(<U1>,4)") !=
           std::string::npos);
    assert(ramFlat.find("tc_independent_field_8_cells[Int address] = d") !=
           std::string::npos);
    assert(ramFlat.find("return tc_independent_field_8_cells[Int in1]") !=
           std::string::npos);
    assert(ramFlat.find("$state") == std::string::npos);
    const auto reads = ramProgram.outputs({"d","address","enable"},"local","ram");
    assert(reads.values[0]=="tc_kind126_evaluate_out0(ram, address)");
    assert(reads.values[1]=="tc_kind126_evaluate_out1(ram, enable)");

    auto reference = source;
    reference.inputs.resize(3);
    reference.outputs.resize(1);
    reference.inputs[0].bits = 8;
    reference.inputs[1].bits = 8;
    reference.inputs[2].bits = 1;
    reference.outputs[0].bits = 8;
    reference.source = R"(
type State Struct { cells: Arr[U8], }
def allocate($cells: Arr[U8], capacity: Int) None {
    cells = array(<U8>, capacity)
}
def write_cell($cells: Arr[U8], index: Int, value: U8) None {
    cells[index] = value
}
def read_cell(cells: Arr[U8], index: Int) U8 {
    return cells[index]
}
def reset($state: State) None {
    allocate($state.cells, 128)
}
def step($state: State, value: U8, address: U8, enable: U1) None {
    if enable == (U1 1) {
        write_cell($state.cells, Int address, value)
    }
}
def evaluate(state: State, in1: U8) U8 {
    return read_cell(state.cells, Int in1)
}
)";
    const auto referenceProgram = independent_simplex::parse(reference,127);
    assert(referenceProgram.stateFields.at(0).type == "Arr[U8]");
    assert(referenceProgram.declarations.find("cells = array(<U8>, capacity)") !=
        std::string::npos);
    const auto referenceFlat = independent_codegen::flatDefinitions(referenceProgram,9);
    assert(referenceFlat.find(
        "tc_kind127_allocate($tc_independent_field_9_cells, 128)") !=
        std::string::npos);
    assert(referenceFlat.find(
        "tc_kind127_write_cell($tc_independent_field_9_cells, Int address, value)") !=
        std::string::npos);
    assert(referenceFlat.find(
        "return tc_kind127_read_cell(tc_independent_field_9_cells, Int in1)") !=
        std::string::npos);
    assert(referenceFlat.find("$state") == std::string::npos);

    auto localAliases = source;
    localAliases.inputs.resize(2);
    localAliases.inputs[0].bits = 1;
    localAliases.inputs[1].bits = 1;
    localAliases.outputs.resize(1);
    localAliases.outputs[0].bits = 1;
    localAliases.source = R"(
type State Struct { cells: Arr[U8], }
def reset($state: State) None { state.cells = array(<U8>,8) }
def step($state: State, a: U1, b: U1) None {
    var local_alias = state.cells
    local_alias[0] = U8 0x11
    var second = local_alias
    second[1] = U8 0x22
    local_alias = array(<U8>, 4)
    local_alias[2] = U8 0x33
}
def evaluate(state: State) U1 { return U1 0 }
)";
    const auto localProgram = independent_simplex::parse(localAliases,128);
    const auto localFlat = independent_codegen::flatDefinitions(localProgram,10);
    assert(localFlat.find("var local_alias") == std::string::npos);
    assert(localFlat.find("var second") == std::string::npos);
    assert(localFlat.find(
        "tc_independent_field_10_cells[0] = U8 0x11") != std::string::npos);
    assert(localFlat.find(
        "tc_independent_field_10_cells[1] = U8 0x22") != std::string::npos);
    const auto scratch = std::string("tc_independent_alias_128_step_local_alias_1");
    assert(localProgram.declarations.find(
        "var " + scratch + " = array(<U8>, 4)") != std::string::npos);
    assert(localFlat.find(scratch + "_reset()") != std::string::npos);
    assert(localFlat.find(scratch + "[2] = U8 0x33") != std::string::npos);

    auto memberNameAlias = localAliases;
    memberNameAlias.source = R"(
type State Struct { cells: Arr[U8], }
def reset($state: State) None { state.cells = array(<U8>, 8) }
def step($state: State, a: U1, b: U1) None {
    var cells = state.cells
    state.cells[0] = U8 0x11
    cells[1] = U8 0x22
    if a == (U1 1) {
        var cells = U8 2
        state.cells[2] = cells
    }
    cells[3] = U8 0x33
}
def evaluate(state: State) U1 { return U1 0 }
)";
    const auto memberNameProgram = independent_simplex::parse(memberNameAlias,129);
    const auto memberNameFlat = independent_codegen::flatDefinitions(memberNameProgram,11);
    assert(memberNameFlat.find("tc_independent_field_11_cells[0] = U8 0x11") != std::string::npos);
    assert(memberNameFlat.find("tc_independent_field_11_cells[1] = U8 0x22") != std::string::npos);
    assert(memberNameFlat.find("tc_independent_field_11_cells[2] = cells") != std::string::npos);
    assert(memberNameFlat.find("tc_independent_field_11_cells[3] = U8 0x33") != std::string::npos);

    auto conditionalAlias = localAliases;
    for (const std::string rebind : {
            "if a == (U1 1) {\n        alias = array(<U8>, 4)\n    }",
            "if a == (U1 1) { alias = array(<U8>, 4) }"}) {
        conditionalAlias.source =
            "type State Struct { cells: Arr[U8], }\n"
            "def reset($state: State) None { state.cells = array(<U8>, 8) }\n"
            "def step($state: State, a: U1, b: U1) None {\n"
            "    var alias = state.cells\n    " + rebind +
            "\n    alias[0] = U8 7\n}\n"
            "def evaluate(state: State) U1 { return U1 0 }\n";
        try {
            independent_simplex::parse(conditionalAlias,130);
            assert(false && "conditional rebind must not be silently rewritten");
        } catch (const std::runtime_error& error) {
            const auto message = std::string(error.what());
            assert(message.find(conditionalAlias.sourcePath) != std::string::npos);
            assert(message.find("conditional rebind of local array alias 'alias'") != std::string::npos);
        }
    }

    std::string generatedHistory =
        "level_output.carry = U1 ((U1 vid256))\n"
        "store(Ptr output_history_pins + index_1 + 1, U64 level_output.carry)\n";
    independent_codegen::rewritePublishedLevelOutputs(generatedHistory);
    assert(generatedHistory.find(
        "store(Ptr output_history_pins + index_1 + 1, "
        "U64 (U1 load(<U64>, #SIMULATION_STATE + 256)))") != std::string::npos);
    std::string wideHistory =
        "level_output.sum = U8 ((U8 vid258))\n"
        "store(Ptr output_history_pins + index_0 + 1, U64 level_output.sum)\n";
    independent_codegen::rewritePublishedLevelOutputs(wideHistory);
    assert(wideHistory.find(
        "store(Ptr output_history_pins + index_0 + 1, "
        "U64 (U8 load(<U64>, #SIMULATION_STATE + 258)))") != std::string::npos);

    Registry registry;
    registry.verifySlot(125);
    registry.verifySlot(126);
    uint8_t kind=0;
    assert(registry.stage({{"test.components",10},"Alias",0,4},kind)==Registration::Ok);
    try {
        stageComponents(registry,definitions);
        assert(false);
    } catch (const std::runtime_error&) { }
    assert(registry.publish("test.components")==0 && registry.snapshot().empty());
    assert(registry.stage({{"test.alias",9},"Alias",0,4},kind)==Registration::Ok && kind==125);
    assert(registry.publish("test.alias")==1);
    assert(registry.find(kind)->definition.prototypeKind==4);

    std::cout << "Declarative schema, resource isolation and package registration passed\n";
}
