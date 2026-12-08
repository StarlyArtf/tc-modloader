#pragma once

#include "declarative_component_definition.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <map>
#include <regex>
#include <stdexcept>
#include <string_view>

namespace tc::independent_simplex {

struct Token {
    size_t offset;
    std::string_view text;
};

inline bool identifierStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
inline bool digit(char c) { return c >= '0' && c <= '9'; }
inline bool identifierChar(char c) { return identifierStart(c) || digit(c); }

inline std::vector<Token> tokenize(std::string_view source) {
    std::vector<Token> result;
    for (size_t i = 0; i < source.size();) {
        const size_t start = i;
        const char c = source[i++];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '/' && i < source.size() && source[i] == '/') {
            i = source.find('\n', i);
            if (i == source.npos) break;
            continue;
        }
        if (c == '"' || c == '\'') {
            while (i < source.size() && source[i] != c) {
                if (source[i++] == '\\' && i < source.size()) ++i;
            }
            if (i == source.size()) throw std::runtime_error("unterminated string literal");
            ++i;
        } else if (identifierChar(c)) {
            while (i < source.size() && identifierChar(source[i])) ++i;
        }
        result.push_back({start, source.substr(start, i - start)});
    }
    return result;
}

struct PortExpression {
    std::string source;
    struct Reference { size_t offset, length; unsigned pin; };
    std::vector<Reference> inputs;

    std::string bind(const std::vector<std::string>& arguments) const {
        std::string result;
        size_t cursor = 0;
        for (const auto& [offset, length, pin] : inputs) {
            result.append(source, cursor, offset - cursor);
            result += "(" + arguments.at(pin) + ")";
            cursor = offset + length;
        }
        result.append(source, cursor);
        return result;
    }
};

struct OutputCode {
    std::string setup;
    std::vector<std::string> values;
};

struct Evaluation {
    std::string entry;
    std::vector<size_t> pins;
    std::vector<std::string> inputNames;
    std::string stateParameter;
    std::string resultType;
};

inline std::string pinType(uint8_t bits) {
    return "U" + std::to_string(bits);
}

inline std::string templateType(uint8_t scale) {
    if (scale != 1 && scale != 2)
        throw std::runtime_error("dynamic template scale must be 1 or 2");
    return "TemplateU" + std::to_string(scale);
}

struct Program {
    struct StateField {
        std::string name,type,initializer;
    };
    std::string declarations;
    std::string entry;
    std::vector<PortExpression> expressions;
    size_t outputCount = 0;
    std::string origin;
    std::vector<uint8_t> inputWidths, outputWidths;
    std::vector<uint8_t> inputScales, outputScales;
    std::string typeModId;
    uint64_t typeLocalId = 0;
    std::string functionPrefix, typePrefix, returnType;
    std::string stateInitializer, resetEntry, stepEntry;
    std::string resetParameter, stepParameter;
    std::vector<std::string> stepInputNames;
    std::vector<StateField> stateFields;
    Evaluation stateEvaluation;
    std::vector<Evaluation> outputEntries;
    uint32_t immediateDependencies = 0;

    bool stateful() const { return !stateInitializer.empty(); }

    static std::string call(const std::string& entry, const std::vector<std::string>& arguments) {
        std::string text = entry + "(";
        for (size_t i = 0; i < arguments.size(); ++i) {
            if (i) text += ", ";
            text += arguments[i];
        }
        return text + ")";
    }

    std::string evaluate(const Evaluation& entry, const std::vector<std::string>& arguments,
                         const std::string& state) const {
        std::vector<std::string> selected{state};
        for (const auto pin : entry.pins) selected.push_back(arguments.at(pin));
        return call(entry.entry,selected);
    }

    std::string update(const std::string& state, const std::vector<std::string>& arguments) const {
        std::vector<std::string> all{"$" + state};
        all.insert(all.end(),arguments.begin(),arguments.end());
        return call(stepEntry,all);
    }

    OutputCode outputs(const std::vector<std::string>& arguments, const std::string& local,
                       const std::string& state = {}) const {
        OutputCode code;
        if (!outputEntries.empty()) {
            for (const auto& output : outputEntries) code.values.push_back(evaluate(output,arguments,state));
            return code;
        }
        if (entry.empty()) {
            for (const auto& expression : expressions) code.values.push_back(expression.bind(arguments));
            return code;
        }
        code.setup = "let " + local + " = " +
            (stateful() ? evaluate(stateEvaluation,arguments,state) : call(entry,arguments)) + "\n";
        for (size_t pin = 0; pin < outputCount; ++pin)
            code.values.push_back(outputCount == 1 ? local : local + ".out" + std::to_string(pin));
        return code;
    }

