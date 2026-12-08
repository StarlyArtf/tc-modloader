#pragma once

#include "declarative_component_definition.hpp"
#include "core.hpp"
#define YAML_DECLARE_STATIC
#include "../vendor/libyaml/yaml.h"
#undef YAML_DECLARE_STATIC
#include <charconv>
#include <string_view>

namespace tc {

namespace declarative {

class YamlReader {
public:
    explicit YamlReader(const std::string& text) {
        if (text.size() > 64 * 1024) throw std::runtime_error("YAML declaration exceeds 64 KiB");
        if (!yaml_parser_initialize(&parser_)) throw std::bad_alloc();
        yaml_parser_set_input_string(&parser_, reinterpret_cast<const unsigned char*>(text.data()), text.size());
    }

    ~YamlReader() {
        yaml_event_delete(&event_);
        yaml_parser_delete(&parser_);
    }

    YamlReader(const YamlReader&) = delete;
    YamlReader& operator=(const YamlReader&) = delete;

    J read() {
        expect(YAML_STREAM_START_EVENT);
        expect(YAML_DOCUMENT_START_EVENT);
        next();
        auto root = node(0);
        expect(YAML_DOCUMENT_END_EVENT);
        expect(YAML_STREAM_END_EVENT);
        return root;
    }

private:
    yaml_parser_t parser_{};
    yaml_event_t event_{};

    [[noreturn]] void fail(const std::string& message) const {
        throw std::runtime_error("YAML line " + std::to_string(event_.start_mark.line + 1) + ": " + message);
    }

    void next() {
        yaml_event_delete(&event_);
        if (!yaml_parser_parse(&parser_, &event_)) {
            throw std::runtime_error("YAML line " + std::to_string(parser_.problem_mark.line + 1) +
                ": " + (parser_.problem ? parser_.problem : "parse error"));
        }
    }

    void expect(yaml_event_type_t type) {
        next();
        if (event_.type != type) fail("expected one YAML document");
    }

    J scalar() const {
        const auto& data = event_.data.scalar;
        if (data.anchor || data.tag) fail("anchors and explicit tags are unsupported");
        const std::string value(reinterpret_cast<const char*>(data.value), data.length);
        if (data.style != YAML_PLAIN_SCALAR_STYLE) return value;
        if (value.empty() || value == "~" || lower(value) == "null") return nullptr;
        if (lower(value) == "true" || lower(value) == "false") return lower(value) == "true";

        std::string_view digits(value);
        const bool negative = digits.front() == '-';
        if (digits.front() == '+') digits.remove_prefix(1);
        auto magnitude = digits;
        if (negative) magnitude.remove_prefix(1);
        if (magnitude.empty() || magnitude.find_first_not_of("0123456789") != magnitude.npos) return value;
        if (negative) {
            int64_t number{};
            const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), number);
            if (parsed.ec != std::errc()) fail("integer out of range");
            return number;
        }
        uint64_t number{};
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), number);
        if (parsed.ec != std::errc()) fail("integer out of range");
        return number;
    }

    J node(unsigned depth) {
        if (depth > 16) fail("nesting exceeds 16 levels");
        switch (event_.type) {
        case YAML_SCALAR_EVENT:
            return scalar();
        case YAML_SEQUENCE_START_EVENT: {
            if (event_.data.sequence_start.anchor || event_.data.sequence_start.tag)
                fail("anchors and explicit tags are unsupported");
            auto sequence = J::array();
            next();
            while (event_.type != YAML_SEQUENCE_END_EVENT) {
                sequence.push_back(node(depth + 1));
                next();
            }
            return sequence;
        }
        case YAML_MAPPING_START_EVENT: {
            if (event_.data.mapping_start.anchor || event_.data.mapping_start.tag)
                fail("anchors and explicit tags are unsupported");
            auto mapping = J::object();
            next();
            while (event_.type != YAML_MAPPING_END_EVENT) {
                if (event_.type != YAML_SCALAR_EVENT) fail("mapping keys must be strings");
                const auto key = scalar();
                if (!key.is_string()) fail("mapping keys must be strings");
                auto name = key.get<std::string>();
                if (mapping.contains(name)) fail("duplicate key " + name);
                next();
                mapping.emplace(std::move(name), node(depth + 1));
                next();
            }
            return mapping;
        }
        default:
            fail("expected a scalar, sequence or mapping");
        }
    }
};

[[noreturn]] inline void invalid(const std::string& field, const std::string& reason) {
    throw std::runtime_error(field + ": " + reason);
}

inline void fields(const J& object, const std::string& path, std::initializer_list<std::string_view> allowed) {
    if (!object.is_object()) invalid(path, "expected a mapping");
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (std::find(allowed.begin(), allowed.end(), it.key()) == allowed.end())
            invalid(path + "." + it.key(), "unknown field");
    }
}

inline const J& required(const J& object, const char* field, std::string_view path) {
    if (!object.contains(field)) invalid(std::string(path) + "." + field, "required field");
    return object.at(field);
}

