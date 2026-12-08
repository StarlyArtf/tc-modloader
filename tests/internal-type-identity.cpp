#include "../src/internal_type_identity.hpp"

#include <cassert>
#include <cstring>
#include <iostream>
#include <string>

namespace {

using tc::independent_kinds::KindDefinition;
using tc::independent_kinds::KindIdentity;
using tc::independent_kinds::Registry;
using tc::internal_types::ResolutionStatus;
using tc::internal_types::TypeClass;
using tc::internal_types::TypeIdentity;

constexpr uint8_t kBuiltinAnd = 0x04;
constexpr uint8_t kLegacyCustom = 0x4e;
constexpr uint64_t kLegacyId = 0x454449545f303031;

void setKind(unsigned char* record, uint8_t kind) {
    record[0] = kind;
}

void setInstance(unsigned char* record, uint64_t id) {
    std::memcpy(record + 8, &id, sizeof(id));
}

void setCustom(unsigned char* record, uint64_t id) {
    std::memcpy(record + 0x188, &id, sizeof(id));
}

void fillRegistry(Registry& registry, bool reverse = false) {
    for (uint16_t kind = tc::independent_kinds::kFirstKind;
         kind <= tc::independent_kinds::kLastKind; ++kind) {
        registry.verifySlot(kind);
    }
    const KindDefinition first{{"mod.a", 9}, "A", 0, kBuiltinAnd, {}};
    const KindDefinition second{{"mod.b", 2}, "B", 0, kBuiltinAnd, {}};
    uint8_t kind = 0;
    if (reverse) {
        assert(registry.stage(second, kind) == tc::independent_kinds::Registration::Ok);
        assert(registry.stage(first, kind) == tc::independent_kinds::Registration::Ok);
    } else {
        assert(registry.stage(first, kind) == tc::independent_kinds::Registration::Ok);
        assert(registry.stage(second, kind) == tc::independent_kinds::Registration::Ok);
    }
    assert(registry.publish("mod.a") == 1);
    assert(registry.publish("mod.b") == 1);
}

bool builtin(uint8_t kind) {
    return kind == kBuiltinAnd;
}

bool legacyExists(uint64_t id) {
    return id == kLegacyId;
}

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL internal type identity: " << message << '\n';
        std::exit(1);
    }
}

} // namespace

