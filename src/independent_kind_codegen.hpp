#pragma once

#include "independent_kind_simplex.hpp"
#include "board_objects.hpp"
#include "../sdk/tc_game_model.h"
#include <array>
#include <atomic>
#include <functional>
#include <mutex>
#include <set>

namespace tc::independent_codegen {

inline constexpr char marker[] = "// tcmod independent simplex ";
inline constexpr char commitMarker[] = "// tcmod independent simplex commit ";
inline constexpr char commitEndMarker[] = "// tcmod independent simplex commit-end";
inline constexpr uint8_t dispatchKind = 0xff;

using Program = std::shared_ptr<const independent_simplex::Program>;
using Input = void(*)(TCNimString*, const void*, size_t, uint64_t, uint8_t, void*);
using Store = void(*)(const void*, uint64_t, size_t, const TCNimString*, const TCNimString*, void*);
using AddLine = void(*)(const TCNimString*, void*);
using WordWidth = int64_t(*)(uint8_t, uint16_t, int64_t);
inline Input input = nullptr;
inline Store store = nullptr;
inline AddLine addLine = nullptr;
inline WordWidth inputWidth = nullptr;
inline WordWidth outputWidth = nullptr;
inline void (*dealloc)(void*) = nullptr;
inline std::function<void(const std::string&)> log;
inline std::array<Program, 256> programs;
inline std::map<std::string,std::pair<unsigned,std::string>> publishedLevelOutputs;
inline std::map<std::string, Program> specializations;
inline std::mutex specializationMutex;

template<typename Resolve>
bool configure(const Resolve& resolve, const std::function<void(const std::string&)>& logger) {
    input = reinterpret_cast<Input>(resolve("input__modelZsimulationZcode95gen_u4257"));
    store = reinterpret_cast<Store>(resolve("store_output__modelZsimulationZcode95gen_u2219"));
    addLine = reinterpret_cast<AddLine>(resolve("add_line__modelZsimulationZcode95gen_u2129"));
    inputWidth = reinterpret_cast<WordWidth>(
        resolve("get_input_word_size__modelZboardZprototype95list_u4196"));
    outputWidth = reinterpret_cast<WordWidth>(
        resolve("get_output_word_size__modelZboardZprototype95list_u4353"));
    dealloc = reinterpret_cast<void(*)(void*)>(resolve("deallocShared"));
    log = logger;
    return input && store && addLine && inputWidth && outputWidth && dealloc;
}

inline void set(uint8_t kind, Program program) {
    {
        std::lock_guard<std::mutex> lock(specializationMutex);
        specializations.clear();
    }
    std::atomic_store(&programs[kind],std::move(program));
}

inline void beginCircuit() {
    publishedLevelOutputs.clear();
}

inline bool rewritePublishedLevelOutput(std::string& text) {
    if (text.find("level_output.")==text.npos) return false;
    const auto begins = text.find("level_output.");
    const auto nameBegin = begins + std::string("level_output.").size();
    const auto nameEnd = text.find_first_of(" )",nameBegin);
    if (nameEnd == text.npos) return false;
    const auto name = text.substr(nameBegin,nameEnd-nameBegin);

    const auto value = text.find(" = ",nameEnd);
    if (value != text.npos) {
        const auto vid = text.find("vid",value);
        const auto typeBegin = value + 3;
        const auto typeEnd = text.find(' ',typeBegin);
        if (vid != text.npos && typeEnd != text.npos) {
            unsigned slot = 0;
            const auto end = text.data()+text.size();
            const auto parsed = std::from_chars(text.data()+vid+3,end,slot);
            if (parsed.ec == std::errc())
                publishedLevelOutputs[name] = {slot,text.substr(typeBegin,typeEnd-typeBegin)};
        }
    }

    if (text.find("store(Ptr output_history_pins") == text.npos) return false;
    const auto published = publishedLevelOutputs.find(name);
    if (published == publishedLevelOutputs.end()) return false;
    const auto replace = text.find("U64 level_output."+name);
    if (replace == text.npos) return false;
    text.replace(replace,std::string("U64 level_output."+name).size(),
        "U64 ("+published->second.second+" load(<U64>, #SIMULATION_STATE + "+
        std::to_string(published->second.first)+"))");
    return true;
}

inline void rewritePublishedLevelOutputs(std::string& source) {
    beginCircuit();
    for (size_t begin = 0; begin < source.size();) {
        const auto end = source.find('\n',begin);
        const auto lineEnd = end == source.npos ? source.size() : end;
        std::string text = source.substr(begin,lineEnd-begin);
        if (rewritePublishedLevelOutput(text))
            source.replace(begin,lineEnd-begin,text);
        begin = end == source.npos ? source.size() : end+1;
    }
}

class Literal {
public:
    explicit Literal(const std::string& text) : payload_(sizeof(uint64_t) + text.size() + 1) {
        const uint64_t capacity = (uint64_t{1} << 62) | text.size();
        memcpy(payload_.data(), &capacity, sizeof(capacity));
        memcpy(payload_.data() + sizeof(capacity), text.c_str(), text.size() + 1);
        value = {text.size(),payload_.data()};
    }
    TCNimString value{};

private:
    std::vector<char> payload_;
};

inline std::string stateName(uint64_t index) {
    return "tc_independent_state_" + std::to_string(index);
}

inline void writeLine(const std::string& text, void* context) {
    const Literal line(text);
    addLine(&line.value,context);
}

inline std::string specializationKey(const independent_simplex::Program& base,
                                     const std::vector<uint8_t>& inputs,
                                     const std::vector<uint8_t>& outputs) {
    std::string key = base.typeModId + "\n" + std::to_string(base.typeLocalId) + "\ni";
    for (auto width : inputs) key += std::to_string(width) + ",";
    key += "\no";
    for (auto width : outputs) key += std::to_string(width) + ",";
    return key;
}

inline Program programForRecord(const Program& base,const unsigned char* record) {
    if (!base || (base->inputScales.empty() && base->outputScales.empty())) return base;
    const auto kind = record[0];
    const auto inputBase = static_cast<int64_t>(board_objects::readU64(record, 0xe0));
    const auto outputBase = static_cast<int64_t>(board_objects::readU64(record, 0xe8));
    if (inputBase < 1 || inputBase > 64 || outputBase < 1 || outputBase > 64)
        throw std::runtime_error("effective component width is outside 1..64");
    std::vector<uint8_t> inputs, outputs;
    inputs.reserve(base->inputWidths.size());
    outputs.reserve(base->outputWidths.size());
    for (size_t pin = 0; pin < base->inputWidths.size(); ++pin) {
        const auto scale = base->inputScales[pin];
        if (!scale) {
            inputs.push_back(base->inputWidths[pin]);
            continue;
        }
        const auto resolved = inputWidth(kind, static_cast<uint16_t>(pin), inputBase);
        if (resolved != static_cast<int64_t>(scale) * inputBase || resolved < 1 || resolved > 64)
            throw std::runtime_error("native input width does not match the declared variable marker");
        inputs.push_back(static_cast<uint8_t>(resolved));
    }
    for (size_t pin = 0; pin < base->outputWidths.size(); ++pin) {
        const auto scale = base->outputScales[pin];
        if (!scale) {
            outputs.push_back(base->outputWidths[pin]);
            continue;
        }
        const auto resolved = outputWidth(kind, static_cast<uint16_t>(pin), outputBase);
        if (resolved != static_cast<int64_t>(scale) * outputBase || resolved < 1 || resolved > 64)
            throw std::runtime_error("native output width does not match the declared variable marker");
        outputs.push_back(static_cast<uint8_t>(resolved));
    }
    const auto key = specializationKey(*base, inputs, outputs);
    {
        std::lock_guard<std::mutex> lock(specializationMutex);
        const auto found = specializations.find(key);
        if (found != specializations.end()) return found->second;
    }
    auto specialized = std::make_shared<const independent_simplex::Program>(
        base->specialize(inputs, outputs));
    {
        std::lock_guard<std::mutex> lock(specializationMutex);
        return specializations.emplace(key, specialized).first->second;
    }
}

inline std::string instanceMarker(uint8_t kind,uint64_t index,
                                  const independent_simplex::Program& program) {
    std::string text = std::string(marker) + std::to_string(kind) + " " +
        std::to_string(index) + " " + std::to_string(program.inputWidths.size());
    for (auto width : program.inputWidths) text += " " + std::to_string(width);
    text += " " + std::to_string(program.outputWidths.size());
    for (auto width : program.outputWidths) text += " " + std::to_string(width);
    return text;
}

struct MarkerSignature {
    uint8_t kind = 0;
    uint64_t index = 0;
    std::vector<uint8_t> inputs, outputs;
};

inline bool markerNumber(const char*& cursor,const char* end,uint64_t& value) {
    while (cursor != end && *cursor == ' ') ++cursor;
    const auto parsed = std::from_chars(cursor,end,value);
    if (parsed.ec != std::errc() || parsed.ptr == cursor) return false;
    cursor = parsed.ptr;
    return true;
}

inline bool parseInstanceMarker(const char*& cursor,const char* end,MarkerSignature& result) {
    uint64_t kind = 0,index = 0,inCount = 0,outCount = 0;
    if (!markerNumber(cursor,end,kind) || !markerNumber(cursor,end,index) ||
        !markerNumber(cursor,end,inCount) || kind > 255 || inCount > 32)
        return false;
    result.kind = static_cast<uint8_t>(kind);
    result.index = index;
    for (uint64_t pin = 0; pin < inCount; ++pin) {
        uint64_t width = 0;
        if (!markerNumber(cursor,end,width) || width < 1 || width > 64) return false;
        result.inputs.push_back(static_cast<uint8_t>(width));
    }
    if (!markerNumber(cursor,end,outCount) || outCount > 32) return false;
    for (uint64_t pin = 0; pin < outCount; ++pin) {
        uint64_t width = 0;
        if (!markerNumber(cursor,end,width) || width < 1 || width > 64) return false;
        result.outputs.push_back(static_cast<uint8_t>(width));
    }
    return true;
}

inline std::vector<std::string> bindInputs(const independent_simplex::Program& program,
                                           const unsigned char* record, void* context,
                                           uint32_t mask) {
    std::vector<std::string> arguments(program.inputWidths.size());
    for (size_t pin = 0; pin < program.inputWidths.size(); ++pin) {
        if (!(mask & (uint32_t{1} << pin))) continue;
        const auto width = program.inputWidths[pin];
        TCNimString operand{};
        input(&operand, record, pin, width, 0, context);
        struct OwnedString {
            TCNimString& string;
            ~OwnedString() {
                if (string.data && !(static_cast<const unsigned char*>(string.data)[7] & 0x40))
                    dealloc(string.data);
            }
        } owned{operand};
        if (!operand.data || !operand.length) throw std::runtime_error("game did not supply an input operand");
        arguments[pin] = independent_simplex::pinType(width) +
            " (" + std::string(static_cast<const char*>(operand.data) + 8, operand.length) + ")";
    }
    return arguments;
}

inline void emit(const unsigned char* record, void* context, uint64_t index) noexcept {
    try {
        const auto kind = record[0];
        const auto base = std::atomic_load(&programs[kind]);
        if (!base) throw std::runtime_error("missing prepared program");
        const auto program = programForRecord(base,record);
        const auto arguments = bindInputs(*program,record,context,
            program->stateful() ? program->immediateDependencies : ~uint32_t{0});
        if (!program->declarations.empty())
            writeLine(instanceMarker(kind,index,*program),context);
        const auto code = program->stateful()
            ? program->flatOutputs(index,arguments,"tc_independent_" + std::to_string(index))
            : program->outputs(arguments,"tc_independent_" + std::to_string(index));
        if (!code.setup.empty()) writeLine(code.setup,context);
        const Literal noDriveOverride("");
        for (size_t pin = 0; pin < code.values.size(); ++pin) {
            const Literal value(independent_simplex::pinType(program->outputWidths.at(pin)) +
                " (" + code.values[pin] + ")");
            store(record, index, pin, &value.value, &noDriveOverride.value, context);
        }
    } catch (const std::exception& error) {
        if (log) log(std::string("Independent kind code generation: ") + error.what());
        writeLine("tc_independent_generation_failed()",context);
    }
}

inline void emitSteps(const void* flatSequence, uint8_t mode, void* context) {
    if (mode || !flatSequence || !context || !input) return;
    uint64_t count = 0;
    const unsigned char* records = nullptr;
    memcpy(&count, flatSequence, sizeof(count));
    memcpy(&records, static_cast<const unsigned char*>(flatSequence) + 8, sizeof(records));
    if (!records || count > 1000000) return;
    bool emitted = false;
    for (uint64_t index = 0; index < count; ++index) {
        const auto* record = records + 8 + index * 0x238;
        if(record[0] < independent_kinds::kFirstKind) continue;
        const auto program = std::atomic_load(&programs[record[0]]);
        if (!program || !program->stateful()) continue;
        try {
            if (!emitted) {
                writeLine(commitMarker,context);
                emitted = true;
            }
            // The game's run emitter has materialized the entire cycle's net
            // values. injectDeclarations moves this block after the level's
            // output history is recorded, so this is the cycle commit.
            const auto operands = bindInputs(*program,record,context,~uint32_t{0});
            writeLine(std::string(commitMarker) + std::to_string(record[0]) + " " +
                std::to_string(index),context);
            writeLine(program->flatUpdate(index,operands),context);
        } catch (const std::exception& error) {
            if (log) log(program->origin + ": " + error.what());
            writeLine("tc_independent_generation_failed()",context);
        }
    }
    if (emitted) writeLine(commitEndMarker,context);
}

inline std::string functionBody(const std::string& declarations,const std::string& entry) {
    const auto signature = declarations.find("def " + entry + "(");
    if (signature == declarations.npos) throw std::runtime_error("missing function body: " + entry);
    const auto open = declarations.find('{',signature);
    if (open == declarations.npos) throw std::runtime_error("missing function brace: " + entry);
    unsigned depth = 1;
    for (size_t at = open + 1; at < declarations.size(); ++at) {
        if (declarations[at] == '{') ++depth;
        else if (declarations[at] == '}' && --depth == 0)
            return declarations.substr(open+1,at-open-1);
    }
    throw std::runtime_error("unterminated function body: " + entry);
}

inline std::string flatField(uint64_t index,const std::string& field) {
    return "tc_independent_field_" + std::to_string(index) + "_" + field;
}

inline std::string flattenStateBody(const independent_simplex::Program& program,
                                    const std::string& entry,const std::string& parameter,
                                    uint64_t index) {
    std::string body = functionBody(program.declarations,entry);
    const auto tokens = independent_simplex::tokenize(body);
    std::vector<std::pair<size_t,std::pair<size_t,std::string>>> replacements;
    for (size_t at = 0; at < tokens.size(); ++at) {
        if (tokens[at].text != parameter) continue;
        if (at + 2 >= tokens.size() || tokens[at+1].text != ".")
            throw std::runtime_error("State parameter must be accessed through fields in " + entry);
        const auto field = std::string(tokens[at+2].text);
        const auto found = std::find_if(program.stateFields.begin(),program.stateFields.end(),
            [&](const auto& value) { return value.name == field; });
        if (found == program.stateFields.end())
            throw std::runtime_error("unknown State field " + field + " in " + entry);
        replacements.push_back({tokens[at].offset,
            {tokens[at+2].offset+tokens[at+2].text.size(),flatField(index,field)}});
    }
    for (auto it = replacements.rbegin(); it != replacements.rend(); ++it)
        body.replace(it->first,it->second.first-it->first,it->second.second);
    return body;
}

inline std::string flatDefinitions(const independent_simplex::Program& program,uint64_t index) {
    std::string text;
    for (const auto& field : program.stateFields)
        text += "var " + flatField(index,field.name) + " = " + field.initializer + "\n";

    text += "def tc_independent_reset_" + std::to_string(index) + "() None {" +
        flattenStateBody(program,program.resetEntry,program.resetParameter,index) + "}\n";

    text += "def tc_independent_step_" + std::to_string(index) + "(";
    for (size_t pin = 0; pin < program.stepInputNames.size(); ++pin) {
        if (pin) text += ", ";
        text += program.stepInputNames[pin] + ": " +
            independent_simplex::pinType(program.inputWidths.at(pin));
    }
    text += ") None {" +
        flattenStateBody(program,program.stepEntry,program.stepParameter,index) + "}\n";

    if (!program.outputEntries.empty()) {
        for (size_t output = 0; output < program.outputEntries.size(); ++output) {
            const auto& evaluation = program.outputEntries[output];
            text += "def " + independent_simplex::Program::flatEval(index,output,true) + "(";
            for (size_t pin = 0; pin < evaluation.pins.size(); ++pin) {
                if (pin) text += ", ";
                const auto input = evaluation.pins[pin];
                text += evaluation.inputNames.at(pin) + ": " +
                    independent_simplex::pinType(program.inputWidths.at(input));
            }
            text += ") " + evaluation.resultType + " {" +
                flattenStateBody(program,evaluation.entry,evaluation.stateParameter,index) + "}\n";
        }
    } else {
        const auto& evaluation = program.stateEvaluation;
        text += "def " + independent_simplex::Program::flatEval(index,0,false) + "(";
        for (size_t pin = 0; pin < evaluation.pins.size(); ++pin) {
            if (pin) text += ", ";
            const auto input = evaluation.pins[pin];
            text += evaluation.inputNames.at(pin) + ": " +
                independent_simplex::pinType(program.inputWidths.at(input));
        }
        text += ") " + evaluation.resultType + " {" +
            flattenStateBody(program,evaluation.entry,evaluation.stateParameter,index) + "}\n";
    }
    return text;
}

inline bool injectDeclarations(std::string& source) {
    std::set<std::string> used;
    std::map<uint64_t,Program> instances;
    std::string declarations;
    for (size_t at = 0; (at = source.find(marker, at)) != source.npos;) {
        at += sizeof(marker) - 1;
        const auto* first = source.data() + at;
        const auto* end = source.data() + source.size();
        if (static_cast<size_t>(end-first) >= std::strlen("commit ") &&
            std::memcmp(first,"commit ",std::strlen("commit ")) == 0) continue;
        MarkerSignature signature;
        auto cursor = first;
        if (!parseInstanceMarker(cursor,end,signature)) continue;
        const auto base = std::atomic_load(&programs[signature.kind]);
        if (!base) continue;
        const auto program = std::make_shared<independent_simplex::Program>(
            base->specialize(signature.inputs,signature.outputs));
        if (used.insert(program->entry).second)
            declarations += "// " + program->origin + "\n" + program->declarations + "\n";
        if (program->stateful()) instances.emplace(signature.index,program);
    }
    if (declarations.empty()) return false;
    std::string resets;
    for (const auto& [index, program] : instances) {
        declarations += flatDefinitions(*program,index) + "\n";
        resets += "\n    tc_independent_reset_" + std::to_string(index) + "()";
    }
    const auto commit = source.find(commitMarker);
    const auto commitEnd = source.find(commitEndMarker,commit == source.npos ? 0 : commit);
    if (commit != source.npos && commitEnd != source.npos) {
        const auto start = source.rfind('\n',commit);
        const auto blockStart = start == source.npos ? 0 : start + 1;
        const auto end = source.find('\n',commitEnd);
        const auto blockEnd = end == source.npos ? source.size() : end + 1;
        const auto block = source.substr(blockStart,blockEnd-blockStart);
        source.erase(blockStart,blockEnd-blockStart);

        constexpr std::string_view cycleStep = "cycle += 1";
        auto insertion = source.find(cycleStep);
        if (insertion == source.npos) {
            source.insert(0,block);
        } else {
            const auto lineStart = source.rfind('\n',insertion);
            insertion = lineStart == source.npos ? 0 : lineStart + 1;
            source.insert(insertion,block);
        }
    } else if (commit != source.npos || commitEnd != source.npos) {
        throw std::runtime_error("incomplete independent state commit block");
    }
    if (!resets.empty()) {
        constexpr std::string_view reset = "def reset_sim() None {";
        const auto at = source.find(reset);
        if (at != source.npos) source.insert(at + reset.size(), resets);
    }
    source.insert(0, declarations);
    return true;
}

using Ready = bool(*)(uint64_t, const unsigned char*);
inline Ready originalReady = nullptr;

inline uint64_t word(const unsigned char* source, size_t offset) {
    uint64_t value = 0;
    memcpy(&value,source+offset,sizeof(value));
    return value;
}

inline bool ready(uint64_t index,const unsigned char* preorder) {
    const auto* records = reinterpret_cast<const unsigned char*>(word(preorder,0x68));
    if (!records || index >= word(preorder,0x60))
        return originalReady(index,preorder);
    const auto* record = records + 8 + index * 0x238;
    if (record[0] < independent_kinds::kFirstKind || record[0x20])
        return originalReady(index,preorder);
    const auto program = std::atomic_load(&programs[record[0]]);
    if (!program || !program->stateful()) return originalReady(index,preorder);
    const auto mask = program->immediateDependencies;
    if (!mask) return true;

    // Each preorder node has one sequence of nets, indexed by input pin.
    // A selected net is ready once the original producer count reaches the
    // net's expected drivers. Step-only inputs do not enter this test.
    if (index >= word(preorder,0x108)) return originalReady(index,preorder);
    const auto* entries = reinterpret_cast<const unsigned char*>(word(preorder,0x110));
    const auto* entry = entries + 8 + index * 16;
    const auto* nets = reinterpret_cast<const unsigned char*>(word(entry,8));
    const auto* counts = reinterpret_cast<const unsigned char*>(word(preorder,0x120));
    const auto* descriptors = reinterpret_cast<const unsigned char*>(word(preorder,0x130));
    if (!nets || !counts || !descriptors) return originalReady(index,preorder);
    for (size_t pin = 0; pin < program->inputWidths.size(); ++pin) {
        if (!(mask & (uint32_t{1} << pin))) continue;
        if (pin >= word(entry,0)) return originalReady(index,preorder);
        const auto net = word(nets,8+pin*8);
        if (net >= word(preorder,0x118) || net >= word(preorder,0x128))
            return originalReady(index,preorder);
        int16_t drivers = 0;
        memcpy(&drivers,descriptors + 8 + net*64 + 0x10,sizeof(drivers));
        if (static_cast<int64_t>(word(counts,8+net*8)) < drivers) return false;
    }
    return true;
}

} // namespace tc::independent_codegen