inline std::string string(const J& value, const std::string& path) {
    if (!value.is_string()) invalid(path, "expected a nonempty string");
    const auto& result = value.get_ref<const std::string&>();
    if (trim(result).empty() || result.find('\0') != result.npos) invalid(path, "expected a nonempty string");
    return result;
}

inline int integer(const J& object, const char* field, const std::string& path, int min, int max) {
    const auto& node = required(object, field, path);
    if (!node.is_number_integer() ||
        (node.is_number_unsigned() && node.get<uint64_t>() > static_cast<uint64_t>(max)))
        invalid(path + "." + field, "expected an integer in " + std::to_string(min) + ".." + std::to_string(max));
    const auto value = node.get<int64_t>();
    if (value < min || value > max)
        invalid(path + "." + field, "expected an integer in " + std::to_string(min) + ".." + std::to_string(max));
    return static_cast<int>(value);
}

inline std::vector<DeclarativePin> pins(const J& nodes, const std::string& path) {
    if (!nodes.is_array() || nodes.size() > 32) invalid(path, "expected a list of up to 32 pins");
    std::vector<DeclarativePin> result;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto field = path + "[" + std::to_string(i) + "]";
        const auto& pin = nodes[i];
        fields(pin, field, {"x", "y", "bits"});
        DeclarativePin width{
            static_cast<int16_t>(integer(pin, "x", field, -32767, 32767)),
            static_cast<int16_t>(integer(pin, "y", field, -32767, 32767)),
            0,
            0,
        };
        const auto& bits = required(pin, "bits", field);
        if (bits.is_number_integer()) {
            width.bits = static_cast<uint8_t>(integer(pin, "bits", field, 1, 64));
        } else if (bits.is_string()) {
            const auto spelling = bits.get<std::string>();
            if (spelling == "variable") width.variable_scale = 1;
            else if (spelling == "variable2") width.variable_scale = 2;
            else if (spelling == "auto") invalid(field + ".bits", "AUTO_SIZE is not supported by P2");
            else invalid(field + ".bits", "expected 1..64, variable, or variable2");
        } else {
            invalid(field + ".bits", "expected 1..64, variable, or variable2");
        }
        result.push_back(width);
    }
    return result;
}

inline std::vector<component_geometry::Rectangle> rectangles(const J& nodes) {
    const std::string path = "kind.geometry.rectangles";
    if (!nodes.is_array() || nodes.empty()) invalid(path, "expected at least one rectangle");
    std::vector<component_geometry::Rectangle> result;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto field = path + "[" + std::to_string(i) + "]";
        const auto& rect = nodes[i];
        fields(rect, field, {"x", "y", "width", "height"});
        const int x = integer(rect, "x", field, -32767, 32767);
        const int y = integer(rect, "y", field, -32767, 32767);
        const int width = integer(rect, "width", field, 1, 32767);
        const int height = integer(rect, "height", field, 1, 32767);
        if (x + width - 1 > 32767 || y + height - 1 > 32767)
            invalid(field, "rectangle exceeds the grid coordinate range");
        const int radius = std::max(std::abs(x), std::abs(x + width - 1)) +
                           std::max(std::abs(y), std::abs(y + height - 1));
        result.push_back({static_cast<int16_t>(x), static_cast<int16_t>(y),
            static_cast<uint16_t>(width), static_cast<uint16_t>(height), static_cast<uint16_t>(radius)});
    }
    return result;
}

inline std::string resourcePath(const std::string& dir, const std::string& relative, const std::string& field) {
    // Validate both strings so a trailing dot or reserved filename cannot be
    // disguised by appending an extension in the sprite shorthand.
    if (!safe(relative) || !safe(dir + relative)) invalid(field, "invalid component resource path");
    return dir + relative;
}

inline const std::string& data(const Mod& mod, const std::string& key, const std::string& field) {
    auto entry = mod.components.find(key);
    if (entry == mod.components.end() || entry->second.empty()) invalid(field, "missing or empty " + key);
    return entry->second;
}

