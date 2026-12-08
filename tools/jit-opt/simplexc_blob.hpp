#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <bcrypt.h>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "../../src/simulation_jit.hpp"
#include "../../vendor/json.hpp"

namespace simplexc_blob {
constexpr size_t headerSize = 8;
constexpr size_t stubSize = 12;
constexpr size_t stubAlignment = 16;

struct Range { size_t begin, end; };

struct Layout {
    size_t entry, stubs, slots;
    std::vector<Range> text;

    const Range* codeAt(size_t offset) const {
        const auto next = std::upper_bound(text.begin(), text.end(), offset,
            [](size_t point, const Range& range) { return point < range.begin; });
        if (next == text.begin()) return nullptr;
        const auto& range = *std::prev(next);
        return offset < range.end ? &range : nullptr;
    }
};

inline std::string sha256(const std::vector<uint8_t>& blob) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) {
        throw std::runtime_error("Could not open SHA-256 provider");
    }
    std::array<uint8_t, 32> digest{};
    const auto status = BCryptHash(algorithm, nullptr, 0, const_cast<uint8_t*>(blob.data()),
        static_cast<ULONG>(blob.size()), digest.data(), static_cast<ULONG>(digest.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) throw std::runtime_error("Could not hash Simplex blob");
    constexpr char digits[] = "0123456789abcdef";
    std::string hex;
    for (uint8_t value : digest) {
        hex.push_back(digits[value >> 4]);
        hex.push_back(digits[value & 15]);
    }
    return hex;
}

inline Layout readLayout(const wchar_t* path, const std::vector<uint8_t>& blob) {
    std::ifstream file{std::filesystem::path(path)};
    if (!file) throw std::runtime_error("Could not open simplexc offsets file");
    const auto json = nlohmann::json::parse(file);
    const auto offset = [](const nlohmann::json& value) -> size_t {
        if (!value.is_number_unsigned() || value.get<uint64_t>() > SIZE_MAX) {
            throw std::runtime_error("Invalid simplexc offset or size");
        }
        return value.get<size_t>();
    };
    uint64_t header = 0;
    if (blob.size() >= headerSize) std::memcpy(&header, blob.data(), headerSize);
    if (offset(json.at("version")) != 1 || offset(json.at("header_len")) != headerSize ||
        header != (uint64_t(blob.size()) | (uint64_t(1) << 62)) || blob.size() <= headerSize ||
        offset(json.at("code_size")) != blob.size() - headerSize) {
        throw std::runtime_error("Unsupported simplexc blob or offsets version");
    }
    const auto& artifact = json.at("artifact");
    if (offset(artifact.at("len")) != blob.size() || artifact.at("sha256") != sha256(blob)) {
        throw std::runtime_error("simplexc offsets fingerprint does not match the input blob");
    }
    Layout layout{offset(json.at("entry")), offset(json.at("stubs_base")),
                  offset(json.at("slots_base")), {}};
    const size_t size = blob.size() - headerSize;
    const auto& sections = json.at("sections");
    if (!sections.is_array() || offset(json.at("body_end")) != layout.stubs ||
        layout.stubs > layout.slots || layout.slots > size ||
        (layout.slots != layout.stubs && (layout.slots - layout.stubs) % stubAlignment != stubSize) ||
        (size - layout.slots) % 8) {
        throw std::runtime_error("Invalid simplexc section or stub layout");
    }
    size_t previousEnd = 0;
    for (const auto& section : sections) {
        const auto begin = offset(section.at("blob_off"));
        const auto length = offset(section.at("size"));
        if (length == 0) continue;
        if (begin < previousEnd || begin > layout.stubs || length > layout.stubs - begin) {
            throw std::runtime_error("Overlapping or out-of-bounds simplexc section");
        }
        previousEnd = begin + length;
        if (section.at("class") == "text") layout.text.push_back({begin, previousEnd});
    }
    if (!layout.codeAt(layout.entry)) throw std::runtime_error("simplexc entry is outside code");
    return layout;
}

struct Instruction { size_t length; bool barrier; };

