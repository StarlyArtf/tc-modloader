#pragma once

#include "board_objects.hpp"
#include "independent_kinds.hpp"
#include "independent_kind_codegen.hpp"
#include "independent_kind_prototype.hpp"
#include "../sdk/tc_game_model.h"
#include "MinHook.h"
#include <atomic>
#include <cstring>
#include <map>
#include <set>

namespace tc::independent_kinds {

class NativeMenu {
public:
    template<typename Resolve>
    bool install(const Resolve& resolve, const void* prototypeTable, Registry& registry,
                 std::set<void*>& owned, std::map<void*, std::string>& owners) {
        if (!prototypeTable) return false;
        prototypeTable_ = prototypeTable;
        registry_ = &registry;
        putBudget_ = reinterpret_cast<PutBudget>(
            resolve("X5BX5Deq___modelZboardZschematics_u2521"));
        budgetIndex_ = reinterpret_cast<BudgetIndex>(
            resolve("rawGet__modelZboardZschematics_u479"));
        const auto budgetTarget = resolve("get_budget__modelZboardZschematics_u2263");
        const auto countTarget = resolve("X5BX5D___modelZboardZschematics_u775");
        const auto prototypeTarget = resolve("X5BX5D___modelZboardZprototype95list_u4259");
        const auto scoreTarget = resolve("X5BX5D___modelZscores_u1990");
        const auto costTarget = resolve("get_cost__modelZscores_u2321");
        const auto spellingTarget = resolve("dollar___modelZsave95mongerZcommon_u133");
        const auto containsTarget = resolve("contains__modelZboardZboard_u14913");
        if (!putBudget_ || !budgetIndex_ || !budgetTarget || !countTarget || !prototypeTarget ||
            !scoreTarget || !costTarget || !spellingTarget || !containsTarget) return false;
        active_ = this;
        struct Hook { void* target; void* detour; void** original; };
        const Hook hooks[] = {
            {budgetTarget, reinterpret_cast<void*>(&budget), reinterpret_cast<void**>(&budgetOriginal_)},
            {countTarget, reinterpret_cast<void*>(&count), reinterpret_cast<void**>(&countOriginal_)},
            {prototypeTarget, reinterpret_cast<void*>(&prototype), reinterpret_cast<void**>(&prototypeOriginal_)},
            {scoreTarget, reinterpret_cast<void*>(&score), reinterpret_cast<void**>(&scoreOriginal_)},
            {costTarget, reinterpret_cast<void*>(&cost), reinterpret_cast<void**>(&costOriginal_)},
            {spellingTarget, reinterpret_cast<void*>(&spelling), reinterpret_cast<void**>(&spellingOriginal_)},
            {containsTarget, reinterpret_cast<void*>(&contains), reinterpret_cast<void**>(&containsOriginal_)}
        };
        size_t created = 0;
        for (const auto& hook : hooks) {
            if (MH_CreateHook(hook.target, hook.detour, hook.original) != MH_OK) break;
            ++created;
            if (MH_EnableHook(hook.target) != MH_OK) break;
            if (created == std::size(hooks) && installDispatch(resolve)) {
                for (const auto& installed : hooks) {
                    owned.insert(installed.target);
                    owners[installed.target] = "independent Mod component menu";
                }
                return true;
            }
        }
        while (created) MH_RemoveHook(hooks[--created].target);
        active_ = nullptr;
        return false;
    }

    void prepareDeclarative(uint8_t kind, const DeclarativeComponent& definition) {
        const auto* base = prototypeOriginal_(prototypeTable_, definition.base_prototype);
        if (!base) throw std::runtime_error("base prototype unavailable");
        auto prototype = std::make_unique<DeclarativePrototype>(*base, definition);
        auto program = std::make_shared<independent_simplex::Program>(independent_simplex::parse(definition,kind));
        auto& slot = aliases_[kind - kFirstKind];
        slot.declarative = std::move(prototype);
        independent_codegen::set(kind, std::move(program));
    }

    void dropPrepared(uint8_t kind) {
        if (mappedKind(kind)) return;
        aliases_[kind - kFirstKind].declarative.reset();
        independent_codegen::set(kind,{});
    }