inline DeclarativeComponent parse(const Mod& mod, const std::string& path, const std::string& text) {
    const auto root = YamlReader(text).read();
    fields(root, "root", {"kind"});
    const auto& kind = required(root, "kind", "root");
    fields(kind, "kind", {"id", "name", "prototype", "geometry", "sprite", "simulation"});
    const auto& id = required(kind, "id", "kind");
    if (!id.is_number_unsigned()) invalid("kind.id", "expected an unsigned integer");

    DeclarativeComponent result;
    result.identity = {mod.id, id.get<uint64_t>()};
    result.name = string(required(kind, "name", "kind"), "kind.name");
    result.declarationPath = path;
    if (kind.contains("prototype")) {
        const auto& prototype = required(kind, "prototype", "kind");
        if (!prototype.is_string()) invalid("kind.prototype", "expected and, not, or splitter2");
        const auto spelling = prototype.get<std::string>();
        if (spelling == "and") result.base_prototype = 0x04;
        else if (spelling == "not") result.base_prototype = 0x12;
        else if (spelling == "splitter2") result.base_prototype = 0x2f;
        else invalid("kind.prototype", "expected and, not, or splitter2");
    }

    const auto& geometry = required(kind, "geometry", "kind");
    fields(geometry, "kind.geometry", {"rectangles", "inputs", "outputs"});
    result.rectangles = rectangles(required(geometry, "rectangles", "kind.geometry"));
    result.inputs = pins(required(geometry, "inputs", "kind.geometry"), "kind.geometry.inputs");
    result.outputs = pins(required(geometry, "outputs", "kind.geometry"), "kind.geometry.outputs");

    const auto dir = path.substr(0, path.find_last_of('/') + 1);
    const auto& sprite = required(kind, "sprite", "kind");
    fields(sprite, "kind.sprite", {"resource"});
    const auto spriteName = string(required(sprite, "resource", "kind.sprite"), "kind.sprite.resource");
    resourcePath(dir, spriteName, "kind.sprite.resource");
    const auto spriteKey = resourcePath(dir, spriteName + ".png", "kind.sprite.resource");
    result.sprite = data(mod, spriteKey, "kind.sprite.resource");

    const auto& simulation = required(kind, "simulation", "kind");
    fields(simulation, "kind.simulation", {"simplex", "handler"});
    if (simulation.size() != 1) invalid("kind.simulation", "choose exactly one of simplex and handler");
    if (simulation.contains("handler")) {
        result.handler = string(simulation.at("handler"), "kind.simulation.handler");
        return result;
    }
    const auto& simplex = simulation.at("simplex");
    fields(simplex, "kind.simulation.simplex", {"source", "outputs"});
    if (simplex.size() != 1) invalid("kind.simulation.simplex", "choose exactly one of source and outputs");
    if (simplex.contains("source")) {
        const auto field = "kind.simulation.simplex.source";
        const auto source = string(simplex.at("source"), field);
        if (fs::u8path(source).extension() != ".si") invalid(field, "expected an .si file");
        result.sourcePath = resourcePath(dir, source, field);
        result.source = data(mod, result.sourcePath, field);
    } else {
        const auto& expressions = simplex.at("outputs");
        const auto field = "kind.simulation.simplex.outputs";
        if (!expressions.is_array() || expressions.empty() || expressions.size() != result.outputs.size())
            invalid(field, "expected one expression per output pin");
        for (const auto& expression : expressions) {
            // Decimal constants are valid unquoted YAML and Simplex expressions.
            if (expression.is_number_integer()) result.expressions.push_back(expression.dump());
            else result.expressions.push_back(string(expression, field));
        }
    }
    return result;
}

} // namespace declarative

inline std::vector<DeclarativeComponent> parseComponents(const Mod& mod) {
    std::vector<DeclarativeComponent> definitions;
    std::set<uint64_t> ids;
    for (const auto& [path, text] : mod.components) {
        constexpr std::string_view prefix = "components/";
        if (path.compare(0, prefix.size(), prefix) != 0) continue;
        const auto separator = path.find('/', prefix.size());
        if (separator == path.npos || path.compare(separator + 1, path.npos, "component.yaml") != 0) continue;
        try {
            auto definition = declarative::parse(mod, path, text);
            if (!ids.insert(definition.identity.localId).second)
                declarative::invalid("kind.id", "duplicate local id " + std::to_string(definition.identity.localId));
            definitions.push_back(std::move(definition));
        } catch (const std::exception& error) {
            throw std::runtime_error(mod.id + " / " + path + ": " + error.what());
        }
    }
    if (definitions.empty() && !mod.components.empty())
        throw std::runtime_error(mod.id + ": components/ has no direct component.yaml declarations");
    return definitions;
}

template<typename Prepare>
inline void stageComponents(independent_kinds::Registry& registry,
                            const std::vector<DeclarativeComponent>& definitions, Prepare&& prepare) {
    using namespace independent_kinds;
    if (definitions.empty()) return;
    try {
        for (const auto& definition : definitions) {
            uint8_t kind{};
            const auto status = registry.stage({definition.identity, definition.name, 0, 0,
                std::make_shared<DeclarativeComponent>(definition)}, kind);
            if (status != Registration::Ok) {
                const char* reason = status == Registration::Duplicate ? "duplicate local id" :
                    status == Registration::Capacity ? "no free independent kind slot" :
                    status == Registration::Unavailable ? "independent kinds unavailable" : "invalid definition";
                throw std::runtime_error(definition.identity.modId + " / " + definition.declarationPath + ": " + reason);
            }
            prepare(kind, definition);
        }
    } catch (...) {
        registry.reject(definitions.front().identity.modId);
        throw;
    }
}

inline void stageComponents(independent_kinds::Registry& registry,
                            const std::vector<DeclarativeComponent>& definitions) {
    stageComponents(registry, definitions, [](uint8_t, const DeclarativeComponent&) {});
}

} // namespace tc