inline bool discoverCode(const uint8_t* code, size_t size, const Layout& layout,
                         std::map<size_t, Instruction>& instructions, std::set<size_t>& starts) {
    const auto isStub = [&](size_t at) {
        return at >= layout.stubs && at < layout.slots && (at - layout.stubs) % stubAlignment == 0 &&
            code[at] == 0x48 && code[at + 1] == 0xb8 && code[at + 10] == 0xff && code[at + 11] == 0xe0;
    };
    const auto isSlot = [&](size_t at) { return at >= layout.slots && at < size && (at - layout.slots) % 8 == 0; };
    std::vector<size_t> pending{layout.entry};
    starts.insert(layout.entry);
    while (!pending.empty()) {
        size_t at = pending.back();
        pending.pop_back();
        for (;;) {
            const auto next = instructions.lower_bound(at);
            if (next != instructions.end() && next->first == at) break;
            if (next != instructions.begin()) {
                const auto& [begin, previous] = *std::prev(next);
                if (at < begin + previous.length) return false;
            }
            const auto* section = layout.codeAt(at);
            if (!section) return false;
            uint8_t padded[16]{};
            std::memcpy(padded, code + at, std::min(sizeof padded, section->end - at));
            hde64s insn{};
            hde64_disasm(padded, &insn);
            const size_t end = at + insn.len;
            if (!insn.len || insn.flags & F_ERROR || end > section->end ||
                (next != instructions.end() && end > next->first) || insn.p_67 ||
                insn.opcode == 0xc4 || insn.opcode == 0xc5 || insn.opcode == 0x62) return false;

            const bool ripRelative = (insn.flags & F_MODRM) && insn.modrm_mod == 0 && insn.modrm_rm == 5;
            const bool indirect = insn.opcode == 0xff && insn.modrm_reg >= 2 && insn.modrm_reg <= 5;
            const bool jump = insn.opcode == 0xe9 || insn.opcode == 0xeb || (indirect && insn.modrm_reg == 4);
            const bool stops = jump || insn.opcode == 0xc2 || insn.opcode == 0xc3 || insn.opcode == 0xcc || insn.opcode == 0xf4 ||
                (insn.opcode == 0x0f && insn.opcode2 == 0x0b);
            if (insn.opcode == 0xca || insn.opcode == 0xcb || insn.opcode == 0xcf ||
                insn.opcode == 0xea || insn.opcode == 0x9a || (insn.opcode == 0xc7 && insn.modrm == 0xf8)) return false;

            if (ripRelative) {
                const auto data = static_cast<int64_t>(end) + static_cast<int32_t>(insn.disp.disp32);
                if (data < 0 || uint64_t(data) >= size || layout.codeAt(size_t(data))) return false;
                if (indirect && ((insn.modrm_reg != 2 && insn.modrm_reg != 4) || !isSlot(size_t(data)))) return false;
            } else if (indirect) {
                // Unknown code addresses can give any instruction an extra predecessor.
                return false;
            }

            const bool relative = insn.flags & F_RELATIVE;
            if (relative) {
                if (!(insn.flags & (F_IMM8 | F_IMM32))) return false;
                const int64_t delta = insn.flags & F_IMM8 ? int8_t(insn.imm.imm8) : int32_t(insn.imm.imm32);
                const auto target = static_cast<int64_t>(end) + delta;
                if (target < 0 || uint64_t(target) >= size || (insn.opcode == 0xe8 && !delta)) return false;
                if (layout.codeAt(size_t(target))) {
                    if (starts.insert(size_t(target)).second) pending.push_back(size_t(target));
                } else if (!isStub(size_t(target))) {
                    return false;
                }
            }
            instructions.emplace_hint(next, at, Instruction{insn.len, ripRelative || relative || indirect || stops});
            if (stops) break;
            if (end == section->end) return false;
            at = end;
        }
    }
    return true;
}

inline void fillNops(uint8_t* bytes, size_t size) {
    static constexpr uint8_t encodings[][9] = {
        {0x90}, {0x66, 0x90}, {0x0f, 0x1f, 0}, {0x0f, 0x1f, 0x40, 0},
        {0x0f, 0x1f, 0x44, 0, 0}, {0x66, 0x0f, 0x1f, 0x44, 0, 0},
        {0x0f, 0x1f, 0x80, 0, 0, 0, 0}, {0x0f, 0x1f, 0x84, 0, 0, 0, 0, 0},
        {0x66, 0x0f, 0x1f, 0x84, 0, 0, 0, 0, 0},
    };
    while (size) {
        const auto length = std::min(size, size_t{9});
        std::memcpy(bytes, encodings[length - 1], length);
        bytes += length;
        size -= length;
    }
}

inline std::optional<size_t> optimize(std::vector<uint8_t>& blob, const Layout& layout) {
    auto* code = blob.data() + headerSize;
    std::map<size_t, Instruction> instructions;
    std::set<size_t> starts;
    if (!discoverCode(code, blob.size() - headerSize, layout, instructions, starts)) return std::nullopt;

    size_t changed = 0;
    auto current = instructions.begin();
    while (current != instructions.end()) {
        if (current->second.barrier) { ++current; continue; }
        const auto begin = current->first;
        size_t end = begin;
        do {
            end += current->second.length;
            ++current;
        } while (current != instructions.end() && current->first == end &&
                 !current->second.barrier && !starts.count(end));
        const auto size = end - begin;
        const auto result = tc::simulation_jit::optimize(code + begin, size, 0);
        if (result.code.empty() || result.entry != 0 || result.code.size() > size) continue;
        // Keep every known incoming edge and every relative instruction in place.
        // The original section, stub and data offsets remain valid.
        std::copy(result.code.begin(), result.code.end(), code + begin);
        fillNops(code + begin + result.code.size(), size - result.code.size());
        ++changed;
    }
    return changed;
}
} // namespace simplexc_blob
