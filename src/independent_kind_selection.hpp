#pragma once

#include "board_objects.hpp"
#include "independent_kinds.hpp"

#include <array>
#include <limits>

namespace tc::independent_kinds {

// The pinned get_selection uses an aligned, 16-byte value per kind. Its
// first double is the zero/miss sentinel. There are no owning pointers in
// a cache entry. Only the native lookup reads or writes the original array.
class SelectionCache {
public:
    static constexpr const char* name = "selection_kind_cache__modelZboardZboard_u9060";

    template<typename Symbols>
    bool install(Symbols& symbols) {
        if (entries_) return true;
        const auto found = symbols.find(name);
        const auto routine = symbols.find("get_selection__modelZboardZboard_u9061");
        if (found == symbols.end() || routine == symbols.end()) return false;
        auto* cache = static_cast<unsigned char*>(found->second);
        auto* code = static_cast<unsigned char*>(routine->second);

        // The initial bound check, then all three RIP-relative references:
        // lookup, the normal miss store and the degenerate-shape miss store.
        constexpr size_t boundOffset = 0x69;
        constexpr std::array<size_t, 3> uses{0x85, 0x2d5, 0x430};
        constexpr unsigned char bound[] = {0x80, 0xfb, kFirstKind - 1, 0x0f, 0x87, 0x1e, 0x03, 0, 0};
        constexpr unsigned char lea[] = {0x4c, 0x8d, 0x05};
        constexpr auto patchLength = uses.back() + 7 - boundOffset;
        if (!board_objects::readableRegion(code, boundOffset + patchLength) ||
            !board_objects::readableRegion(cache, kFirstKind * entryBytes) ||
            std::memcmp(code + boundOffset, bound, sizeof(bound)) != 0) return false;
        std::array<int32_t, uses.size()> previous{};
        for (size_t i = 0; i < uses.size(); ++i) {
            const auto* site = code + uses[i];
            if (std::memcmp(site, lea, sizeof(lea)) != 0) return false;
            std::memcpy(&previous[i], site + sizeof(lea), sizeof(int32_t));
            if (reinterpret_cast<intptr_t>(site + 7) + previous[i] != reinterpret_cast<intptr_t>(cache))
                return false;
        }

        SYSTEM_INFO system{};
        GetSystemInfo(&system);
        const auto granularity = uintptr_t(system.dwAllocationGranularity);
        const auto base = reinterpret_cast<uintptr_t>(cache) & ~(granularity - 1);
        unsigned char* expanded = nullptr;
        for (auto distance = granularity; distance < 0x70000000; distance += granularity) {
            expanded = static_cast<unsigned char*>(VirtualAlloc(reinterpret_cast<void*>(base + distance),
                (kLastKind + 1) * entryBytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            if (expanded) break;
        }
        if (!expanded) return false;
        std::memcpy(expanded, cache, kFirstKind * entryBytes);

        std::array<int32_t, uses.size()> replacement{};
        for (size_t i = 0; i < uses.size(); ++i) {
            const auto delta = reinterpret_cast<intptr_t>(expanded) - reinterpret_cast<intptr_t>(code + uses[i] + 7);
            if (delta < std::numeric_limits<int32_t>::min() || delta > std::numeric_limits<int32_t>::max()) {
                VirtualFree(expanded, 0, MEM_RELEASE);
                return false;
            }
            replacement[i] = static_cast<int32_t>(delta);
        }
        auto* patchStart = code + boundOffset;
        DWORD oldProtection{};
        if (!VirtualProtect(patchStart, patchLength, PAGE_EXECUTE_READWRITE, &oldProtection)) {
            VirtualFree(expanded, 0, MEM_RELEASE);
            return false;
        }
        const auto writePatch = [&](uint8_t limit, const auto& displacements) {
            patchStart[2] = limit;
            for (size_t i = 0; i < uses.size(); ++i)
                std::memcpy(code + uses[i] + sizeof(lea), &displacements[i], sizeof(int32_t));
        };
        // Install before Mod callbacks or board input. The original miss,
        // process_prototype, rotation and selected-set paths remain in use.
        writePatch(kLastKind, replacement);
        DWORD ignored{};
        if (!FlushInstructionCache(GetCurrentProcess(), patchStart, patchLength) ||
            !VirtualProtect(patchStart, patchLength, oldProtection, &ignored)) {
            writePatch(kFirstKind - 1, previous);
            FlushInstructionCache(GetCurrentProcess(), patchStart, patchLength);
            VirtualProtect(patchStart, patchLength, oldProtection, &ignored);
            VirtualFree(expanded, 0, MEM_RELEASE);
            return false;
        }
        // The running native code borrows this allocation until process exit.
        // Publish its address before any SDK caller resolves the cache symbol.
        found->second = entries_ = expanded;
        return true;
    }

    bool available() const { return entries_ != nullptr; }

    void invalidateIndependent() {
        if (entries_) std::memset(entries_ + kFirstKind * entryBytes, 0,
                                  (kLastKind + 1 - kFirstKind) * entryBytes);
    }

private:
    static constexpr size_t entryBytes = 16;
    unsigned char* entries_ = nullptr;
};

} // namespace tc::independent_kinds
