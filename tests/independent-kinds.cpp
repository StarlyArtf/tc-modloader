#include "../src/independent_kinds.hpp"
#include <cassert>
#include <iostream>

using namespace tc::independent_kinds;

static KindDefinition gate(const char* mod) {
    return {{mod, 9}, "Independent AND", 0, 4};
}

int main() {
    Registry registry;
    uint8_t first = 0;
    assert(registry.stage(gate("test.alpha"), first) == Registration::Unavailable);
    registry.verifySlot(125);
    registry.verifySlot(126);
    registry.verifySlot(124);

    assert(registry.stage(gate("test.alpha"), first) == Registration::Ok);
    assert(first == 125);
    assert(!registry.find(first));
    assert(!registry.find(gate("test.alpha").identity));
    assert(registry.snapshot().empty());
    uint8_t second = 0;
    assert(registry.stage(gate("test.alpha"), second) == Registration::Duplicate);
    registry.reject("test.alpha");
    assert(registry.snapshot().empty());

    assert(registry.stage(gate("test.alpha"), first) == Registration::Ok);
    assert(registry.stage(gate("test.beta"), second) == Registration::Ok);
    assert(first == 125 && second == 126);
    assert(registry.snapshot().empty());
    assert(registry.publish("test.alpha") == 1);
    assert(registry.publish("test.beta") == 1);
    assert(registry.snapshot().size() == 2);
    auto board = registry.find(first);
    assert(board && board == registry.find(gate("test.alpha").identity));
    auto other = registry.find(second);
    assert(other && other == registry.find(gate("test.beta").identity));
    auto simulation = registry.find(first);
    assert(board->kind == 125 && board->definition.prototypeKind == 4);

    uint8_t next = 0;
    assert(registry.stage(gate("test.gamma"), next) == Registration::Capacity);
    registry.reject("test.alpha");
    assert(!registry.find(gate("test.alpha").identity));
    assert(registry.snapshot().size() == 1);
    assert(board->definition.identity.modId == "test.alpha");
    assert(registry.stage(gate("test.gamma"), next) == Registration::Capacity);
    board.reset();
    assert(registry.stage(gate("test.gamma"), next) == Registration::Capacity);
    simulation.reset();
    assert(registry.stage(gate("test.gamma"), next) == Registration::Ok);
    assert(next == 125);

    Registry fullRange;
    for (uint16_t kind = kFirstKind; kind <= kLastKind; ++kind) {
        fullRange.verifySlot(kind);
        auto definition = gate("test.full-range");
        definition.identity.localId = kind;
        uint8_t allocated = 0;
        assert(fullRange.stage(std::move(definition), allocated) == Registration::Ok);
        assert(allocated == kind);
    }
    assert(fullRange.stage(gate("test.overflow"), next) == Registration::Capacity);
    assert(fullRange.publish("test.full-range") == 131);
    assert(fullRange.find(uint8_t{255}) == fullRange.find(KindIdentity{"test.full-range", 255}));

    std::cout << "Independent kind allocation, publication and lifetime passed\n";
}
