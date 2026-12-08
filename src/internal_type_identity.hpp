#pragma once

#include "board_objects.hpp"
#include "independent_kinds.hpp"

#include <cstdint>
#include <string>
#include <utility>

namespace tc::internal_types {

enum class ResolutionStatus {
    Resolved,
    Unregistered,
    MissingDependency,
    Invalid,
    TypeMismatch,
};

enum class TypeClass {
    Builtin,
    LegacyCustom,
    Independent,
};

// Runtime kinds are deliberately absent from this identity.  They are local to
// the current registration cycle; an independent type is identified by the
// stable pair written into its Mod metadata.
struct TypeIdentity {
    TypeClass type = TypeClass::Builtin;
    uint8_t builtin_kind = 0;
    uint64_t legacy_custom_id = 0;
    independent_kinds::KindIdentity independent;

    static TypeIdentity builtin(uint8_t kind) {
        TypeIdentity identity;
        identity.type = TypeClass::Builtin;
        identity.builtin_kind = kind;
        return identity;
    }

    static TypeIdentity legacyCustom(uint64_t id) {
        TypeIdentity identity;
        identity.type = TypeClass::LegacyCustom;
        identity.legacy_custom_id = id;
        return identity;
    }

    static TypeIdentity independentType(independent_kinds::KindIdentity value) {
        TypeIdentity identity;
        identity.type = TypeClass::Independent;
        identity.independent = std::move(value);
        return identity;
    }

    bool operator==(const TypeIdentity& other) const {
        if (type != other.type) return false;
        switch (type) {
        case TypeClass::Builtin: return builtin_kind == other.builtin_kind;
        case TypeClass::LegacyCustom: return legacy_custom_id == other.legacy_custom_id;
        case TypeClass::Independent: return independent == other.independent;
        }
        return false;
    }

    bool operator!=(const TypeIdentity& other) const { return !(*this == other); }
};

struct Resolution {
    ResolutionStatus status = ResolutionStatus::Invalid;
    TypeIdentity type;
    uint64_t instance_id = 0;
    uint8_t runtime_kind = 0;
};

inline const char* statusName(ResolutionStatus status) {
    switch (status) {
    case ResolutionStatus::Resolved: return "resolved";
    case ResolutionStatus::Unregistered: return "unregistered";
    case ResolutionStatus::MissingDependency: return "missing dependency";
    case ResolutionStatus::Invalid: return "invalid";
    case ResolutionStatus::TypeMismatch: return "type mismatch";
    }
    return "invalid";
}

template<typename BuiltinKnown, typename LegacyExists>
Resolution resolveRecord(const unsigned char* record, const independent_kinds::Registry& registry,
                         BuiltinKnown builtin_known, LegacyExists legacy_exists,
                         const TypeIdentity* expected = nullptr) {
    if (!record) return {};

    const uint8_t kind = board_objects::readU8(record, 0);
    const uint64_t instance = board_objects::readU64(record, 8);
    if (!kind || !instance) return {};

    Resolution result{ResolutionStatus::Resolved, {}, instance, kind};
    if (kind == board_objects::kCustomComponentKind) {
        const uint64_t custom = board_objects::readU64(record, 0x188);
        if (!custom) return {};
        result.type = TypeIdentity::legacyCustom(custom);
        if (!legacy_exists(custom)) {
            result.status = expected && expected->type == TypeClass::LegacyCustom
                                ? ResolutionStatus::MissingDependency
                                : ResolutionStatus::Unregistered;
        }
    } else if (kind < independent_kinds::kFirstKind) {
        if (!builtin_known(kind)) {
            result.status = ResolutionStatus::Unregistered;
        } else {
            result.type = TypeIdentity::builtin(kind);
        }
    } else {
        const auto registered = registry.find(kind);
        if (!registered) {
            result.status = expected && expected->type == TypeClass::Independent
                                ? ResolutionStatus::MissingDependency
                                : ResolutionStatus::Unregistered;
        } else {
            result.type = TypeIdentity::independentType(registered->definition.identity);
        }
    }

    if (result.status == ResolutionStatus::Resolved && expected && result.type != *expected) {
        result.status = ResolutionStatus::TypeMismatch;
    }
    return result;
}

} // namespace tc::internal_types