    static std::string flatEval(uint64_t index,size_t pin,bool multiple) {
        return "tc_independent_eval_" + (multiple ? std::to_string(pin) + "_" : std::string{}) +
            std::to_string(index);
    }

    Program specialize(const std::vector<uint8_t>& inputs,
                       const std::vector<uint8_t>& outputs) const {
        if (inputs.size() != inputWidths.size() || outputs.size() != outputWidths.size())
            throw std::runtime_error("effective width count does not match the program signature");
        const auto valid = [](uint8_t width) { return width >= 1 && width <= 64; };
        if (!std::all_of(inputs.begin(), inputs.end(), valid) ||
            !std::all_of(outputs.begin(), outputs.end(), valid))
            throw std::runtime_error("effective width is outside 1..64");

        bool anyDynamic = false;
        uint8_t base = 0;
        const auto baseFrom = [&](uint8_t scale, uint8_t width) {
            if (!scale) return;
            if (width % scale) throw std::runtime_error("dynamic width is not a multiple of its marker scale");
            const auto candidate = static_cast<uint8_t>(width / scale);
            if (base && candidate != base) throw std::runtime_error("dynamic pins disagree on their base width");
            base = candidate;
        };
        for (size_t pin = 0; pin < inputs.size(); ++pin) {
            anyDynamic = anyDynamic || inputScales[pin] != 0;
            baseFrom(inputScales[pin], inputs[pin]);
            if (!inputScales[pin] && inputs[pin] != inputWidths[pin])
                throw std::runtime_error("fixed input width was overridden");
        }
        for (size_t pin = 0; pin < outputs.size(); ++pin) {
            anyDynamic = anyDynamic || outputScales[pin] != 0;
            baseFrom(outputScales[pin], outputs[pin]);
            if (!outputScales[pin] && outputs[pin] != outputWidths[pin])
                throw std::runtime_error("fixed output width was overridden");
        }
        if (!anyDynamic) return *this;

        std::string suffix = "_w";
        for (auto width : inputs) suffix += std::to_string(width) + "_";
        suffix += "o";
        for (auto width : outputs) suffix += std::to_string(width) + "_";

        struct Replacement { size_t begin, end; std::string text; };
        std::vector<Replacement> replacements;
        const auto tokens = tokenize(declarations);
        for (const auto& token : tokens) {
            const auto name = std::string(token.text);
            if ((!functionPrefix.empty() && name.rfind(functionPrefix,0) == 0) ||
                (!typePrefix.empty() && name.rfind(typePrefix,0) == 0)) {
                replacements.push_back({token.offset,token.offset+token.text.size(),name+suffix});
            }
            if (token.text == "BASE_BITS")
                replacements.push_back({token.offset,token.offset+token.text.size(),std::to_string(base)});
        }

        const auto entryAt = std::find_if(tokens.begin(),tokens.end(),[&](const Token& token) {
            return token.text == entry;
        });
        if (entryAt == tokens.end()) throw std::runtime_error("specialization cannot find evaluate signature");
        size_t at = static_cast<size_t>(entryAt - tokens.begin());
        while (at < tokens.size() && tokens[at].text != "(") ++at;
        if (at == tokens.size()) throw std::runtime_error("specialization found an incomplete evaluate signature");
        ++at;
        size_t pin = 0;
        while (at < tokens.size() && tokens[at].text != ")") {
            if (tokens[at].text == ":") {
                if (++at >= tokens.size() || pin >= inputs.size())
                    throw std::runtime_error("specialization parameter list does not match inputs");
                if (inputScales[pin]) {
                    const auto expected = templateType(inputScales[pin]);
                    if (tokens[at].text != expected)
                        throw std::runtime_error("dynamic input " + std::to_string(pin) +
                            " must use " + expected + " in evaluate");
                    replacements.push_back({tokens[at].offset,tokens[at].offset+tokens[at].text.size(),
                                            pinType(inputs[pin])});
                }
                ++pin;
            }
            ++at;
        }
        if (pin != inputs.size()) throw std::runtime_error("specialization parameter count mismatch");
        ++at;
        if (outputCount == 1) {
            if (at >= tokens.size()) throw std::runtime_error("specialization has no result type");
            if (outputScales[0]) {
                const auto expected = templateType(outputScales[0]);
                if (tokens[at].text != expected)
                    throw std::runtime_error("dynamic result must use " + expected + " in evaluate");
                replacements.push_back({tokens[at].offset,tokens[at].offset+tokens[at].text.size(),
                                        pinType(outputs[0])});
            }
        } else {
            const auto typeAt = std::find_if(tokens.begin(),tokens.end(),[&](const Token& token) {
                return token.text == returnType;
            });
            if (typeAt == tokens.end()) throw std::runtime_error("specialization cannot find output struct");
            size_t cursor = static_cast<size_t>(typeAt - tokens.begin());
            for (size_t output = 0; output < outputs.size(); ++output) {
                const auto field = "out" + std::to_string(output);
                const auto fieldAt = std::find_if(tokens.begin()+cursor,tokens.end(),
                    [&](const Token& token) { return token.text == field; });
                if (fieldAt == tokens.end()) throw std::runtime_error("specialization cannot find " + field);
                cursor = static_cast<size_t>(fieldAt - tokens.begin());
                while (cursor < tokens.size() && tokens[cursor].text != ":") ++cursor;
                if (++cursor >= tokens.size()) throw std::runtime_error("specialization has no field type for " + field);
                if (outputScales[output]) {
                    const auto expected = templateType(outputScales[output]);
                    if (tokens[cursor].text != expected)
                        throw std::runtime_error("dynamic output " + std::to_string(output) +
                            " must use " + expected + " in its result struct");
                    replacements.push_back({tokens[cursor].offset,tokens[cursor].offset+tokens[cursor].text.size(),
                                            pinType(outputs[output])});
                }
            }
        }
        std::sort(replacements.begin(),replacements.end(),
            [](const Replacement& left,const Replacement& right) { return left.begin > right.begin; });
        std::string text = declarations;
        size_t previous = text.size();
        for (const auto& replacement : replacements) {
            if (replacement.end > previous || replacement.begin > replacement.end)
                throw std::runtime_error("specialization replacement ranges overlap");
            text.replace(replacement.begin,replacement.end-replacement.begin,replacement.text);
            previous = replacement.begin;
        }

        Program result = *this;
        result.declarations = std::move(text);
        result.inputWidths = inputs;
        result.outputWidths = outputs;
        result.entry += suffix;
        if (!result.stateEvaluation.entry.empty()) result.stateEvaluation.entry += suffix;
        for (auto& evaluation : result.outputEntries) evaluation.entry += suffix;
        result.origin += " [" + std::to_string(base) + " base]";
        return result;
    }

