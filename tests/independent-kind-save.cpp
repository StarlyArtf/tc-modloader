#include "../src/independent_kind_save.hpp"
#include "../src/independent_kind_v16.hpp"
#include <cassert>
#include <iostream>

using namespace tc;
using namespace tc::independent_kinds;

template<class F>
static void fails(F&& action, const char* expected) {
    try {
        action();
    } catch (const std::exception& error) {
        assert(std::string(error.what()).find(expected) != std::string::npos);
        return;
    }
    assert(false && "operation was expected to fail");
}

static std::string v16(std::initializer_list<uint16_t> kinds) {
    std::string body;
    const auto write = [&](uint64_t value, unsigned width) {
        for (unsigned index = 0; index < width; ++index) {
            body.push_back(static_cast<char>((value >> (8 * index)) & 0xff));
        }
    };
    body.append(37, '\0'); // fixed header
    body.append(2 + 2 + 1 + 2 + 2 + 2, '\0'); // empty variable header fields
    write(kinds.size(), 8);
    for (const auto kind : kinds) {
        write(kind, 2);
        body.append(4 + 1 + 8, '\0');
        write(3, 2);
        body += "one";
        write(3, 2);
        body += "two";
        body.append(2 + 8 + 2 + 8 + 1 + 16 + 1 + 1 + 2 + 2, '\0');
        if (kind == 0x4e) {
            write(142, 8);
            write(1, 2);
            write(7, 8);
            write(8, 8);
        }
    }
    write(1, 8);
    body.append(1 + 2 + 4, '\0');
    write(4, 2);
    write(0, 2);
    std::string encoded(1, 16);
    size_t remaining = body.size();
    while (remaining >= 128) {
        encoded.push_back(static_cast<char>((remaining & 127) | 128));
        remaining >>= 7;
    }
    encoded.push_back(static_cast<char>(remaining));
    const auto length = body.size() - 1;
    assert(length >= 60 && length <= 65535);
    const bool twoBytes = length > 255;
    encoded.push_back(static_cast<char>((twoBytes ? 61 : 60) << 2));
    encoded.push_back(static_cast<char>(length & 255));
    if (twoBytes) encoded.push_back(static_cast<char>(length >> 8));
    encoded += body;
    return encoded;
}

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--game-fixtures") {
        const auto directory = fs::u8path(argv[2]);
        atomic(directory / "vanilla.data", v16({4}));
        atomic(directory / "empty-wired.data", v16({}));
        atomic(directory / "missing-binding.data", v16({125}));
        atomic(directory / "wide-kind.data", v16({0x017d}));
        writeCircuitPair(directory / "missing-mod.data", v16({125}), {{125, {"test.absent", 9}}});
        atomic(directory / "mismatched-binding.data", v16({126}));
        fs::copy_file(directory / "missing-mod.data.tcmod.json",
                      directory / "mismatched-binding.data.tcmod.json");
        const auto vanilla = v16({4});
        const auto partial = v16({125});
        atomic(directory / "interrupted.data", partial);
        atomic(directory / "interrupted.data.tcmod-old-circuit", vanilla);
        const auto nextBinding = read(directory / "missing-mod.data.tcmod.json");
        const J journal{{"version", 1}, {"old_circuit", hash(vanilla)}, {"old_bindings", nullptr},
                        {"new_circuit", hash(partial)}, {"new_bindings", hash(nextBinding)}};
        atomic(directory / "interrupted.data.tcmod-transaction.json", journal.dump());
        return 0;
    }
    assert(argc >= 2);
    const auto directory = fs::u8path(argv[1]);
    const auto circuit = directory / "circuit.data";
    const auto bindings = directory / "circuit.data.tcmod.json";
    const auto transaction = directory / "circuit.data.tcmod-transaction.json";
    const auto oldCircuit = directory / "circuit.data.tcmod-old-circuit";
    const auto oldBindings = directory / "circuit.data.tcmod-old-bindings";
    const std::vector<KindBinding> original{{125, {"test.alpha", 9}}, {126, {"test.beta", 9}}};
    const std::vector<KindBinding> changed{{125, {"test.beta", 9}}};
    const std::string firstData{"\x10\0first", 7};
    const std::string secondData{"\x10\0second", 8};

    assert(!readKindBindings(circuit, firstData));
    writeCircuitPair(circuit, firstData, original);
    assert(read(circuit) == firstData);
    const auto firstBindings = read(bindings);
    auto parsed = readKindBindings(circuit, firstData);
    assert(parsed && parsed->size() == 2);
    const fs::path qualified(L"\\\\?\\" + circuit.wstring());
    assert(readKindBindings(qualified, firstData)->size() == 2);
    assert((*parsed)[0].savedKind == 125 && (*parsed)[0].identity.modId == "test.alpha");
    assert((*parsed)[1].savedKind == 126 && (*parsed)[1].identity.localId == 9);
    fails([&] { readKindBindings(circuit, secondData); }, "digest");
    fails([&] { writeCircuitPair(circuit, secondData, {{125, {"test.alpha", 9}},
                                                     {125, {"test.beta", 9}}}); }, "duplicate");
    fails([&] { writeCircuitPair(circuit, secondData, {{125, {"test.alpha", 9}},
                                                     {126, {"test.alpha", 9}}}); }, "duplicate");
    fails([&] { writeCircuitPair(circuit, secondData, {{124, {"test.alpha", 9}}}); }, "kind");
    assert(read(circuit) == firstData && read(bindings) == firstBindings);

    writeCircuitPair(circuit, secondData, changed);
    const auto secondBindings = read(bindings);
    assert(read(circuit) == secondData);
    atomic(bindings, "{");
    fails([&] { readKindBindings(circuit, secondData); }, "invalid");
    atomic(bindings, secondBindings);

    HANDLE occupied = CreateFileW(bindings.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(occupied != INVALID_HANDLE_VALUE);
    fails([&] { writeCircuitPair(circuit, firstData, original); }, "replace");
    assert(CloseHandle(occupied));
    assert(read(circuit) == secondData && read(bindings) == secondBindings);
    assert(!fs::exists(transaction));

    // Persist the on-disk journal and model each crash point with real files.
    const auto beginInterrupted = [&] {
        atomic(circuit, firstData);
        atomic(bindings, firstBindings);
        atomic(oldCircuit, firstData);
        atomic(oldBindings, firstBindings);
        const J journal{{"version", 1}, {"old_circuit", hash(firstData)},
                        {"old_bindings", hash(firstBindings)}, {"new_circuit", hash(secondData)},
                        {"new_bindings", hash(secondBindings)}};
        atomic(transaction, journal.dump());
    };
    for (int step = 0; step <= 2; ++step) {
        beginInterrupted();
        if (step >= 1) atomic(circuit, secondData);
        if (step >= 2) atomic(bindings, secondBindings);
        recoverCircuitPair(circuit);
        assert(read(circuit) == (step == 2 ? secondData : firstData));
        assert(read(bindings) == (step == 2 ? secondBindings : firstBindings));
        assert(!fs::exists(transaction) && !fs::exists(oldCircuit) && !fs::exists(oldBindings));
    }

    beginInterrupted();
    atomic(circuit, secondData);
    atomic(oldCircuit, "corrupt");
    fails([&] { recoverCircuitPair(circuit); }, "recover");
    assert(read(circuit) == secondData && read(bindings) == firstBindings);
    assert(fs::exists(transaction) && fs::exists(oldBindings));
    atomic(oldCircuit, firstData);
    recoverCircuitPair(circuit);
    writeCircuitPair(circuit, secondData, {});
    assert(read(circuit) == secondData && !fs::exists(bindings));
    assert(!readKindBindings(circuit, secondData));

    const auto builtins = v16({4, 0x4e});
    const auto extended = v16({4, 125, 0x4e, 126});
    assert((v16Kinds(extended) == std::vector<uint16_t>{4, 125, 0x4e, 126}));
    assert((v16Kinds(v16({0x017d})) == std::vector<uint16_t>{0x017d}));
    fails([&] { v16Kinds(extended.substr(0, extended.size() - 1)); }, "v16");
    fails([&] { v16Kinds(extended + "trailing input"); }, "v16");
    Registry registry;
    registry.verifySlot(125);
    registry.verifySlot(126);
    uint8_t kind = 0;
    assert(registry.stage({{"test.beta", 9}, "B", 0, 4}, kind) == Registration::Ok);
    assert(registry.publish("test.beta") == 1);
    assert(registry.stage({{"test.alpha", 9}, "A", 0, 4}, kind) == Registration::Ok);
    assert(registry.publish("test.alpha") == 1);
    assert((resolveV16Kinds(builtins, {}, registry) == std::vector<uint8_t>{4, 0x4e}));
    assert((resolveV16Kinds(extended, original, registry) == std::vector<uint8_t>{4, 126, 0x4e, 125}));
    assert(prepareV16Load(builtins, {}, registry).nativeInput.empty());
    const auto prepared = prepareV16Load(extended, original, registry);
    assert((v16Kinds(prepared.nativeInput) == std::vector<uint16_t>{4, 4, 0x4e, 4}));
    assert(prepared.componentCount == 4 && prepared.rewrites.size() == 2);
    assert(prepared.rewrites[0].index == 1 && prepared.rewrites[0].prototype == 4 &&
           prepared.rewrites[0].kind == 126);
    assert(prepared.rewrites[1].index == 3 && prepared.rewrites[1].kind == 125);
    std::array<unsigned char, 8> nativeRecords{4, 11, 4, 22, 0x4e, 33, 5, 44};
    fails([&] { restoreV16Kinds(prepared, nativeRecords.data(), 4, 2); }, "prototype");
    assert(nativeRecords[2] == 4 && nativeRecords[6] == 5);
    nativeRecords[6] = 4;
    restoreV16Kinds(prepared, nativeRecords.data(), 4, 2);
    assert((nativeRecords == std::array<unsigned char, 8>{4, 11, 126, 22, 0x4e, 33, 125, 44}));
    fails([&] { resolveV16Kinds(extended, {}, registry); }, "binding");
    fails([&] { resolveV16Kinds(v16({0x017d}), original, registry); }, "381");
    writeV16Circuit(circuit, extended, registry);
    auto loaded = readV16Circuit(circuit, registry);
    assert(loaded.bytes == extended);
    assert((loaded.kinds == std::vector<uint8_t>{4, 125, 0x4e, 126}));
    assert(readKindBindings(circuit, extended)->at(0).identity.modId == "test.beta");
    registry.reject("test.alpha");
    fails([&] { resolveV16Kinds(extended, original, registry); }, "test.alpha");
    fails([&] { readV16Circuit(circuit, registry); }, "test.alpha");
    assert(read(circuit) == extended);
    writeV16Circuit(circuit, builtins, registry);
    assert(!fs::exists(bindings));
    assert((readV16Circuit(circuit, registry).kinds == std::vector<uint8_t>{4, 0x4e}));
    for (int index = 2; index < argc; ++index) {
        v16Kinds(read(fs::u8path(argv[index])));
    }

    std::cout << "Independent kind save digest, binding validation and recovery passed\n";
}
