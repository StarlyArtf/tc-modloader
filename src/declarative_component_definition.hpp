#pragma once

#include "component_geometry.hpp"
#include "independent_kinds.hpp"

namespace tc {

struct DeclarativePin {
    int16_t x, y;
    uint8_t bits;
    // Zero is a fixed pin.  One and two select VARIABLE_WIDTH and
    // VARIABLE_WIDTH2; neither is a permanent type identity.
    uint8_t variable_scale = 0;

    bool variable() const { return variable_scale != 0; }
    uint8_t template_bits() const { return variable() ? variable_scale : bits; }
    uint64_t raw_word_size() const {
        if (variable_scale == 1) return 0x7fffffffffffffffULL;
        if (variable_scale == 2) return 0x7ffffffffffffffeULL;
        return bits;
    }
};

struct DeclarativeComponent {
    independent_kinds::KindIdentity identity;
    std::string name;
    std::string declarationPath;
    std::vector<component_geometry::Rectangle> rectangles;
    std::vector<DeclarativePin> inputs, outputs;
    std::string sprite;
    std::string sourcePath, source;
    std::vector<std::string> expressions;
    std::string handler;
    uint8_t base_prototype = 0x04;
};

} // namespace tc