    std::string flatUpdate(uint64_t index,const std::vector<std::string>& arguments) const {
        return call("tc_independent_step_"+std::to_string(index),arguments);
    }

    OutputCode flatOutputs(uint64_t index,const std::vector<std::string>& arguments,
                           const std::string& local) const {
        OutputCode code;
        if (!outputEntries.empty()) {
            for (size_t pin = 0; pin < outputEntries.size(); ++pin) {
                std::vector<std::string> selected;
                for (const auto input : outputEntries[pin].pins)
                    selected.push_back(arguments.at(input));
                code.values.push_back(call(flatEval(index,pin,true),selected));
            }
            return code;
        }
        std::vector<std::string> selected;
        for (const auto input : stateEvaluation.pins) selected.push_back(arguments.at(input));
        code.setup = "let " + local + " = " + call(flatEval(index,0,false),selected) + "\n";
        for (size_t pin = 0; pin < outputCount; ++pin)
            code.values.push_back(outputCount == 1 ? local : local + ".out"+std::to_string(pin));
        return code;
    }
};

class SourceParser {
public:
    explicit SourceParser(std::string_view source) : source_(source), tokens_(tokenize(source)) {}

    Program parse(const DeclarativeComponent& component, uint8_t kind) {
        Program program;
        program.outputCount = component.outputs.size();
        while (!peek().empty()) {
            if (take("type")) readType();
            else if (take("def")) readFunction();
            else fail("expected a top-level type or function");
        }

        const auto functionPrefix = "tc_kind" + std::to_string(kind) + "_";
        const auto typePrefix = "TcKind" + std::to_string(kind) + "Type";
        const bool stateful = types_.count("State") || functions_.count("reset") || functions_.count("step");
        if (stateful) {
            if (std::any_of(component.inputs.begin(),component.inputs.end(),
                    [](const DeclarativePin& pin) { return pin.variable(); }) ||
                std::any_of(component.outputs.begin(),component.outputs.end(),
                    [](const DeclarativePin& pin) { return pin.variable(); }))
                fail("dynamic width is not supported for stateful components in P2");
            const auto& reset = requireFunction("reset");
            if (reset.result != "None" || reset.inputs != std::vector<std::string>{"$State"})
                fail("reset must take $state: State and return None");
            const auto& step = requireFunction("step");
            if (step.result != "None" || step.inputs.empty() || step.inputs[0] != "$State")
                fail("step must take $state: State and return None");
            checkPositional(step,1,component,"step");
            if (!types_.count("State") || types_.at("State").empty())
                fail("State must be a nonempty struct");
            program.stateInitializer = defaultValue("State",typePrefix,0);
            program.resetEntry = functionPrefix + "reset";
            program.stepEntry = functionPrefix + "step";
            program.resetParameter = reset.names.front();
            program.stepParameter = step.names.front();
            program.stepInputNames.assign(step.names.begin()+1,step.names.end());
            for (const auto& [name,type] : types_.at("State")) {
                auto initializer = fixedArrayInitializer(reset,name,type);
                if (initializer.empty()) initializer = defaultValue(type,typePrefix,0);
                program.stateFields.push_back({name,type,std::move(initializer)});
            }
        }

        if (functions_.count("evaluate")) {
            const auto& signature = requireFunction("evaluate");
            validateOutputs(signature,component);
            program.entry = functionPrefix + "evaluate";
            if (stateful) {
                program.stateEvaluation = readEvaluation("evaluate",signature,component,functionPrefix,
                                                         typePrefix);
            } else {
                checkPositional(signature,0,component,"evaluate");
            }
        } else if (stateful) {
            for (size_t pin = 0; pin < component.outputs.size(); ++pin) {
                const auto name = "evaluate_out" + std::to_string(pin);
                const auto& signature = requireFunction(name);
                if (signature.result != pinType(component.outputs[pin].template_bits()))
                    fail(name + " must return " + pinType(component.outputs[pin].template_bits()));
                program.outputEntries.push_back(readEvaluation(name,signature,component,functionPrefix,
                                                               typePrefix));
            }
        } else {
            fail("missing evaluate");
        }
        for (const auto& [name, signature] : functions_) {
            if (name.find("evaluate_out") != 0) continue;
            bool used = false;
            for (const auto& evaluation : program.outputEntries)
                used = used || evaluation.entry == functionPrefix + name;
            if (!used) fail("unexpected entry " + name);
        }
        for (const auto& evaluation : program.outputEntries)
            for (auto pin : evaluation.pins) program.immediateDependencies |= uint32_t{1} << pin;
        for (auto pin : program.stateEvaluation.pins) program.immediateDependencies |= uint32_t{1} << pin;

        size_t cursor = 0;
        for (size_t i = 0; i < tokens_.size(); ++i) {
            const auto& token = tokens_[i];
            if (token.text == "import" || token.text == "extern" || token.text == "include")
                fail("import and external declarations are unsupported");
            const auto previous = i ? tokens_[i - 1].text : std::string_view{};
            const auto next = i + 1 < tokens_.size() ? tokens_[i + 1].text : std::string_view{};
            if (previous == "." && !token.text.empty() &&
                (token.text.front() == '\'' || token.text.front() == '"'))
                fail("external calls are unsupported");
            const bool type = types_.count(token.text) && previous != "." && next != ":";
            const bool call = functions_.count(token.text) && previous != "." && next == "(";
            if (!type && !call) continue;
            program.declarations.append(source_, cursor, token.offset - cursor);
            program.declarations += type ? typePrefix : functionPrefix;
            program.declarations += token.text;
            cursor = token.offset + token.text.size();
        }
        program.declarations.append(source_, cursor);
        program.declarations = normalizeLocalArrayAliases(
            std::move(program.declarations), functionPrefix, kind);
        program.functionPrefix = functionPrefix;
        program.typePrefix = typePrefix;
        const auto evaluate = functions_.find("evaluate");
        if (evaluate != functions_.end())
            program.returnType = types_.count(evaluate->second.result)
                ? typePrefix + evaluate->second.result : evaluate->second.result;
        return program;
    }

private:
    struct Function {
        std::vector<std::string> inputs;
        std::vector<std::string> names;
        std::string result;
        size_t bodyBegin = 0, bodyEnd = 0;
    };