    void refresh() {
        for (const auto& type : registry_->snapshot()) {
            const auto kind = type->kind;
            if (kind < kFirstKind || mappedKind(kind)) continue;
            auto& slot = aliases_[kind - kFirstKind];
            if (slot.declarative) {
                setMenuId(slot.menuId,kind);
                dispatch_[kind].store(independent_codegen::dispatchKind, std::memory_order_release);
                continue;
            }
            const auto* base = prototypeOriginal_(prototypeTable_, type->definition.prototypeKind);
            if (!base) continue;
            slot.prototype = *base;
            const auto& name = type->definition.name;
            slot.name.resize(8 + name.size() + 1);
            const uint64_t literal = (uint64_t(1) << 62) | name.size();
            std::memcpy(slot.name.data(), &literal, 8);
            std::memcpy(slot.name.data() + 8, name.c_str(), name.size() + 1);
            const TCNimString title{static_cast<uint64_t>(name.size()), slot.name.data()};
            std::memcpy(slot.prototype.bytes + 0x10, &title, sizeof(title));
            setMenuId(slot.menuId,kind);
            dispatch_[kind].store(type->definition.prototypeKind, std::memory_order_release);
        }
    }

private:
    static constexpr uint8_t kAndKind = 4;
    struct MenuId { uint64_t flags; char text[15]; };

    static void setMenuId(MenuId& target, uint8_t kind) {
        const auto id = "tcmod_kind_" + std::to_string(kind);
        target.flags = (uint64_t(1) << 62) | id.size();
        std::memcpy(target.text,id.c_str(),id.size()+1);
    }

    using Budget = void(*)(void*, void*, void*, uint32_t, uint32_t, uint32_t, void*);
    using PutBudget = void(*)(void*, uint8_t, int64_t);
    using BudgetIndex = int64_t(*)(const void*, uint8_t, uint64_t*);
    using Count = int64_t*(*)(void*, uint8_t);
    using Prototype = const TCPrototype*(*)(const void*, uint8_t);
    using Score = const void*(*)(const void*, uint8_t);
    using Cost = void*(*)(void*, const void*);
    using Spelling = TCNimString*(*)(TCNimString*, uint8_t);
    using Contains = bool(*)(const void*, uint8_t);

    static uint8_t mappedKind(uint8_t value) {
        return value >= kFirstKind ? active_->dispatch_[value].load(std::memory_order_acquire) : 0;
    }

    static uint8_t stockKind(uint8_t value) {
        const auto mapped = mappedKind(value);
        return mapped == independent_codegen::dispatchKind ? kAndKind : mapped;
    }

    static uint8_t baseKind(uint8_t value) {
        const auto base = stockKind(value);
        return base ? base : value;
    }

    static const TCPrototype* prototype(const void* table, uint8_t value) {
        if (table == active_->prototypeTable_ && mappedKind(value)) {
            const auto& slot = active_->aliases_[value - kFirstKind];
            return slot.declarative ? &slot.declarative->get() : &slot.prototype;
        }
        return active_->prototypeOriginal_(table, value);
    }

    static const void* score(const void* table, uint8_t value) {
        return active_->scoreOriginal_(table, baseKind(value));
    }

    static void* cost(void* result, const void* record) {
        const auto* bytes = static_cast<const unsigned char*>(record);
        const auto base = stockKind(bytes[0]);
        if (!base) {
            return active_->costOriginal_(result, record);
        }
        // get_cost branches on the kind before calling the score-table
        // accessor. Let its AND branch read a copy of the component record.
        alignas(16) unsigned char original[board_objects::kComponentStride];
        std::memcpy(original, bytes, sizeof(original));
        original[0] = base;
        return active_->costOriginal_(result, original);
    }

