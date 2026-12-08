#pragma once

#include "../sdk/tc_game_model.h"
#include <array>
#include <cstring>
#include <windows.h>

namespace independent_menu_test {

inline bool readable(const void* address, size_t size) {
    MEMORY_BASIC_INFORMATION region{};
    if (!address || VirtualQuery(address, &region, sizeof(region)) != sizeof(region) ||
        region.State != MEM_COMMIT || (region.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    const auto distance = reinterpret_cast<uintptr_t>(address) - reinterpret_cast<uintptr_t>(region.BaseAddress);
    return distance <= region.RegionSize && size <= region.RegionSize - distance;
}

inline void collect(const void* sequence, unsigned depth, std::array<bool, 256>& kinds) {
    if (!depth || !readable(sequence, sizeof(tc::TCNimString))) return;
    tc::TCNimString children{};
    std::memcpy(&children, sequence, sizeof(children));
    if (children.length > 4096 || !readable(children.data, 8 + children.length * sizeof(void*))) return;
    const auto* entries = static_cast<const unsigned char*>(children.data) + 8;
    for (uint64_t i = 0; i < children.length; ++i) {
        const unsigned char* node = nullptr;
        std::memcpy(&node, entries + i * sizeof(node), sizeof(node));
        if (!readable(node, 0x30)) continue;
        const auto variant = node[1] & 7;
        if (variant == 0) kinds[node[8]] = true;
        if (variant == 2) collect(node + 0x20, depth - 1, kinds);
    }
}

inline std::array<bool, 256> kinds(const void* context) {
    std::array<bool, 256> found{};
    if (context) collect(static_cast<const unsigned char*>(context) + 0xd948, 8, found);
    return found;
}

inline bool findPath(const void* sequence, unsigned depth, uint8_t kind,
                     std::string& path) {
    if (!depth || !readable(sequence, sizeof(tc::TCNimString))) return false;
    tc::TCNimString children{};
    std::memcpy(&children, sequence, sizeof(children));
    if (children.length > 4096 || !readable(children.data, 8 + children.length * sizeof(void*)))
        return false;
    const auto* entries = static_cast<const unsigned char*>(children.data) + 8;
    for (uint64_t i = 0; i < children.length; ++i) {
        const unsigned char* node = nullptr;
        std::memcpy(&node, entries + i * sizeof(node), sizeof(node));
        if (!readable(node, 0x30)) continue;
        const auto variant = node[1] & 7;
        if (variant == 0 && node[8] == kind) return true;
        if (variant != 2) continue;
        tc::TCNimString name{};
        std::memcpy(&name, node + 8, sizeof(name));
        if (!name.length || name.length > 256 || !readable(name.data, 8 + name.length)) continue;
        const size_t previous = path.size();
        if (!path.empty()) path += '/';
        path.append(static_cast<const char*>(name.data) + 8, static_cast<size_t>(name.length));
        if (findPath(node + 0x20, depth - 1, kind, path)) return true;
        path.resize(previous);
    }
    return false;
}

inline std::string pathForKind(const void* context, uint8_t kind) {
    std::string path;
    if (context) findPath(static_cast<const unsigned char*>(context) + 0xd948, 8, kind, path);
    return path;
}

inline const void* childSequence(const void* sequence, const char* name) {
    if (!sequence || !name || !readable(sequence, sizeof(tc::TCNimString))) return nullptr;
    tc::TCNimString children{};
    std::memcpy(&children, sequence, sizeof(children));
    if (children.length > 4096 || !readable(children.data, 8 + children.length * sizeof(void*)))
        return nullptr;
    const auto* entries = static_cast<const unsigned char*>(children.data) + 8;
    const size_t wanted = std::strlen(name);
    for (uint64_t i = 0; i < children.length; ++i) {
        const unsigned char* node = nullptr;
        std::memcpy(&node, entries + i * sizeof(node), sizeof(node));
        if (!readable(node, 0x30) || (node[1] & 7) != 2) continue;
        tc::TCNimString label{};
        std::memcpy(&label, node + 8, sizeof(label));
        if (label.length != wanted || !readable(label.data, 8 + label.length)) continue;
        if (std::memcmp(static_cast<const char*>(label.data) + 8, name, wanted) == 0)
            return node + 0x20;
    }
    return nullptr;
}

inline std::vector<std::pair<uint8_t, std::string>> leaves(const void* sequence) {
    std::vector<std::pair<uint8_t, std::string>> result;
    if (!sequence || !readable(sequence, sizeof(tc::TCNimString))) return result;
    tc::TCNimString children{};
    std::memcpy(&children, sequence, sizeof(children));
    if (children.length > 4096 || !readable(children.data, 8 + children.length * sizeof(void*)))
        return result;
    const auto* entries = static_cast<const unsigned char*>(children.data) + 8;
    for (uint64_t i = 0; i < children.length; ++i) {
        const unsigned char* node = nullptr;
        std::memcpy(&node, entries + i * sizeof(node), sizeof(node));
        if (!readable(node, 0x30) || (node[1] & 7) != 0) continue;
        tc::TCNimString label{};
        std::memcpy(&label, node + 0x10, sizeof(label));
        std::string text;
        if (label.length && label.length <= 256 && readable(label.data, 8 + label.length))
            text.assign(static_cast<const char*>(label.data) + 8,
                        static_cast<size_t>(label.length));
        result.emplace_back(node[8], text);
    }
    return result;
}

} // namespace independent_menu_test