    std::string_view source_;
    std::vector<Token> tokens_;
    size_t pos_ = 0;
    std::map<std::string, std::map<std::string, std::string>, std::less<>> types_;
    std::map<std::string, Function, std::less<>> functions_;

    struct AliasBinding {
        std::string type;
        std::string target;
        bool parameter = false;
    };

    static std::string trim(std::string value) {
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())))
            value.erase(value.begin());
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())))
            value.pop_back();
        return value;
    }

    static std::string indentOf(const std::string& line) {
        return line.substr(0,line.find_first_not_of(" \t"));
    }

    const AliasBinding* findAlias(
        const std::vector<std::map<std::string,AliasBinding>>& scopes,
        const std::string& name) const {
        for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope) {
            const auto found = scope->find(name);
            if (found != scope->end()) return &found->second;
        }
        return nullptr;
    }

    std::string replaceAliases(
        const std::string& text,
        const std::vector<std::map<std::string,AliasBinding>>& scopes) const {
        std::vector<std::pair<size_t,std::pair<size_t,std::string>>> replacements;
        const auto tokens = tokenize(text);
        for (size_t index = 0; index < tokens.size(); ++index) {
            const auto& token = tokens[index];
            const auto previous = index ? tokens[index-1].text : std::string_view{};
            const auto following = index+1 < tokens.size() ? tokens[index+1].text : std::string_view{};
            if (previous == "." || previous == "var" || previous == "let" || following == ":")
                continue;
            if (!token.text.empty() && !identifierStart(token.text.front())) continue;
            const auto binding = findAlias(scopes,std::string(token.text));
            if (!binding || binding->target == token.text) continue;
            if (following == "=" && (index+2 == tokens.size() || tokens[index+2].text != "="))
                fail("conditional rebind of local array alias '" + std::string(token.text) +
                     "' or unsupported assignment form");
            replacements.push_back({token.offset,{token.offset+token.text.size(),binding->target}});
        }
        std::string result = text;
        for (auto it = replacements.rbegin(); it != replacements.rend(); ++it)
            result.replace(it->first,it->second.first-it->first,it->second.second);
        return result;
    }

    std::string arrayElementType(const std::string& type) const {
        if (type.rfind("Arr[",0) != 0 || type.back() != ']') return {};
        return type.substr(4,type.size()-5);
    }

    std::string arrayTypeFromInitializer(const std::string& expression) const {
        const std::regex pattern(R"(array\s*\(\s*<([^>]+)>)");
        std::smatch match;
        if (!std::regex_search(expression,match,pattern)) return {};
        return "Arr[" + match[1].str() + "]";
    }

    static bool arrayCapacityFromInitializer(const std::string& expression,unsigned& capacity) {
        const std::regex pattern(
            R"(^\s*array\s*\(\s*<[^>]+>\s*,\s*([0-9][0-9_]*)\s*\)\s*$)");
        std::smatch match;
        if (!std::regex_match(expression,match,pattern)) return false;
        auto digits = match[1].str();
        digits.erase(std::remove(digits.begin(),digits.end(),'_'),digits.end());
        const auto parsed = std::from_chars(digits.data(),digits.data()+digits.size(),capacity);
        return parsed.ec == std::errc() && parsed.ptr == digits.data()+digits.size();
    }

    std::string fixedArrayInitializer(const Function& reset, const std::string& field,
                                      const std::string& type) const {
        const auto element = arrayElementType(type);
        if (element.empty()) return {};
        const auto& state = reset.names.front();
        std::string initializer;
        unsigned depth = 0;
        for (size_t at = reset.bodyBegin; at + 3 < reset.bodyEnd; ++at) {
            const auto token = tokens_[at].text;
            if (token == "{") ++depth;
            if (token == "}") --depth;
            if (token != state || tokens_[at+1].text != "." ||
                tokens_[at+2].text != field || tokens_[at+3].text != "=") continue;
            if (depth || !initializer.empty() || at + 11 >= reset.bodyEnd ||
                tokens_[at+4].text != "array" || tokens_[at+5].text != "(" ||
                tokens_[at+6].text != "<" || tokens_[at+7].text != element ||
                tokens_[at+8].text != ">" || tokens_[at+9].text != "," ||
                tokens_[at+11].text != ")") return {};
            const auto begin = tokens_[at+4].offset;
            const auto end = tokens_[at+11].offset + 1;
            unsigned capacity = 0;
            if (!arrayCapacityFromInitializer(std::string(source_.substr(begin,end-begin)),capacity))
                return {};
            // The pinned compiler uses the global declaration's length for len().
            initializer = "array(<" + element + ">, " + std::to_string(capacity) + ")";
        }
        return initializer;
    }

    std::string inferArrayType(
        const std::string& expression,const Function& function,
        const std::vector<std::map<std::string,AliasBinding>>& scopes) const {
        std::string stateParameter;
        std::map<std::string,std::string> parameters;
        for (size_t index = 0; index < function.inputs.size(); ++index) {
            auto type = function.inputs[index];
            if (!type.empty() && type.front() == '$') type.erase(type.begin());
            parameters[function.names[index]] = type;
            if (type == "State") stateParameter = function.names[index];
        }

        const auto tokens = tokenize(expression);
        if (tokens.size() == 1) {
            const auto name = std::string(tokens[0].text);
            if (const auto alias = findAlias(scopes,name)) return alias->type;
            const auto parameter = parameters.find(name);
            if (parameter != parameters.end()) return parameter->second;
        }
        if (tokens.size() == 3 && tokens[0].text == stateParameter && tokens[1].text == ".") {
            const auto state = types_.find("State");
            if (state != types_.end()) {
                const auto field = state->second.find(std::string(tokens[2].text));
                if (field != state->second.end()) return field->second;
            }
        }
        return arrayTypeFromInitializer(expression);
    }

    std::string normalizeLocalArrayAliases(
        std::string text,const std::string& functionPrefix,uint8_t kind) {
        struct FunctionRange {
            std::string name;
            size_t bodyBegin;
            size_t bodyEnd;
        };
        std::vector<FunctionRange> ranges;
        for (const auto& [name, function] : functions_) {
            const auto signature = text.find("def " + functionPrefix + name + "(");
            if (signature == std::string::npos) continue;
            const auto open = text.find('{',signature);
            if (open == std::string::npos) continue;
            unsigned depth = 1;
            for (size_t at = open + 1; at < text.size(); ++at) {
                if (text[at] == '{') ++depth;
                else if (text[at] == '}' && --depth == 0) {
                    ranges.push_back({name,open+1,at});
                    break;
                }
            }
        }
        std::sort(ranges.begin(),ranges.end(),
            [](const FunctionRange& left, const FunctionRange& right) {
                return left.bodyBegin > right.bodyBegin;
            });

        std::vector<std::string> scratchDeclarations;
        for (auto range = ranges.begin(); range != ranges.end(); ++range) {
            if (range->bodyBegin > range->bodyEnd || range->bodyEnd > text.size())
                throw std::runtime_error("local alias rewrite range is inconsistent for " +
                    range->name + " (" + std::to_string(range->bodyBegin) + ".." +
                    std::to_string(range->bodyEnd) + " in " +
                    std::to_string(text.size()) + ")");
            const auto& function = functions_.at(range->name);
            std::vector<std::map<std::string,AliasBinding>> scopes(1);
            for (size_t index = 0; index < function.inputs.size(); ++index) {
                auto type = function.inputs[index];
                if (!type.empty() && type.front() == '$') type.erase(type.begin());
                if (!arrayElementType(type).empty())
                    scopes.front()[function.names[index]] = {type,function.names[index],true};
            }

            std::map<std::string,unsigned> scratchVersions;
            std::string body = text.substr(range->bodyBegin,range->bodyEnd-range->bodyBegin);
            std::string normalized;
            size_t begin = 0;
            while (begin < body.size()) {
                const auto end = body.find('\n',begin);
                const auto lineEnd = end == std::string::npos ? body.size() : end;
                std::string line = body.substr(begin,lineEnd-begin);
                const auto lineTokens = tokenize(line);
                size_t first = 0;
                while (first < lineTokens.size() && lineTokens[first].text == "}") {
                    if (scopes.size() > 1) scopes.pop_back();
                    ++first;
                }

                static const std::regex declaration(
                    R"(^\s*(?:var|let)\s+([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(.*?)\s*$)");
                static const std::regex assignment(
                    R"(^\s*([A-Za-z_][A-Za-z0-9_]*)\s*=(?!=)\s*(.*?)\s*$)");
                std::smatch match;
                std::string aliasName;
                std::string expression;
                const bool declaresLocal = std::regex_match(line,match,declaration);
                if (declaresLocal || std::regex_match(line,match,assignment)) {
                    aliasName = match[1].str();
                    expression = match[2].str();
                }

                const auto binding = findAlias(scopes,aliasName);
                // Assignments to array parameters are part of the original Simplex function.
                const bool assignsParameter = !declaresLocal && binding && binding->parameter;
                if (!declaresLocal && binding && !binding->parameter && !binding->type.empty() &&
                    !scopes.back().count(aliasName))
                    fail("conditional rebind of local array alias '" + aliasName + "'");
                std::string type = inferArrayType(expression,function,scopes);
                if (!assignsParameter && !aliasName.empty() && !arrayElementType(type).empty()) {
                    const auto resolved = trim(replaceAliases(expression,scopes));
                    const auto resolvedTokens = tokenize(resolved);
                    const bool simpleTarget = resolved.find("array(") == std::string::npos &&
                        resolved.find("clone(") == std::string::npos &&
                        (resolvedTokens.size() == 1 || resolvedTokens.size() == 3);
                    const auto indent = indentOf(line);
                    if (simpleTarget) {
                        scopes.back()[aliasName] = {type,resolved};
                        normalized += "\n";
                    } else {
                        unsigned capacity = 0;
                        if (!arrayCapacityFromInitializer(resolved,capacity))
                            fail("local array alias '" + aliasName +
                                "' reallocates to a non-literal capacity; fixed capacity is required");
                        const auto version = ++scratchVersions[aliasName];
                        const auto scratch = "tc_independent_alias_" + std::to_string(kind) + "_" +
                            range->name + "_" + aliasName + "_" + std::to_string(version);
                        const auto reset = scratch + "_reset";
                        scratchDeclarations.push_back(
                            "var " + scratch + " = array(<" + arrayElementType(type) + ">, " +
                            std::to_string(capacity) + ")\n");
                        scratchDeclarations.push_back(
                            "def " + reset + "() None {\n"
                            "    var index = 0\n"
                            "    while index < " + std::to_string(capacity) + " {\n"
                            "        " + scratch + "[index] = " + arrayElementType(type) + " 0\n"
                            "        index += 1\n"
                            "    }\n"
                            "}\n");
                        scopes.back()[aliasName] = {type,scratch};
                        normalized += indent + reset + "()\n";
                    }
                } else {
                    normalized += replaceAliases(line,scopes) + "\n";
                    if (declaresLocal) scopes.back()[aliasName] = {{},aliasName};
                }

                for (; first < lineTokens.size(); ++first) {
                    if (lineTokens[first].text == "{") scopes.emplace_back();
                    if (lineTokens[first].text == "}" && scopes.size() > 1) scopes.pop_back();
                }
                begin = end == std::string::npos ? body.size() : end+1;
            }
            if (!normalized.empty() && normalized.back() == '\n') normalized.pop_back();
            text.replace(range->bodyBegin,range->bodyEnd-range->bodyBegin,normalized);
        }

        if (!scratchDeclarations.empty()) {
            std::string declarations;
            for (const auto& scratch : scratchDeclarations) declarations += scratch;
            text.insert(0,declarations);
        }
        return text;
    }

    [[noreturn]] static void fail(const std::string& message) { throw std::runtime_error(message); }

    const Function& requireFunction(const std::string& name) const {
        auto found = functions_.find(name);
        if (found == functions_.end()) fail("missing " + name);
        return found->second;
    }

    static void checkPositional(const Function& signature, size_t first,
                                const DeclarativeComponent& component, const std::string& name) {
        if (signature.inputs.size() != component.inputs.size() + first)
            fail(name + " input count does not match kind.geometry.inputs");
        for (size_t pin = 0; pin < component.inputs.size(); ++pin) {
            const auto& input = component.inputs[pin];
            const auto expected = input.variable() ? templateType(input.variable_scale)
                                                   : pinType(input.bits);
            if (signature.inputs[pin + first] != expected)
                fail(name + " input " + std::to_string(pin) + " must be " + expected);
        }
    }

    void validateOutputs(const Function& signature, const DeclarativeComponent& component) const {
        if (component.outputs.size() == 1) {
            const auto& output = component.outputs[0];
            const auto expected = output.variable() ? templateType(output.variable_scale)
                                                    : pinType(output.bits);
            if (signature.result != expected) fail("evaluate result must be " + expected);
            return;
        }
        const auto result = types_.find(signature.result);
        if (component.outputs.empty() || result == types_.end() || result->second.size() != component.outputs.size())
            fail("evaluate must return a struct with one field per output");
        for (size_t pin = 0; pin < component.outputs.size(); ++pin) {
            const auto field = "out" + std::to_string(pin);
            const auto type = result->second.find(field);
            const auto& output = component.outputs[pin];
            const auto expected = output.variable() ? templateType(output.variable_scale)
                                                    : pinType(output.bits);
            if (type == result->second.end() || type->second != expected)
                fail("evaluate result field " + field + " must be " + expected);
        }
    }

    Evaluation readEvaluation(const std::string& name, const Function& signature,
                              const DeclarativeComponent& component, const std::string& prefix,
                              const std::string& typePrefix) {
        if (signature.inputs.empty() || signature.inputs[0] != "State")
            fail(name + " must take a read-only State first");
        Evaluation result;
        result.entry = prefix + name;
        result.stateParameter = signature.names.front();
        result.resultType = types_.count(signature.result) ? typePrefix + signature.result :
            signature.result;
        uint32_t seen = 0;
        for (size_t i = 1; i < signature.inputs.size(); ++i) {
            const auto& parameter = signature.names[i];
            if (parameter.compare(0,2,"in") != 0) fail(name + " must name current inputs inN");
            size_t pin = 0;
            const auto end = parameter.data() + parameter.size();
            const auto parsed = std::from_chars(parameter.data()+2,end,pin);
            if (parsed.ec != std::errc() || parsed.ptr != end || pin >= component.inputs.size() ||
                signature.inputs[i] != (component.inputs[pin].variable()
                    ? templateType(component.inputs[pin].variable_scale)
                    : pinType(component.inputs[pin].bits)) ||
                (seen & (uint32_t{1} << pin)))
                fail(name + ": invalid or duplicate input " + parameter);
            seen |= uint32_t{1} << pin;
            result.pins.push_back(pin);
            result.inputNames.push_back(parameter);
        }
        return result;
    }

    std::string defaultValue(const std::string& type, const std::string& prefix, unsigned depth) const {
        if (depth >= 16) fail("nested State types exceed 16 levels");
        if (type == "Bool") return "false";
        if (type == "Int" || ((type[0] == 'U' || type[0] == 'S') && type.size() > 1 &&
                              std::all_of(type.begin()+1,type.end(),digit))) return type + " 0";
        if (type.compare(0,4,"Arr[") == 0) {
            auto element = type.substr(4,type.size()-5);
            if (types_.count(element)) element = prefix + element;
            return "array(<" + element + ">, 0)";
        }
        const auto found = types_.find(type);
        if (found == types_.end() || found->second.empty()) fail("unsupported State field type " + type);
        std::string value = prefix + type + " {";
        for (const auto& [field, fieldType] : found->second) {
            if (value.back() != '{') value += ", ";
            value += field + ": " + defaultValue(fieldType,prefix,depth+1);
        }
        return value + "}";
    }

    std::string_view peek() const { return pos_ < tokens_.size() ? tokens_[pos_].text : std::string_view{}; }
    bool take(std::string_view token) {
        if (peek() != token) return false;
        ++pos_;
        return true;
    }
    void expect(std::string_view token) {
        if (!take(token)) fail("expected " + std::string(token));
    }
    std::string name() {
        const auto token = peek();
        if (token.empty() || !identifierStart(token.front())) fail("expected an identifier");
        ++pos_;
        return std::string(token);
    }

    std::string typeName(unsigned depth = 0) {
        if (depth >= 16) fail("nested type exceeds 16 levels");
        auto type = name();
        if (take("[")) {
            type += "[" + typeName(depth + 1);
            expect("]");
            type += "]";
        }
        return type;
    }

    void readType() {
        auto type = name();
        std::map<std::string, std::string> fields;
        if (take("Struct")) {
            expect("{");
            while (!take("}")) {
                auto field = name();
                expect(":");
                if (!fields.emplace(field,typeName()).second) fail("duplicate struct field " + field);
                if (!take(",")) { expect("}"); break; }
            }
        } else {
            typeName();
        }
        if (!types_.emplace(type, std::move(fields)).second) fail("duplicate type " + type);
    }

    void readFunction() {
        auto function = name();
        Function info;
        expect("(");
        while (!take(")")) {
            const bool mutableArgument = take("$");
            info.names.push_back(name());
            expect(":");
            auto type = typeName();
            if (mutableArgument) type = "$" + type;
            info.inputs.push_back(std::move(type));
            if (!take(",")) { expect(")"); break; }
        }
        info.result = typeName();
        expect("{");
        info.bodyBegin = pos_;
        unsigned depth = 1;
        while (depth && !peek().empty()) {
            if (take("{")) ++depth;
            else if (take("}")) --depth;
            else ++pos_;
        }
        if (depth) fail("unterminated function " + function);
        info.bodyEnd = pos_ - 1;
        if (!functions_.emplace(function, std::move(info)).second) fail("duplicate function " + function);
    }
};