    static TCNimString* spelling(TCNimString* out, uint8_t value) {
        const auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0)) -
                            reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        // The flat and deep menus use the kind spelling as a child-window ID.
        // Keep those IDs distinct while resource lookups retain AND's spelling.
        if (caller == 0x3cc2c7 || caller == 0x3cf0c7) {
            const auto mapped = mappedKind(value);
            if (mapped) {
                *out = {14, &active_->aliases_[value - kFirstKind].menuId};
                return out;
            }
        }
        return active_->spellingOriginal_(out, baseKind(value));
    }

    static bool contains(const void* table, uint8_t value) {
        // The placement check passes a by-value copy of the prototype table.
        const auto base = stockKind(value);
        if (base &&
            board_objects::readableRegion(table, 16) &&
            std::memcmp(table, active_->prototypeTable_, 16) == 0) {
            return active_->containsOriginal_(table, base);
        }
        return active_->containsOriginal_(table, value);
    }

    static int64_t* count(void* table, uint8_t value) {
        auto& menu = *active_;
        if (mappedKind(value)) {
            const auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0)) -
                                reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            // generate_source seeds its own table with the original kinds,
            // then uses this mutable lookup to increment each kind's count.
            uint64_t hash = 0;
            if (caller == 0x254fe7 && menu.budgetIndex_(table, value, &hash) < 0) {
                menu.putBudget_(table, value, 0);
            }
        }
        return menu.countOriginal_(table, value);
    }

    static void budget(void* a, void* b, void* c, uint32_t d, uint32_t e, uint32_t f, void* out) {
        auto& menu = *active_;
        menu.budgetOriginal_(a, b, c, d, e, f, out);
        if (!out) return;
        struct BucketSequence { uint64_t capacity; const unsigned char* data; };
        for (const auto& type : menu.registry_->snapshot()) {
            const auto base = stockKind(type->kind);
            if (!base) continue;
            BucketSequence buckets{};
            std::memcpy(&buckets, out, sizeof(buckets));
            if (!buckets.capacity || buckets.capacity > 4096 ||
                !board_objects::readableRegion(buckets.data, 8 + buckets.capacity * 32)) return;
            uint64_t hash = 0;
            const auto baseIndex = menu.budgetIndex_(out, base, &hash);
            if (baseIndex < 0 || static_cast<uint64_t>(baseIndex) >= buckets.capacity) continue;
            int64_t count = 0;
            std::memcpy(&count, buckets.data + 32 + baseIndex * 32, sizeof(count));
            menu.putBudget_(out, type->kind, count);
        }
    }

    template<typename Resolve>
    bool installDispatch(const Resolve& resolve) {
        auto* codegen = static_cast<unsigned char*>(
            resolve("add_circuit_code__modelZsimulationZcode95gen_u4263"));
        auto* placement = static_cast<unsigned char*>(
            resolve("board_add_component__modelZboardZboard_u27308"));
        auto* source = static_cast<unsigned char*>(resolve("generate_source"));
        if (!codegen || !placement || !source) return false;
        auto* site = codegen + 0x534;
        auto* placementSet = placement + 0x224;
        auto* sourceSet = source + 0x315a;
        const unsigned char expected[] = {0x0f, 0xb6, 0x84, 0x24, 0x60, 0x03, 0, 0};
        const unsigned char expectedContinue[] = {0x41, 0x0f, 0xb6, 0x06, 0x80, 0xbc, 0x24, 0x8f, 0, 0, 0, 0};
        const unsigned char expectedPlacement[] = {0x48, 0x8d, 0x15, 0xe5, 0x6a, 0x3e, 0x00};
        const unsigned char expectedSource[] = {0x48, 0x8d, 0x35, 0x9f, 0x61, 0x2e, 0x00};
        const unsigned char excluded[] = {1, 0, 0, 0, 0, 0, 0, 0,
                                          0x8c, 0x11, 0x40, 0x01, 0xc0, 0x0a, 0x02, 0x1f};
        const auto matches = [](const unsigned char* address, const auto& bytes) {
            return board_objects::readableRegion(address, sizeof(bytes)) &&
                   std::memcmp(address, bytes, sizeof(bytes)) == 0;
        };
        if (!matches(site, expected) || !matches(codegen + 0x10e0, expectedContinue) || !matches(placementSet, expectedPlacement) ||
            !matches(sourceSet, expectedSource) ||
            !matches(placementSet + 7 + 0x3e6ae5, excluded) ||
            !matches(sourceSet + 7 + 0x2e619f, excluded)) return false;
        for (size_t index = 0; index < dispatch_.size(); ++index) {
            dispatch_[index].store(index < kFirstKind ? static_cast<uint8_t>(index) : 0);
        }
        static_assert(sizeof(std::atomic<uint8_t>) == 1 && std::atomic<uint8_t>::is_always_lock_free);

        SYSTEM_INFO system{};
        GetSystemInfo(&system);
        const auto granularity = uintptr_t(system.dwAllocationGranularity);
        const auto aligned = reinterpret_cast<uintptr_t>(site) & ~(granularity - 1);
        void* allocation = nullptr;
        for (auto distance = granularity; distance < 0x70000000; distance += granularity) {
            allocation = VirtualAlloc(reinterpret_cast<void*>(aligned + distance), 4096,
                                      MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (allocation) break;
        }
        if (!allocation) return false;

        // Preserve the original load from the copied component record, then
        // translate only the jump-table index. The record itself is untouched.
        unsigned char thunk[] = {
            0x0f, 0xb6, 0x84, 0x24, 0x60, 0x03, 0, 0, // movzx eax,[rsp+0x360]
            0x48, 0xba, 0, 0, 0, 0, 0, 0, 0, 0,       // movabs rdx, table
            0x0f, 0xb6, 0x04, 0x02,                   // movzx eax,[rdx+rax]
            0x3c, independent_codegen::dispatchKind,  // cmp al, declarative dispatch
            0x74, 0x0e,                               // je declarative
            0xff, 0x25, 0, 0, 0, 0,                   // jmp [rip+0]
            0, 0, 0, 0, 0, 0, 0, 0,
            // The active game's codegen frame already has outgoing shadow space.
            0x48, 0x8d, 0x8c, 0x24, 0x60, 0x03, 0, 0, // lea rcx,[rsp+0x360]: node
            0x4c, 0x89, 0xea,                         // mov rdx,r13: generator
            0x4c, 0x8b, 0x44, 0x24, 0x48,             // mov r8,[rsp+0x48]: order data
            0x4f, 0x8b, 0x44, 0xf8, 0x08,             // mov r8,[r8+r15*8+8]: node index
            0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0,       // movabs rax, emitter
            0xff, 0xd0,                               // call rax
            0xff, 0x25, 0, 0, 0, 0,                   // jmp to the common node cleanup
            0, 0, 0, 0, 0, 0, 0, 0
        };
        const auto* table = dispatch_.data();
        const auto* resume = site + sizeof(expected);
        std::memcpy(thunk + 10, &table, sizeof(table));
        std::memcpy(thunk + 32, &resume, sizeof(resume));
        const auto emitter = &independent_codegen::emit;
        const auto* cleanup = codegen + 0x10e0;
        std::memcpy(thunk + 63, &emitter, sizeof(emitter));
        std::memcpy(thunk + 79, &cleanup, sizeof(cleanup));
        std::memcpy(allocation, thunk, sizeof(thunk));
        // The native exclusion checks index a 16-byte set directly by kind.
        // Keep the built-in bits and give the whole byte range its own storage.
        auto* expanded = static_cast<unsigned char*>(allocation) + 128;
        std::memcpy(expanded, excluded, sizeof(excluded));
        DWORD allocationProtection;
        if (!VirtualProtect(allocation, 4096, PAGE_EXECUTE_READ, &allocationProtection)) {
            VirtualFree(allocation, 0, MEM_RELEASE);
            return false;
        }
        FlushInstructionCache(GetCurrentProcess(), allocation, sizeof(thunk));
        unsigned char jump[] = {0xe9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
        unsigned char placementLea[] = {0x48, 0x8d, 0x15, 0, 0, 0, 0};
        unsigned char sourceLea[] = {0x48, 0x8d, 0x35, 0, 0, 0, 0};
        const auto setDisplacement = [](unsigned char* bytes, const void* target, const void* next) {
            const auto distance = static_cast<int32_t>(reinterpret_cast<intptr_t>(target) -
                                                       reinterpret_cast<intptr_t>(next));
            std::memcpy(bytes, &distance, sizeof(distance));
        };
        setDisplacement(jump + 1, allocation, site + 5);
        setDisplacement(placementLea + 3, expanded, placementSet + 7);
        setDisplacement(sourceLea + 3, expanded, sourceSet + 7);
        struct Patch { unsigned char* address; const unsigned char* bytes; size_t size; DWORD protection; };
        Patch patches[] = {{site, jump, sizeof(jump), 0},
                           {placementSet, placementLea, sizeof(placementLea), 0},
                           {sourceSet, sourceLea, sizeof(sourceLea), 0}};
        size_t writable = 0;
        for (auto& patch : patches) {
            if (!VirtualProtect(patch.address, patch.size, PAGE_EXECUTE_READWRITE, &patch.protection)) break;
            ++writable;
        }
        if (writable == std::size(patches)) {
            for (const auto& patch : patches) {
                std::memcpy(patch.address, patch.bytes, patch.size);
                FlushInstructionCache(GetCurrentProcess(), patch.address, patch.size);
            }
        }
        const bool installed = writable == std::size(patches);
        while (writable) {
            const auto& patch = patches[--writable];
            DWORD ignored;
            VirtualProtect(patch.address, patch.size, patch.protection, &ignored);
        }
        if (!installed) VirtualFree(allocation, 0, MEM_RELEASE);
        return installed;
    }

    inline static NativeMenu* active_ = nullptr;
    Registry* registry_ = nullptr;
    const void* prototypeTable_ = nullptr;
    Budget budgetOriginal_ = nullptr;
    PutBudget putBudget_ = nullptr;
    BudgetIndex budgetIndex_ = nullptr;
    Count countOriginal_ = nullptr;
    Prototype prototypeOriginal_ = nullptr;
    Score scoreOriginal_ = nullptr;
    Cost costOriginal_ = nullptr;
    Spelling spellingOriginal_ = nullptr;
    Contains containsOriginal_ = nullptr;
    std::array<std::atomic<uint8_t>, 256> dispatch_{};
    struct PrototypeAlias {
        TCPrototype prototype{};
        std::vector<char> name;
        MenuId menuId{};
        std::unique_ptr<DeclarativePrototype> declarative;
    };
    std::array<PrototypeAlias, kLastKind - kFirstKind + 1> aliases_{};
};

} // namespace tc::independent_kinds
