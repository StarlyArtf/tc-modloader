#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace tc { struct DeclarativeComponent; }

namespace tc::independent_kinds {

inline constexpr uint16_t kFirstKind = 0x7d;
inline constexpr uint16_t kLastKind = 0xff;

struct KindIdentity {
    std::string modId;
    uint64_t localId = 0;

    bool operator==(const KindIdentity& other) const {
        return modId == other.modId && localId == other.localId;
    }
};

struct KindDefinition {
    KindIdentity identity;
    std::string name;
    int32_t menuOrder = 0;
    uint8_t prototypeKind = 0;
    std::shared_ptr<const DeclarativeComponent> declarative = {};
};

struct RegisteredKind {
    uint8_t kind;
    KindDefinition definition;
};

enum class Registration { Ok, Invalid, Duplicate, Capacity, Unavailable };

class Registry {
public:
    using Handle = std::shared_ptr<const RegisteredKind>;

    void verifySlot(uint16_t kind) {
        if (kind < kFirstKind || kind > kLastKind) return;
        std::lock_guard<std::mutex> lock(mutex_);
        slots_[kind - kFirstKind].verified = true;
    }

    bool available() const {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& slot : slots_) {
            if (slot.verified) return true;
        }
        return false;
    }

    Registration stage(KindDefinition definition, uint8_t& kind) {
        if (definition.identity.modId.empty() || definition.name.empty() ||
            (definition.declarative && definition.prototypeKind) ||
            (!definition.declarative && (!definition.prototypeKind || definition.prototypeKind >= kFirstKind))) {
            return Registration::Invalid;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        bool available = false;
        for (auto& slot : slots_) {
            available = available || slot.verified;
            if (slot.state == State::Retired && slot.type.use_count() == 1) {
                slot.type.reset();
                slot.state = State::Empty;
            }
            if (slot.type && slot.type->definition.identity == definition.identity) {
                return Registration::Duplicate;
            }
        }
        if (!available) return Registration::Unavailable;
        for (size_t index = 0; index < slots_.size(); ++index) {
            auto& slot = slots_[index];
            if (!slot.verified || slot.state != State::Empty) continue;
            const auto allocated = static_cast<uint8_t>(kFirstKind + index);
            slot.type = std::make_shared<RegisteredKind>(RegisteredKind{allocated, std::move(definition)});
            slot.state = State::Staged;
            kind = allocated;
            return Registration::Ok;
        }
        return Registration::Capacity;
    }

    size_t publish(const std::string& modId) {
        std::lock_guard<std::mutex> lock(mutex_);
        size_t published = 0;
        for (auto& slot : slots_) {
            if (slot.state == State::Staged && slot.type->definition.identity.modId == modId) {
                slot.state = State::Published;
                ++published;
            }
        }
        return published;
    }

    void reject(const std::string& modId) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& slot : slots_) {
            if (slot.type && slot.type->definition.identity.modId == modId) {
                if (slot.state == State::Staged) {
                    slot.type.reset();
                    slot.state = State::Empty;
                } else {
                    slot.state = State::Retired;
                }
            }
        }
    }

    Handle find(uint8_t kind) const {
        if (kind < kFirstKind) return {};
        std::lock_guard<std::mutex> lock(mutex_);
        const auto& slot = slots_[kind - kFirstKind];
        return slot.state == State::Published ? slot.type : Handle{};
    }

    Handle find(const KindIdentity& identity) const {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& slot : slots_) {
            if (slot.state == State::Published && slot.type->definition.identity == identity) {
                return slot.type;
            }
        }
        return {};
    }

    std::vector<Handle> snapshot() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<Handle> types;
        for (const auto& slot : slots_) {
            if (slot.state == State::Published) types.push_back(slot.type);
        }
        return types;
    }

private:
    enum class State { Empty, Staged, Published, Retired };
    struct Slot {
        Handle type;
        State state = State::Empty;
        bool verified = false;
    };

    mutable std::mutex mutex_;
    std::array<Slot, kLastKind - kFirstKind + 1> slots_{};
};

} // namespace tc::independent_kinds