inline Program parse(const DeclarativeComponent& component, uint8_t kind) {
    try {
        Program program = component.source.empty() ? Program{} : SourceParser(component.source).parse(component, kind);
        program.outputCount = component.outputs.size();
        program.origin = component.identity.modId + "/" +
            (component.sourcePath.empty() ? component.declarationPath : component.sourcePath);
        program.typeModId = component.identity.modId;
        program.typeLocalId = component.identity.localId;
        for (const auto& input : component.inputs) {
            program.inputWidths.push_back(input.template_bits());
            program.inputScales.push_back(input.variable_scale);
        }
        for (const auto& output : component.outputs) {
            program.outputWidths.push_back(output.template_bits());
            program.outputScales.push_back(output.variable_scale);
        }
        if (!component.source.empty()) return program;
        for (const auto& source : component.expressions) {
            PortExpression expression{source, {}};
            unsigned nesting = 0;
            for (const auto& token : tokenize(source)) {
                if (token.text == "(") { ++nesting; continue; }
                if (token.text == ")" && nesting) { --nesting; continue; }
                if (token.text.compare(0,2,"in") == 0) {
                    const auto index = token.text.substr(2);
                    unsigned pin = 0;
                    const auto end = index.data() + index.size();
                    const auto parsed = std::from_chars(index.data(), end, pin);
                    if (parsed.ec != std::errc() || parsed.ptr != end || pin >= component.inputs.size())
                        throw std::runtime_error("unknown input " + std::string(token.text));
                    expression.inputs.push_back({token.offset, token.text.size(), pin});
                    continue;
                }
                constexpr std::string_view operators = "+-*/%~!^&|<>=?:";
                if (digit(token.text.front()) || (token.text.size() == 1 && operators.find(token.text.front()) != operators.npos))
                    continue;
                throw std::runtime_error("invalid token in simplex.outputs: " + std::string(token.text));
            }
            if (nesting) throw std::runtime_error("unbalanced parentheses in simplex.outputs");
            program.expressions.push_back(std::move(expression));
        }
        return program;
    } catch (const std::runtime_error& error) {
        const auto& path = component.sourcePath.empty() ? component.declarationPath : component.sourcePath;
        throw std::runtime_error(component.identity.modId + " / " + path + ": " + error.what());
    }
}

} // namespace tc::independent_simplex