int main() {
    Registry forward;
    Registry reverse;
    fillRegistry(forward);
    fillRegistry(reverse, true);
    unsigned char record[0x238]{};

    setKind(record, kBuiltinAnd);
    setInstance(record, 10);
    auto resolved = tc::internal_types::resolveRecord(record, forward, builtin, legacyExists);
    require(resolved.status == ResolutionStatus::Resolved, "builtin record did not resolve");
    require(resolved.type.type == TypeClass::Builtin, "builtin record has the wrong class");
    require(resolved.type.builtin_kind == kBuiltinAnd, "builtin identity lost its kind");
    require(resolved.instance_id == 10, "builtin instance id was not read");
    require(resolved.runtime_kind == kBuiltinAnd, "builtin runtime kind was not read");

    std::memset(record, 0, sizeof(record));
    setKind(record, kLegacyCustom);
    setInstance(record, 11);
    setCustom(record, kLegacyId);
    resolved = tc::internal_types::resolveRecord(record, forward, builtin, legacyExists);
    require(resolved.status == ResolutionStatus::Resolved, "legacy custom did not resolve");
    require(resolved.type.type == TypeClass::LegacyCustom, "legacy custom has the wrong class");
    require(resolved.type.legacy_custom_id == kLegacyId, "legacy custom id was not preserved");

    std::memset(record, 0, sizeof(record));
    setKind(record, 125);
    setInstance(record, 12);
    const auto independent =
        tc::internal_types::resolveRecord(record, forward, builtin, legacyExists);
    require(independent.status == ResolutionStatus::Resolved, "independent kind did not resolve");
    require(independent.type.type == TypeClass::Independent, "independent kind has the wrong class");
    require(independent.type.independent.modId == "mod.a", "independent Mod id was lost");
    require(independent.type.independent.localId == 9, "independent local id was lost");
    require(independent.runtime_kind == 125, "runtime kind was not reported");
    require(independent.type != TypeIdentity::legacyCustom(0),
            "an independent type compared equal to the inapplicable legacy custom id");

    // Independent records may carry an old field in the record, but that field
    // is not part of the independent identity.  It must not seed lookup,
    // equality, editor matching, or instance keys.
    setCustom(record, 0);
    const auto zeroLegacyField =
        tc::internal_types::resolveRecord(record, forward, builtin, legacyExists);
    require(zeroLegacyField.status == ResolutionStatus::Resolved &&
                zeroLegacyField.type == independent.type &&
                zeroLegacyField.instance_id == independent.instance_id,
            "customId=0 changed an independent identity");
    setCustom(record, 0xfeedface);
    const auto populatedLegacyField =
        tc::internal_types::resolveRecord(record, forward, builtin, legacyExists);
    require(populatedLegacyField.status == ResolutionStatus::Resolved &&
                populatedLegacyField.type == independent.type &&
                populatedLegacyField.instance_id == independent.instance_id,
            "the legacy custom field changed an independent identity");

    setKind(record, 126);
    const auto reallocated =
        tc::internal_types::resolveRecord(record, reverse, builtin, legacyExists);
    require(reallocated.status == ResolutionStatus::Resolved, "reallocated type did not resolve");
    require(reallocated.type == independent.type,
            "independent identity changed with the runtime kind");
    require(reallocated.runtime_kind == 126, "reallocated runtime kind was not reported");

    std::memset(record, 0, sizeof(record));
    setKind(record, 0);
    setInstance(record, 13);
    require(tc::internal_types::resolveRecord(record, forward, builtin, legacyExists).status ==
                ResolutionStatus::Invalid,
            "kind zero was accepted");

    setKind(record, kLegacyCustom);
    require(tc::internal_types::resolveRecord(record, forward, builtin, legacyExists).status ==
                ResolutionStatus::Invalid,
            "zero legacy custom id was accepted");

    setKind(record, 0x7c);
    require(tc::internal_types::resolveRecord(record, forward, builtin, legacyExists).status ==
                ResolutionStatus::Unregistered,
            "unknown built-in value was accepted");

    setKind(record, 127);
    require(tc::internal_types::resolveRecord(record, forward, builtin, legacyExists).status ==
                ResolutionStatus::Unregistered,
            "unregistered independent kind was accepted");

    setKind(record, kLegacyCustom);
    setCustom(record, 0x9999);
    const auto expectedLegacy = TypeIdentity::legacyCustom(0x9999);
    require(tc::internal_types::resolveRecord(record, forward, builtin,
                                               [](uint64_t) { return false; }, &expectedLegacy)
                    .status == ResolutionStatus::MissingDependency,
            "missing legacy dependency was not distinguished");

    std::memset(record, 0, sizeof(record));
    setKind(record, kBuiltinAnd);
    setInstance(record, 14);
    const auto expectedBuiltin = TypeIdentity::builtin(0x12);
    require(tc::internal_types::resolveRecord(record, forward, builtin, legacyExists,
                                               &expectedBuiltin)
                    .status == ResolutionStatus::TypeMismatch,
            "mismatched builtin type was accepted");

    std::memset(record, 0, sizeof(record));
    setKind(record, 125);
    setInstance(record, 15);
    const auto expectedIndependent = TypeIdentity::independentType({"mod.b", 2});
    require(tc::internal_types::resolveRecord(record, forward, builtin, legacyExists,
                                               &expectedIndependent)
                    .status == ResolutionStatus::TypeMismatch,
            "mismatched independent type was accepted");

    setInstance(record, 0);
    require(tc::internal_types::resolveRecord(record, forward, builtin, legacyExists).status ==
                ResolutionStatus::Invalid,
            "zero permanent instance id was accepted");

    std::cout << "PASS internal type identity: builtin, legacy custom, independent, "
                 "missing, invalid and type mismatch\n";
    return 0;
}
