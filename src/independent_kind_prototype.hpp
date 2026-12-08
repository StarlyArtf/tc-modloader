#pragma once

#include "declarative_component_definition.hpp"
#include "../sdk/tc_game_model.h"
#include <algorithm>
#include <stdexcept>

namespace tc {

class DeclarativePrototype {
public:
    DeclarativePrototype(const TCPrototype& base, const DeclarativeComponent& definition)
        : prototype_(base) {
        const uint64_t count = definition.rectangles.size();
        shape_.reserve(count + 1);
        shape_.push_back(kLiteral | count);
        uint16_t radius = 0;
        for (const auto& rectangle : definition.rectangles) {
            shape_.push_back(component_geometry::pack(rectangle));
            radius = std::max(radius, rectangle.radius);
        }
        write(component_geometry::kShapeSequenceOffset, count);
        write(component_geometry::kShapeStorageOffset, shape_.data());
        write(component_geometry::kShapeRadiusOffset, radius);

        auto* input = makePins(inputs_, prototypeInputPin(base, 0), definition.inputs);
        auto* output = makePins(outputs_, prototypeOutputPin(base, 0), definition.outputs);
        prototypeSetInputCount(prototype_, definition.inputs.size());
        prototypeSetInputPins(prototype_, input);
        prototypeSetOutputCount(prototype_, definition.outputs.size());
        prototypeSetOutputPins(prototype_, output);

        title_.resize(sizeof(uint64_t) + definition.name.size() + 1);
        const uint64_t stringHeader = kLiteral | definition.name.size();
        memcpy(title_.data(), &stringHeader, sizeof(stringHeader));
        memcpy(title_.data() + sizeof(stringHeader), definition.name.c_str(), definition.name.size() + 1);
        write(0x10, TCNimString{definition.name.size(), title_.data()});
    }

    DeclarativePrototype(const DeclarativePrototype&) = delete;
    DeclarativePrototype& operator=(const DeclarativePrototype&) = delete;

    const TCPrototype& get() const { return prototype_; }

private:
    static constexpr uint64_t kLiteral = uint64_t{1} << 62;
    static constexpr size_t kHeader = sizeof(uint64_t);

    static TCPin* makePins(std::vector<uint64_t>& storage, const TCPin* model,
                           const std::vector<DeclarativePin>& definitions) {
        if (definitions.empty()) return nullptr;
        if (!model) throw std::runtime_error("base prototype has no pin descriptor");
        static_assert(sizeof(TCPin) % sizeof(uint64_t) == 0, "Nim pin alignment");
        storage.resize(1 + definitions.size() * (sizeof(TCPin) / sizeof(uint64_t)));
        storage.front() = kLiteral | definitions.size();
        auto* payload = reinterpret_cast<unsigned char*>(storage.data());
        for (size_t i = 0; i < definitions.size(); ++i) {
            const auto& pin = definitions[i];
            auto* entry = payload + i * sizeof(TCPin);
            // The SDK views each entry from eight bytes before its descriptor.
            memcpy(entry + kHeader, reinterpret_cast<const unsigned char*>(model) + kHeader, sizeof(TCPin));
            memcpy(entry + 0x0a, &pin.x, sizeof(pin.x));
            memcpy(entry + 0x0c, &pin.y, sizeof(pin.y));
            const uint64_t width = pin.raw_word_size();
            memcpy(entry + 0x10, &width, sizeof(width));
        }
        return reinterpret_cast<TCPin*>(payload);
    }

    template<typename T>
    void write(size_t offset, const T& value) {
        memcpy(prototype_.bytes + offset, &value, sizeof(value));
    }

    TCPrototype prototype_;
    std::vector<uint64_t> shape_, inputs_, outputs_;
    std::vector<char> title_;
};

} // namespace tc
