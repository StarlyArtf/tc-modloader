#include "../sdk/tc_mod.h"
#include "../sdk/tc_command_api.h"
#include "../sdk/tc_event.h"
#include "../sdk/tc_simulation.h"
#include "../src/board_objects.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {
namespace raw = tc::board_objects;
const TCHost* host;
tc::TCGameModel model;
TCBoardApiV6 boardApi{};
TCCommandApiV2 commands{};
tc::simulation::Api simulation{};
std::filesystem::path data;
using Width = int64_t (*)(uint8_t, uint16_t, int64_t);
using Clamp = int64_t (*)(uint8_t, int64_t, bool);
Width inputWidth, outputWidth;
Clamp clampWidth;
std::array<uint8_t, 10> kinds{0x04, 0x12, 0x2f, 0x63, 0x64, 0x5a, 0x26, 0x76, 125, 125};
uint8_t fixtureKind = 125;
bool reopen;
bool enableWidth;
bool dynamicWidth;
bool dynamicEdit;
bool wireControl;
bool measureCounter;
bool clipboardControl;
bool deleteControl;
bool selectionControl;
bool selectionUi;
bool selectionVisual;
bool clipboardOriginal;
bool placementControl;
bool placementOriginal;
bool clipboardPasteOnly;
bool panelControl;
bool panelReject;
bool panelLifecycle;
uint64_t probeStart;
std::atomic<DWORD> clipboardThread{0};
constexpr int x0 = -28;
constexpr int step = 8;
constexpr int y = 8;
int column(size_t n) { return x0 + static_cast<int>(n % 8) * step; }
int row(size_t n) { return n >= 7 ? y + 14 : y; }
struct Point { float x, y; };
Point (*worldToScreen)(Point);
void* (*getIo)();
void (*mousePosition)(void*, float, float);
void (*mouseButton)(void*, int, bool);
void (*keyEvent)(void*, int, bool);
tc::TCBoardModel selectionModel;
int64_t* requestedWidth;
bool (*originalSize)(void*, int64_t);
unsigned sizeCalls;
unsigned fixtureEdits;
void (*originalIndexError)(int64_t, int64_t);
void (*originalParseV16)(const void*, uint32_t, uint32_t, void*);
void (*setLength)(void*, int64_t);
uint64_t (*getSetting)(int64_t, const void*);
void (*setSetting)(void*, int64_t, int64_t, uint64_t);
const tc::TCPrototype* (*prototypeAt)(const void*, uint8_t);
const void* prototypes;
int64_t originalRequest;
void (*clearSelections)();
void (*selectComponent)(uint64_t, const void*);
void (*selectRange)(const void*, uint32_t, uint32_t);
void (*upgradePresenter)(void*, uint8_t);
void (*sequenceDestroy)(void*);
void (*sequenceNew)(void*, int64_t);
bool (*tryDelete)(void*, const void*, const void*);
void* presenterSlot;

void event(TCEvent* value) {
    std::ofstream(data / "events.txt", std::ios::app) << value->kind << ' ' << value->flags << '\n';
}

template<class T> T symbol(const char* name) {
    return reinterpret_cast<T>(host->resolve_symbol(host->context, name));
}

void log(const std::string& line) {
    std::ofstream(data / "measurements.txt", std::ios::app) << line << '\n';
}

void observeParseV16(const void* input, uint32_t mode, uint32_t flags, void* out) {
    originalParseV16(input, mode, flags, out);
    const auto* result = static_cast<const unsigned char*>(out);
    const auto count = raw::readU64(result, 8);
    const auto* payload = raw::readPointer(result, 16);
    std::ostringstream line;
    line << "parse v16 mode=" << mode << " flags=" << flags << " count=" << count;
    if (count && count < 100000 && payload) {
        MEMORY_BASIC_INFORMATION region{};
        if (VirtualQuery(payload, &region, sizeof(region))) {
            const auto available = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize -
                reinterpret_cast<uintptr_t>(payload);
            line << " available=" << available << " required=" << 8 + 0x238 * count
                 << " protection=" << region.Protect;
        }
        if (raw::readableRegion(payload, 8 + 0x238 * count)) {
            line << " kinds=";
            for (uint64_t index = 0; index < count && index < 32; ++index) {
                const auto* record = payload + 8 + 0x238 * index;
                line << ' ' << unsigned(record[0]);
                if (raw::readI16(record, 4) == 22 && (raw::readI16(record, 2) == -28 || raw::readI16(record, 2) == -20))
                    line << '(' << raw::readU64(record, 8) << '/' << raw::readU64(record, 0xe0) << '/'
                         << raw::readU64(record, 0xe8) << ')';
            }
        }
    }
    log(line.str());
}

void observeIndexError(int64_t index, int64_t last) {
    if (clipboardThread.load(std::memory_order_relaxed) == GetCurrentThreadId() && last == 124 && index > last) {
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        void* stack[10]{};
        const auto count = CaptureStackBackTrace(0, 10, stack, nullptr);
        std::ostringstream line;
        line << (selectionControl ? "selection" : "clipboard") << " native IndexDefect index="
             << index << " high=" << last << " exe-relative stack=";
        for (USHORT frame = 0; frame < count; ++frame) {
            MEMORY_BASIC_INFORMATION region{};
            if (VirtualQuery(stack[frame], &region, sizeof(region)) &&
                reinterpret_cast<uintptr_t>(region.AllocationBase) == base)
                line << " 0x" << std::hex << (reinterpret_cast<uintptr_t>(stack[frame]) - base);
        }
        log(line.str());
        std::ofstream(data / "done.txt") << "FAIL\n";
        // End this disposable process before Nim opens the modal dialog.
        ExitProcess(86);
    }
    originalIndexError(index, last);
}

bool observeSize(void* board, int64_t index) {
    ++sizeCalls;
    raw::Arrays arrays;
    auto fields = [&] {
        if (!raw::readArrays(board, arrays) || index < 0 || uint64_t(index) >= arrays.components)
            return std::string("missing");
        const auto* record = arrays.componentData + raw::kRecordHeader + index * raw::kComponentStride;
        return std::to_string(record[0]) + "/" + std::to_string(raw::readU64(record, 0xe0)) + "/" +
            std::to_string(raw::readU64(record, 0xe8)) + "/" + std::to_string(raw::readU64(record, 0xf0));
    };
    auto wireWidths = [&] {
        std::string widths;
        for (uint64_t n = 0; n < arrays.wires; ++n)
            widths += "/" + std::to_string(raw::readU32(arrays.wireData + 8 + n * raw::kWireStride, 0x30));
        return widths;
    };
    const auto before = fields();
    const auto wiresBefore = wireWidths();
    const bool result = originalSize(board, index);
    if (result && before.rfind(std::to_string(fixtureKind) + '/', 0) == 0) ++fixtureEdits;
    log("Bit size native handler request=" + std::to_string(*requestedWidth) + " kind/e0/e8/f0 before=" +
        before + " after=" + fields() + " returned=" + std::to_string(result) +
        " wire widths before=" + wiresBefore + " after=" + wireWidths());
    return result;
}

void cursor(int action, bool down) {
    void* io = getIo();
    Point display{};
    memcpy(&display, static_cast<unsigned char*>(io) + 8, sizeof(display));
    Point uv{};
    if (action == -1) uv = {203.f / 1280.f, 307.f / 800.f};
    else if (action == -2) uv = worldToScreen({-18.f, 8.f}); // NOT output
    else if (action == -3) uv = worldToScreen({-13.f, 8.f}); // Splitter x2 input
    else if (action == -4) uv = {203.f / 1280.f, 117.f / 800.f}; // original simulation Step button
    else if (action == -5) uv = {203.f / 1280.f, 211.f / 800.f}; // Selection tool
    else if (action == -6) uv = worldToScreen({0.f, 22.f}); // clipboard destination
    else if (action == -7) uv = {251.f / 1280.f, 211.f / 800.f}; // original Delete tool
    else uv = worldToScreen({float(column(static_cast<size_t>(action))), float(row(static_cast<size_t>(action)))});
    mousePosition(io, uv.x * display.x, uv.y * display.y);
    mouseButton(io, 0, down);
}

[[maybe_unused]] void selectionPoint(Point point, int button) {
    void* io = getIo();
    Point display{};
    memcpy(&display, static_cast<unsigned char*>(io) + 8, sizeof(display));
    const auto uv = worldToScreen(point);
    mousePosition(io, uv.x * display.x, uv.y * display.y);
    if (button >= 0) mouseButton(io, 0, button != 0);
}

bool measureSelection(unsigned step, const raw::Arrays& arrays, const void* board) {
    struct Target { int x; int y; uint8_t kind; };
    const std::array<Target, 7> targets{{
        {-28, 8, 4}, {-20, 8, 0x12}, {-28, 22, 125}, {-20, 22, 125},
        {-12, 22, 126}, {-4, 22, 127}, {4, 22, 128},
    }};
    if (step < 2) {
        cursor(-5, step == 0);
        return true;
    }
    const auto test = (step - 2) / 5;
    const auto part = (step - 2) % 5;
    const bool mixed = test == targets.size();
    const bool clear = test > targets.size();
    const auto target = mixed || clear ? Target{0,0,0} : targets[test];
    const Point start = mixed ? Point{-30,7} : clear ? Point{-26,29}
        : Point{static_cast<float>(target.x), static_cast<float>(target.y)};
    const Point finish = mixed ? Point{-3,23} : start;
    if (part == 0) {
        if (clear) {
            for (uint64_t index = 0; index < arrays.components; ++index) {
                const auto* record = arrays.componentData + 8 + index * raw::kComponentStride;
                if (record[0] == 4 && raw::readI16(record, 2) == -28 && raw::readI16(record, 4) == 8) {
                    if (selectionUi) {
                        const uint32_t point = uint16_t(-28) | (uint32_t(uint16_t(8)) << 16);
                        selectRange(board, point, point);
                    } else {
                        selectComponent(index, record);
                    }
                    break;
                }
            }
        } else {
            clearSelections();
        }
        if (selectionUi)
            log("selection ui t=" + std::to_string(GetTickCount64() - probeStart) +
                " test=" + std::to_string(test) + " after-clear=" +
                std::to_string(selectionModel.selectedComponentCount()));
    }
    if (part == 1) {
        if (clear) {
            clearSelections();
        } else if (selectionUi) {
            const auto pack = [](Point point) {
                return uint32_t(uint16_t(static_cast<int16_t>(point.x))) |
                       (uint32_t(uint16_t(static_cast<int16_t>(point.y))) << 16);
            };
            selectRange(board, pack(start), pack(finish));
        } else if (mixed) {
            for (uint64_t index = 0; index < arrays.components; ++index) {
                const auto* record = arrays.componentData + 8 + index * raw::kComponentStride;
                const int x = raw::readI16(record, 2), y = raw::readI16(record, 4);
                if (record[0] && x >= -30 && x <= -3 && (y == 8 || y == 22))
                    selectComponent(index, record);
            }
        } else {
            for (uint64_t index = 0; index < arrays.components; ++index) {
                const auto* record = arrays.componentData + 8 + index * raw::kComponentStride;
                if (record[0] == target.kind && raw::readI16(record, 2) == target.x &&
                    raw::readI16(record, 4) == target.y) {
                    selectComponent(index, record);
                    break;
                }
            }
        }
        if (selectionUi)
            log("selection ui t=" + std::to_string(GetTickCount64() - probeStart) +
                " test=" + std::to_string(test) + " after-move/select=" +
                std::to_string(selectionModel.selectedComponentCount()));
    }
    if ((part == 2 || part == 3) && selectionUi)
        log("selection ui t=" + std::to_string(GetTickCount64() - probeStart) +
            " test=" + std::to_string(test) + " after-step=" + std::to_string(part) +
            " count=" + std::to_string(selectionModel.selectedComponentCount()));
    if (part != 4) return true;
    size_t count = 0;
    size_t mismatches = 0;
    std::string selectedList;
    for (uint64_t index = 0; index < arrays.components; ++index) {
        const auto* record = arrays.componentData + 8 + index * raw::kComponentStride;
        if (record[0] == 0) continue;
        const int x = raw::readI16(record, 2), y = raw::readI16(record, 4);
        const bool expected = mixed ? x >= -30 && x <= -3 && (y == 8 || y == 22)
            : !clear && x == target.x && y == target.y && record[0] == target.kind;
        const bool selected = selectionModel.isComponentSelected(index);
        if (expected != selected) {
            log("selection mismatch test=" + std::to_string(test) + " kind=" + std::to_string(record[0]) +
                " x=" + std::to_string(x) + " y=" + std::to_string(y) +
                " expected=" + std::to_string(expected) + " selected=" + std::to_string(selected));
            ++mismatches;
        }
        if (selectionModel.isComponentSelected(index)) {
            ++count;
            selectedList += " [" + std::to_string(index) + ":" + std::to_string(record[0]) + "@" +
                            std::to_string(x) + "," + std::to_string(y) + "]";
        }
    }
    const auto expectedCount = mixed ? 8u : clear ? 0u : 1u;
    log("selection test=" + std::to_string(test) + " kind=" + std::to_string(target.kind) +
        " count=" + std::to_string(count) + " native=" + std::to_string(selectionModel.selectedComponentCount()) +
        " mismatches=" + std::to_string(mismatches) + " selected=" + selectedList);
    return mismatches == 0 && count == expectedCount && selectionModel.selectedComponentCount() == count;
}

void shortcut(int key, bool down, bool control = false, bool shift = false) {
    constexpr int leftCtrl = 527;
    constexpr int leftShift = 528;
    constexpr int modCtrl = 1 << 12;
    constexpr int modShift = 1 << 13;
    void* io = getIo();
    if (control && down) {
        keyEvent(io, modCtrl, true);
        keyEvent(io, leftCtrl, true);
    }
    if (shift && down) {
        keyEvent(io, modShift, true);
        keyEvent(io, leftShift, true);
    }
    keyEvent(io, key, down);
    if (shift && !down) {
        keyEvent(io, leftShift, false);
        keyEvent(io, modShift, false);
    }
    if (control && !down) {
        keyEvent(io, leftCtrl, false);
        keyEvent(io, modCtrl, false);
    }
}

bool injectFixtureMarkers() {
    // Borrow only the registered fixture's process-owned prototype and mutate
    // its existing pin storage before any instance can reach codegen.
    const auto* p = prototypeAt(prototypes, fixtureKind);
    if (!p || !tc::prototypeNameCStr(*p) || std::strcmp(tc::prototypeNameCStr(*p), "Phase 0 gate") ||
        tc::prototypeInputCount(*p) != 1 || tc::prototypeOutputCount(*p) != 1) return false;
    auto set = [](const tc::TCPin* pin, uint64_t value) {
        if (!pin || tc::pinWordSizeRaw(*pin) != 1) return false;
        memcpy(const_cast<unsigned char*>(reinterpret_cast<const unsigned char*>(pin->bytes)) + 0x10,
               &value, sizeof(value));
        return true;
    };
    if (!set(tc::prototypeInputPin(*p, 0), 0x7ffffffffffffffe) ||
        !set(tc::prototypeOutputPin(*p, 0), 0x7fffffffffffffff)) return false;
    const auto* notPrototype = prototypeAt(prototypes, 0x12);
    log("resize prototype byte0 fixture=" + std::to_string(p->bytes[0]) + " NOT=" +
        std::to_string(notPrototype->bytes[0]));
    if (enableWidth) {
        const_cast<tc::TCPrototype*>(p)->bytes[0] = notPrototype->bytes[0];
        log("fixture prototype byte0 copied from NOT for this run");
    }
    const auto in = inputWidth(fixtureKind, 0, 3);
    const auto out = outputWidth(fixtureKind, 0, 3);
    log("independent injected markers kind=" + std::to_string(fixtureKind) +
        " queried at base 3: input=" + std::to_string(in) + " output=" + std::to_string(out));
    return in == 6 && out == 3;
}

bool findPresenterSlot() {
    const auto logPath = data.parent_path().parent_path() / "loader.log";
    std::ifstream file(logPath);
    if (!file) return false;
    const std::string text((std::istreambuf_iterator<char>(file)), {});
    const auto at = text.find("Scene context ");
    if (at == std::string::npos) return false;
    unsigned long long context = 0, slot = 0, upgrade = 0;
    if (std::sscanf(text.c_str() + at, "Scene context 0x%llx; presenter slot would be 0x%llx; upgrade=0x%llx",
                    &context, &slot, &upgrade) != 3) return false;
    presenterSlot = reinterpret_cast<void*>(static_cast<uintptr_t>(slot));
    return presenterSlot != nullptr;
}

void markers() {
    for (auto name : {"AUTO_SIZE__modelZmodel95types_u54", "VARIABLE_WIDTH__modelZmodel95types_u23",
                      "VARIABLE_WIDTH2__modelZmodel95types_u28", "VARIABLE_WIDTH4__modelZmodel95types_u33",
                      "VARIABLE_WIDTH8__modelZmodel95types_u38", "VARIABLE_WIDTH_ALT__modelZmodel95types_u43",
                      "MEM_VARIABLE_WIDTH__modelZmodel95types_u18"}) {
        auto* ptr = symbol<const unsigned char*>(name);
        std::ostringstream line;
        line << name << '=';
        if (ptr) line << "0x" << std::hex << raw::readU64(ptr, 0);
        else line << "unresolved";
        log(line.str());
    }
    for (auto kind : kinds) {
        std::ostringstream line;
        line << "clamp kind=0x" << std::hex << unsigned(kind) << std::dec;
        for (int64_t requested : {-1, 0, 1, 2, 3, 5, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 65, 100})
            line << ' ' << requested << ':' << clampWidth(kind, requested, false);
        log(line.str());
    }
}

bool samples(const char* phase, const raw::Arrays& arrays) {
    using namespace tc;
    size_t seen = 0;
    for (uint64_t i = 0; i < arrays.components; ++i) {
        const auto* record = arrays.componentData + raw::kRecordHeader + i * raw::kComponentStride;
        const auto kind = record[0];
        const auto x = raw::readI16(record, 2);
        if (x < x0 || (x - x0) % step != 0) continue;
        auto expected = static_cast<size_t>((x - x0) / step);
        if (kind == fixtureKind) expected += 8;
        if (expected >= kinds.size() || kind != kinds[expected] || raw::readI16(record, 4) != row(expected)) continue;
        ++seen;
        const auto base = static_cast<int64_t>(raw::readU64(record, 0xe0));
        std::ostringstream line;
        line << phase << " index=" << i << " kind=0x" << std::hex << unsigned(kind) << std::dec
             << " id=" << raw::readU64(record, 8) << " xy=" << x << ',' << row(expected) << " rot=" << unsigned(record[6])
             << " e0/e8/f0=" << base << '/' << static_cast<int64_t>(raw::readU64(record, 0xe8))
             << '/' << static_cast<int64_t>(raw::readU64(record, 0xf0))
             << " settings=" << raw::readU64(record, 0xa8);
        const auto settingCount = raw::readU64(record, 0xa8);
        if (settingCount <= 16) {
            for (uint64_t slot = 0; slot < settingCount; ++slot) line << ':' << getSetting(slot, record);
        }
        TCPrototype prototype{};
        if (kind == fixtureKind) prototype = *prototypeAt(prototypes, kind);
        else if (!model.cloneBuiltinPrototype(kind, prototype)) return false;
        line << " footprint=" << raw::readU64(reinterpret_cast<const unsigned char*>(prototype.bytes), 0x48)
             << '/' << raw::readU64(reinterpret_cast<const unsigned char*>(prototype.bytes), 0x58);
        // Preserve the actual query return even when it is a sentinel.
        for (bool input : {true, false}) {
            const auto count = input ? prototypeInputCount(prototype) : prototypeOutputCount(prototype);
            line << (input ? " in=" : " out=") << count;
            for (uint16_t p = 0; p < count; ++p) {
                const auto* pin = input ? prototypeInputPin(prototype, p) : prototypeOutputPin(prototype, p);
                const auto pos = pinPoint(*pin);
                const auto resolve = input ? inputWidth : outputWidth;
                line << " (" << pos.x << ',' << pos.y << ",0x" << std::hex << pinWordSizeRaw(*pin) << std::dec
                     << ":base=" << resolve(kind, p, base) << ",3=" << resolve(kind, p, 3) << ')';
            }
        }
        log(line.str());
    }
    for (uint64_t i = 0; i < arrays.wires; ++i) {
        const auto* wire = arrays.wireData + raw::kRecordHeader + i * raw::kWireStride;
        std::ostringstream line;
        line << phase << " wire index=" << i << " from=" << raw::readI16(wire, 0x18) << ',' << raw::readI16(wire, 0x1a)
             << " to=" << raw::readI16(wire, 0x1c) << ',' << raw::readI16(wire, 0x1e)
             << " width=" << raw::readU32(wire, 0x30) << " state=" << raw::readU64(wire, 0x38);
        log(line.str());
    }
    return seen == kinds.size();
}

void counter(const char* phase, const raw::Arrays& arrays) {
    if (!measureCounter) return;
    for (uint64_t index = 0; index < arrays.components; ++index) {
        const auto* record = arrays.componentData + 8 + index * raw::kComponentStride;
        if (record[0] != 0x26 || raw::readI16(record, 2) != column(6) || raw::readI16(record, 4) != row(6)) continue;
        const auto width = raw::readU64(record, 0xe0);
        const auto id = raw::readU64(record, 8);
        std::ifstream file("native-logic-source.txt");
        const std::string source((std::istreambuf_iterator<char>(file)), {});
        const auto block = source.rfind("com_counter " + std::to_string(width) + ' ' + std::to_string(id));
        const std::string term = "load(<U" + std::to_string(width) + ">, #SIMULATION_STATE + ";
        const auto slot = block == source.npos ? source.npos : source.find(term, block);
        if (slot == source.npos || width == 0 || width > 64) {
            log(std::string("Counter ") + phase + " missing compiled state slot");
            return;
        }
        const auto offset = std::strtoull(source.c_str() + slot + term.size(), nullptr, 10);
        const tc::simulation::Channel channel{sizeof(channel), TCSIM_CHANNEL_VERSION_1, id, offset, uint32_t(width), 0};
        int64_t cycle = -1;
        uint64_t amount = 0;
        uint32_t stable = 0;
        const int status = tc::simulation::sample(simulation, &channel, 1, &amount, &cycle, &stable);
        log(std::string("Counter ") + phase + " id=" + std::to_string(id) + " width=" + std::to_string(width) +
            " offset=" + std::to_string(offset) + " cycle=" + std::to_string(cycle) +
            " value=" + std::to_string(amount) + " stable=" + std::to_string(stable) + " status=" + std::to_string(status));
        return;
    }
}

const unsigned char* componentAt(const raw::Arrays& arrays, uint8_t kind, int x, int y) {
    for (uint64_t index = 0; index < arrays.components; ++index) {
        const auto* record = arrays.componentData + 8 + index * raw::kComponentStride;
        if (record[0] == kind && raw::readI16(record, 2) == x && raw::readI16(record, 4) == y) return record;
    }
    return nullptr;
}
const unsigned char* fixtureAt(const raw::Arrays& arrays, int x) {
    return componentAt(arrays, fixtureKind, x, row(9));
}
const unsigned char* componentById(const raw::Arrays& arrays, uint64_t id) {
    for (uint64_t index = 0; index < arrays.components; ++index) {
        const auto* record = arrays.componentData + 8 + index * raw::kComponentStride;
        if (record[0] && raw::readU64(record, 8) == id) return record;
    }
    return nullptr;
}

bool deleteProbe(unsigned step, const raw::Arrays& arrays, const TCGameHandle& board) {
    static uint64_t originalId = 0;
    static std::array<uint64_t, 2> settings{};
    static int64_t width = 0;
    const auto* target = fixtureAt(arrays, column(9));
    const auto* peer = fixtureAt(arrays, column(8));
    if (!peer || raw::readU64(peer, 0xa8) != 2 || getSetting(0, peer) != 109 || getSetting(1, peer) != 209)
        return false;
    switch (step) {
    case 0:
        if (!target || raw::readU64(target, 0xa8) != 2) return false;
        originalId = raw::readU64(target, 8);
        settings = {getSetting(0, target), getSetting(1, target)};
        width = static_cast<int64_t>(raw::readU64(target, 0xe8));
        log("delete baseline id=" + std::to_string(originalId) + " settings=" +
            std::to_string(settings[0]) + ':' + std::to_string(settings[1]) + " width=" + std::to_string(width));
        cursor(-7, true);
        break;
    case 1: cursor(-7, false); break;
    case 2: cursor(9, true); break;
    case 3: cursor(9, false); break;
    case 4: {
        log(std::string("delete target absent=") + (target ? "0" : "1"));
        if (target) return false;
        TCCommandV2 command{};
        command.size = sizeof(command);
        command.type = TC_COMMAND_BOARD_UNDO;
        command.subject = board;
        uint64_t request = 0;
        return commands.submit(commands.context, &command, &request) == 0;
    }
    case 5: {
        if (!target || raw::readU64(target, 0xa8) != 2) return false;
        const auto id = raw::readU64(target, 8);
        const auto a = getSetting(0, target);
        const auto b = getSetting(1, target);
        const auto restoredWidth = static_cast<int64_t>(raw::readU64(target, 0xe8));
        log("delete undo id=" + std::to_string(id) + " settings=" +
            std::to_string(a) + ':' + std::to_string(b) + " width=" + std::to_string(restoredWidth));
        return id == originalId && a == settings[0] && b == settings[1] && restoredWidth == width;
    }
    case 6: {
        TCCommandV2 command{};
        command.size = sizeof(command);
        command.type = TC_COMMAND_BOARD_REDO;
        command.subject = board;
        uint64_t request = 0;
        const int status = commands.submit(commands.context, &command, &request);
        log("delete redo status=" + std::to_string(status));
        return status == 0;
    }
    case 7: {
        const bool absent = target == nullptr;
        log(std::string("delete redo target absent=") + (absent ? "1" : "0"));
        return absent;
    }
    }
    return true;
}

bool clipboardProbe(unsigned step, const raw::Arrays& arrays, const TCGameHandle& board) {
    static uint64_t pastedId = 0;
    static uint64_t sourceId = 0;
    static uint64_t peerId = 0;
    static uint64_t sourceSettings0 = 0, sourceSettings1 = 0;
    static int64_t sourceWidth = 0;
    static int copyX = 0, copyY = 0;
    constexpr int keyC = 548, keyV = 567;
    const uint8_t sourceKind = clipboardOriginal ? 0x12 : fixtureKind;
    const int sourceIndex = clipboardOriginal ? 1 : 9;
    const int sourceX = column(sourceIndex), sourceY = row(sourceIndex);
    switch (step) {
    case 0: cursor(-5, true); break;
    case 1: cursor(-5, false); break;
    case 2: cursor(sourceIndex, true); break;
    case 3: cursor(sourceIndex, false); break;
    case 4:
        log("clipboard selection count=" + std::to_string(selectionModel.selectedComponentCount()));
        if (!clipboardOriginal) {
            const auto* peer = componentAt(arrays, fixtureKind, column(8), row(8));
            if (!peer) { log("clipboard peer missing"); return false; }
            peerId = raw::readU64(peer, 8);
        }
        shortcut(keyC, true, true);
        break;
    case 5: shortcut(keyC, false, true); break;
    case 6: shortcut(keyV, true, true); break;
    case 7: shortcut(keyV, false, true); break;
    case 8:
    case 9:
        break;
    case 10: cursor(-6, true); break;
    case 11: cursor(-6, false); break;
    case 12: {
        const auto* source = componentAt(arrays, sourceKind, sourceX, sourceY);
        const unsigned char* copy = nullptr;
        for (uint64_t index = 0; index < arrays.components; ++index) {
            const auto* candidate = arrays.componentData + 8 + index * raw::kComponentStride;
            if (candidate[0] == sourceKind && raw::readU64(candidate, 8) != 0 &&
                raw::readU64(candidate, 8) != raw::readU64(source, 8) &&
                raw::readU64(candidate, 8) != peerId) {
                copy = candidate;
                break;
            }
        }
        if (!source || !copy) { log("clipboard copy missing at requested destination"); return false; }
        pastedId = raw::readU64(copy, 8);
        sourceId = raw::readU64(source, 8);
        sourceSettings0 = getSetting(0, source);
        sourceSettings1 = getSetting(1, source);
        sourceWidth = static_cast<int64_t>(raw::readU64(source, 0xe8));
        copyX = raw::readI16(copy, 2);
        copyY = raw::readI16(copy, 4);
        log("clipboard pasted id=" + std::to_string(pastedId) + " from id=" + std::to_string(raw::readU64(source, 8)) +
            " at=" + std::to_string(copyX) + "," + std::to_string(copyY) +
            " settings=" + std::to_string(raw::readU64(copy, 0xa8)) + ':' + std::to_string(getSetting(0, copy)) + ':' +
            std::to_string(getSetting(1, copy)) + " word_size=" + std::to_string(raw::readU64(copy, 0xe0)));
        if (pastedId == 0 || pastedId == sourceId) return false;
        if (raw::readU64(copy, 0xa8) != raw::readU64(source, 0xa8) ||
            getSetting(0, copy) != sourceSettings0 || getSetting(1, copy) != sourceSettings1 ||
            static_cast<int64_t>(raw::readU64(copy, 0xe8)) != sourceWidth) return false;
        clearSelections();
        uint64_t copyIndex = 0;
        for (; copyIndex < arrays.components; ++copyIndex) {
            const auto* candidate = arrays.componentData + 8 + copyIndex * raw::kComponentStride;
            if (raw::readU64(candidate, 8) == pastedId) break;
        }
        if (copyIndex >= arrays.components) return false;
        selectComponent(copyIndex, copy);
        log("clipboard selected pasted index=" + std::to_string(copyIndex) +
            " count=" + std::to_string(selectionModel.selectedComponentCount()));
        if (clipboardPasteOnly) std::ofstream(data / "done.txt") << "PASS\n";
        break;
    }
    case 13: cursor(-7, true); break;
    case 14:
        cursor(-7, false);
        log("clipboard delete tool count=" + std::to_string(selectionModel.selectedComponentCount()));
        break;
    case 15: selectionPoint({static_cast<float>(copyX), static_cast<float>(copyY)}, 1); break;
    case 16:
        selectionPoint({static_cast<float>(copyX), static_cast<float>(copyY)}, -1);
        log("clipboard delete click count=" + std::to_string(selectionModel.selectedComponentCount()));
        break;
    case 17: {
        log(std::string("clipboard target present after delete=") +
            (componentById(arrays, pastedId) ? "1" : "0") +
            " source present=" + (componentById(arrays, sourceId) ? "1" : "0"));
        if (componentById(arrays, pastedId)) {
            log("clipboard deletion did not remove target");
            return false;
        }
        TCCommandV2 command{};
        command.size = sizeof(command);
        command.type = TC_COMMAND_BOARD_UNDO;
        command.subject = board;
        uint64_t request = 0;
        log("clipboard deletion undo status=" + std::to_string(commands.submit(commands.context, &command, &request)));
        break;
    }
    case 18: {
        const auto* restored = componentById(arrays, pastedId);
        if (!restored) { log("clipboard deletion undo did not restore target"); return false; }
        log("clipboard restored id=" + std::to_string(raw::readU64(restored, 8)) +
            " settings=" + std::to_string(raw::readU64(restored, 0xa8)) + ':' +
            std::to_string(getSetting(0, restored)) + ':' + std::to_string(getSetting(1, restored)));
        return raw::readU64(restored, 8) == pastedId &&
               getSetting(0, restored) == sourceSettings0 &&
               getSetting(1, restored) == sourceSettings1 &&
               static_cast<int64_t>(raw::readU64(restored, 0xe8)) == sourceWidth;
    }
    case 19: {
        TCCommandV2 command{};
        command.size = sizeof(command);
        command.type = TC_COMMAND_BOARD_REDO;
        command.subject = board;
        uint64_t request = 0;
        const int status = commands.submit(commands.context, &command, &request);
        log("clipboard deletion redo status=" + std::to_string(status));
        return status == 0;
    }
    case 20: {
        const bool absent = componentById(arrays, pastedId) == nullptr;
        log(std::string("clipboard redo target absent=") + (absent ? "1" : "0"));
        return absent;
    }
    }
    return true;
}

bool placementProbe(unsigned step, const raw::Arrays& arrays, const TCGameHandle& board) {
    static uint64_t placedId = 0;
    constexpr int x = -24, y = 40;
    const uint8_t kind = placementOriginal ? 4 : fixtureKind;
    switch (step) {
    case 0: {
        TCCommandV2 command{};
        command.size = sizeof(command);
        command.type = TC_COMMAND_BOARD_PLACE_COMPONENT;
        command.subject = board;
        command.kind = kind;
        command.x = x;
        command.y = y;
        uint64_t request = 0;
        const int status = commands.submit(commands.context, &command, &request);
        log("placement history place status=" + std::to_string(status));
        return status == 0;
    }
    case 1: {
        const auto* record = componentAt(arrays, kind, x, y);
        if (!record) { log("placement history place missing"); return false; }
        placedId = raw::readU64(record, 8);
        TCCommandV2 command{};
        command.size = sizeof(command);
        command.type = TC_COMMAND_BOARD_UNDO;
        command.subject = board;
        uint64_t request = 0;
        const int status = commands.submit(commands.context, &command, &request);
        log("placement history undo status=" + std::to_string(status) +
            " id=" + std::to_string(placedId));
        return status == 0;
    }
    case 2: {
        const bool absent = componentById(arrays, placedId) == nullptr;
        log(std::string("placement history undo absent=") + (absent ? "1" : "0"));
        if (!absent) return false;
        TCCommandV2 command{};
        command.size = sizeof(command);
        command.type = TC_COMMAND_BOARD_REDO;
        command.subject = board;
        uint64_t request = 0;
        const int status = commands.submit(commands.context, &command, &request);
        log("placement history redo status=" + std::to_string(status));
        return status == 0;
    }
    case 3: {
        const auto* record = componentById(arrays, placedId);
        log(std::string("placement history redo present=") + (record ? "1" : "0") +
            " same-id=" + std::to_string(record && raw::readU64(record, 8) == placedId));
        if (record) std::ofstream(data / "done.txt") << "PASS\n";
        return record != nullptr;
    }
    }
    return true;
}

bool panelProbe(unsigned step, const void* board) {
    struct Target { uint8_t kind; int x; int y; };
    const std::array<Target, 4> targets{{
        {raw::kCustomComponentKind, -20, 40},
        {fixtureKind, -28, 22}, {fixtureKind, -20, 22},
        {static_cast<uint8_t>(fixtureKind + 1), -12, 22},
    }};
    static Point anchor{};
    if (step == 0) {
        raw::Arrays arrays{};
        if (!raw::readArrays(board, arrays)) return false;
        for (uint64_t index = 0; index < arrays.components; ++index) {
            const auto* record = arrays.componentData + 8 + index * raw::kComponentStride;
            if (record[0] == 4) {
                anchor = {static_cast<float>(raw::readI16(record, 2)),
                          static_cast<float>(raw::readI16(record, 4))};
                selectionPoint(anchor, 1);
                return true;
            }
        }
        return false;
    }
    if (step == 1) {
        selectionPoint(anchor, -1);
        return true;
    }
    const auto targetIndex = step - 2;
    if (targetIndex < targets.size()) {
        if (targetIndex == 0) {
            TCGameHandle handle{};
            const void* raw = nullptr;
            if (boardApi.get_current(boardApi.context, &handle) == TC_HANDLE_OK &&
                host->resolve_game_handle(host->context, &handle, &raw) == TC_HANDLE_OK) {
                raw::Arrays arrays{};
                if (raw::readArrays(raw, arrays)) {
                    for (uint64_t index = 0; index < arrays.components; ++index) {
                        const auto* record = arrays.componentData + 8 + index * raw::kComponentStride;
                        if (record[0] == raw::kCustomComponentKind) {
                            log("panel legacy record index=" + std::to_string(index) +
                                " id=" + std::to_string(raw::readU64(record, 8)) +
                                " custom=" + std::to_string(raw::readU64(record, 0x188)) +
                                " at=" + std::to_string(raw::readI16(record, 2)) + "," +
                                std::to_string(raw::readI16(record, 4)));
                        }
                    }
                }
            }
        }
        clearSelections();
        const auto& target = targets[targetIndex];
        raw::Arrays arrays{};
        if (!raw::readArrays(board, arrays)) return false;
        const auto* record = componentAt(arrays, target.kind, target.x, target.y);
        if (!record) return false;
        uint64_t index = 0;
        for (; index < arrays.components; ++index) {
            if (arrays.componentData + 8 + index * raw::kComponentStride == record) break;
        }
        selectComponent(index, record);
        upgradePresenter(presenterSlot, 0x12);
        log("panel select step=" + std::to_string(step) + " at=" +
            std::to_string(target.x) + "," + std::to_string(target.y) +
            " native=" + std::to_string(selectionModel.selectedComponentCount()));
        return true;
    }
    if (step == targets.size() + 2) {
        if (panelReject) {
            raw::Arrays arrays{};
            if (!raw::readArrays(board, arrays)) return false;
            const auto* record = componentAt(arrays, static_cast<uint8_t>(fixtureKind + 1), -12, 22);
            if (!record) return false;
            uint64_t index = 0;
            for (; index < arrays.components; ++index) {
                if (arrays.componentData + 8 + index * raw::kComponentStride == record) break;
            }
            auto* mutableRecord = const_cast<unsigned char*>(record);
            mutableRecord[0] = raw::kCustomComponentKind;
            const uint64_t missing = UINT64_C(0x1111222233334444);
            std::memcpy(mutableRecord + 0x188, &missing, sizeof(missing));
            clearSelections();
            selectComponent(index, record);
            upgradePresenter(presenterSlot, 0x12);
            log("panel rejected unknown custom=" + std::to_string(missing) +
                " instance=" + std::to_string(raw::readU64(record, 8)));
            return true;
        }
        clearSelections();
        upgradePresenter(presenterSlot, 0x12);
        log("panel cleared native=" +
            std::to_string(selectionModel.selectedComponentCount()));
        std::ofstream(data / "done.txt") << "PASS\n";
        return true;
    }
    if (step == targets.size() + 3 && panelReject) {
        raw::Arrays arrays{};
        if (!raw::readArrays(board, arrays)) return false;
        for (uint64_t index = 0; index < arrays.components; ++index) {
            auto* record = const_cast<unsigned char*>(
                arrays.componentData + 8 + index * raw::kComponentStride);
            if (record[0] == raw::kCustomComponentKind &&
                raw::readU64(record, 0x188) == UINT64_C(0x1111222233334444)) {
                record[0] = static_cast<uint8_t>(fixtureKind + 1);
                const uint64_t zero = 0;
                std::memcpy(record + 0x188, &zero, sizeof(zero));
            }
        }
        clearSelections();
        upgradePresenter(presenterSlot, 0x12);
        std::ofstream(data / "done.txt") << "PASS\n";
        return true;
    }
    return true;
}

bool panelLifecycleProbe(unsigned step, const TCGameHandle& board, const void* boardRaw) {
    static uint64_t instance = 0;
    static Point target{};
    raw::Arrays arrays{};
    if (!raw::readArrays(boardRaw, arrays)) return false;

    switch (step) {
    case 0: {
        const auto* record = componentAt(arrays, 4, column(0), row(0));
        if (!record) return false;
        clearSelections();
        uint64_t index = 0;
        for (; index < arrays.components; ++index) {
            if (arrays.componentData + 8 + index * raw::kComponentStride == record) break;
        }
        selectComponent(index, record);
        upgradePresenter(presenterSlot, 0x12);
        selectionPoint({static_cast<float>(raw::readI16(record, 2)),
                       static_cast<float>(raw::readI16(record, 4))}, 1);
        log("panel lifecycle prime-original id=" + std::to_string(raw::readU64(record, 8)));
        return true;
    }
    case 1:
        selectionPoint({static_cast<float>(column(0)), static_cast<float>(row(0))}, -1);
        return true;
    case 2: {
        const auto* record = componentAt(arrays, fixtureKind, -28, 22);
        if (!record) return false;
        instance = raw::readU64(record, 8);
        target = {static_cast<float>(raw::readI16(record, 2)),
                  static_cast<float>(raw::readI16(record, 4))};
        clearSelections();
        uint64_t index = 0;
        for (; index < arrays.components; ++index) {
            if (arrays.componentData + 8 + index * raw::kComponentStride == record) break;
        }
        selectComponent(index, record);
        upgradePresenter(presenterSlot, 0x12);
        selectionPoint(target, 1);
        log("panel lifecycle before-delete id=" + std::to_string(instance));
        return instance != 0;
    }
    case 3:
        selectionPoint(target, -1);
        return true;
    case 4: {
        const auto* record = componentById(arrays, instance);
        if (!record || !sequenceNew || !sequenceDestroy || !tryDelete) return false;
        uint64_t index = arrays.components;
        for (uint64_t candidate = 0; candidate < arrays.components; ++candidate) {
            if (arrays.componentData + 8 + candidate * raw::kComponentStride == record) {
                index = candidate;
                break;
            }
        }
        if (index >= arrays.components) return false;
        unsigned char indices[16]{}, wires[16]{};
        sequenceNew(indices, 1);
        sequenceNew(wires, 0);
        unsigned char* payload = nullptr;
        std::memcpy(&payload, indices + 8, sizeof(payload));
        if (!payload) return false;
        const int64_t value = static_cast<int64_t>(index);
        std::memcpy(payload + 8, &value, sizeof(value));
        const bool removed = tryDelete(const_cast<void*>(boardRaw), indices, wires);
        sequenceDestroy(indices);
        sequenceDestroy(wires);
        log("panel lifecycle native-delete status=" + std::to_string(removed) +
            " index=" + std::to_string(index));
        return removed;
    }
    case 5: {
        const auto* record = componentById(arrays, instance);
        log(std::string("panel lifecycle after-delete absent=") +
            (record ? "0" : "1") + " id=" + std::to_string(instance));
        return record == nullptr;
    }
    case 6: {
        TCCommandV2 command{};
        command.size = sizeof(command);
        command.type = TC_COMMAND_BOARD_UNDO;
        command.subject = board;
        uint64_t request = 0;
        const int status = commands.submit(commands.context, &command, &request);
        log("panel lifecycle undo status=" + std::to_string(status));
        return status == 0;
    }
    case 7: {
        const auto* record = componentById(arrays, instance);
        if (!record) return false;
        clearSelections();
        uint64_t index = 0;
        for (; index < arrays.components; ++index) {
            if (arrays.componentData + 8 + index * raw::kComponentStride == record) break;
        }
        selectComponent(index, record);
        upgradePresenter(presenterSlot, 0x12);
        selectionPoint(target, 1);
        log("panel lifecycle after-undo-reselect id=" + std::to_string(instance));
        return true;
    }
    case 8:
        selectionPoint(target, -1);
        clearSelections();
        upgradePresenter(presenterSlot, 0x12);
        log("panel lifecycle final-clear id=" + std::to_string(instance));
        std::ofstream(data / "done.txt") << "PASS\n";
        return true;
    }
    return true;
}

bool verifyDynamicPhase(const char* phase, const raw::Arrays& arrays, uint8_t expectedWidth) {
    const int x = column(8), y = row(8);
    const auto* source = componentAt(arrays, fixtureKind, x, y);
    const auto* sink = componentAt(arrays, fixtureKind, column(9), y);
    if (!source || !sink) return false;
    const auto sourceId = raw::readU64(source, 8);
    const auto sinkId = raw::readU64(sink, 8);
    static const auto originalSource = sourceId, originalSink = sinkId;
    const auto base = raw::readU64(source, 0xe0);
    const auto outputBase = raw::readU64(source, 0xe8);
    const auto expectedInput = inputWidth(fixtureKind, 0, base);
    const auto expectedOutput = outputWidth(fixtureKind, 0, outputBase);
    std::ifstream file("native-logic-source.txt");
    const std::string code((std::istreambuf_iterator<char>(file)), {});
    std::ofstream(data / (std::string("dynamic-") + phase + ".si")) << code;
    const std::string type = "U" + std::to_string(expectedWidth);
    const auto entry = "tc_kind" + std::to_string(fixtureKind) + "_evaluate_w" +
        std::to_string(expectedWidth) + "_o" + std::to_string(expectedWidth) + "_";
    const auto signature = "def " + entry + "(a: " + type + ") " + type;
    const bool compiled = code.find(signature) != code.npos &&
        code.find("= " + entry + "(" + type + " (") != code.npos;
    log(std::string("dynamic phase=") + phase + " id=" + std::to_string(sourceId) +
        " sink=" + std::to_string(sinkId) + " e0/e8=" + std::to_string(base) + '/' +
        std::to_string(outputBase) + " input/output=" + std::to_string(expectedInput) + '/' +
        std::to_string(expectedOutput) + " compiled=" + std::to_string(compiled));
    for (uint64_t index = 0; index < arrays.wires; ++index) {
        const auto* wire = arrays.wireData + raw::kRecordHeader + index * raw::kWireStride;
        const auto from = raw::readI16(wire, 0x18), to = raw::readI16(wire, 0x1c);
        if (raw::readI16(wire, 0x1a) != y || raw::readI16(wire, 0x1e) != y ||
            std::min(from, to) != x + 2 || std::max(from, to) != column(9) - 2) continue;
        const auto width = raw::readU32(wire, 0x30);
        const auto offset = raw::readU64(wire, 0x38);
        const tc::simulation::Channel channel{sizeof(channel), TCSIM_CHANNEL_VERSION_1,
            sourceId, offset, expectedWidth, 0};
        uint64_t value = 0;
        int64_t cycle = -1;
        uint32_t stable = 0;
        const auto status = tc::simulation::sample(simulation, &channel, 1, &value, &cycle, &stable);
        log(std::string("dynamic wire phase=") + phase + " width=" + std::to_string(width) +
            " offset=" + std::to_string(offset) + " cycle=" + std::to_string(cycle) +
            " stable=" + std::to_string(stable) + " value=" + std::to_string(value) +
            " status=" + std::to_string(status));
        return arrays.wires == 1 && sourceId == originalSource && sinkId == originalSink &&
            raw::readU64(sink, 0xe0) == 8 && raw::readU64(sink, 0xe8) == 8 && expectedInput == expectedWidth &&
            expectedOutput == expectedWidth && compiled && width == expectedWidth && status == 0 &&
            stable && cycle >= 0 && value == ((uint64_t{1} << expectedWidth) - 1);
    }
    log("dynamic wire missing; total=" + std::to_string(arrays.wires));
    return false;
}

void dynamicFrame(unsigned stage, const raw::Arrays& arrays) {
    constexpr int keyZ = 571;
    const auto stepSimulation = [] {
        const auto status = tc::simulation::runTo(simulation, tc::simulation::cycle(simulation) + 1);
        log("dynamic simulation step status=" + std::to_string(status));
        if (status != TC_SIMULATION_OK) std::ofstream(data / "done.txt") << "FAIL\n";
    };
    if (reopen) {
        if (stage == 0) stepSimulation();
        if (stage == 2)
            std::ofstream(data / "done.txt") << (verifyDynamicPhase("reopened", arrays, 3) ? "PASS\n" : "FAIL\n");
        return;
    }
    switch (stage) {
    case 5: case 12: case 17: case 21:
        stepSimulation();
        return;
    case 6: case 13:
        return;
    case 8: case 9:
        cursor(-1, stage == 8);
        return;
    case 10: case 11:
        *requestedWidth = 3;
        cursor(8, stage == 10);
        return;
    case 15: case 16:
        shortcut(keyZ, stage == 15, true);
        return;
    case 19: case 20:
        shortcut(keyZ, stage == 19, true, true);
        return;
    }
    const bool baseline = stage == 7 || stage == 18;
    const char* phase = stage == 7 ? "baseline" : stage == 14 ? "edited" : stage == 18 ? "undo" : "redo";
    if (!verifyDynamicPhase(phase, arrays, baseline ? 8 : 3)) {
        samples(phase, arrays);
        std::ofstream(data / "done.txt") << "FAIL\n";
    } else if (stage == 22) {
        *requestedWidth = originalRequest;
        std::ofstream(data / "done.txt") << (fixtureEdits == 1 ? "PASS\n" : "FAIL\n");
    }
}

void frame(void*, const TCFrame*) {
    static unsigned stage = 0;
    static unsigned wireStep = 0;
    static unsigned counterStep = 0;
    static bool postWidthStepReleased = false;
    static uint64_t due = 0;
    const unsigned finalStage = panelLifecycle ? 9 : panelReject ? 9 : panelControl ? 7 : placementControl ? 5 :
                                selectionControl ? 77 : deleteControl ? 38 : clipboardControl ? 56 : 46;
    if (stage > finalStage || GetTickCount64() < due) return;
    TCGameHandle handle{};
    const void* board = nullptr;
    if (boardApi.get_current(boardApi.context, &handle) != TC_HANDLE_OK ||
        host->resolve_game_handle(host->context, &handle, &board) != TC_HANDLE_OK) return;
    raw::Arrays arrays;
    if (!raw::readArrays(board, arrays)) return;
    if (dynamicWidth && (reopen || dynamicEdit || stage > 0)) {
        if (!reopen && !dynamicEdit) {
            if (stage == 1 && samples("setup", arrays)) {
                std::ofstream(data / "done.txt") << "PASS\n";
                ++stage;
            }
            return;
        }
        if (dynamicEdit && stage == 0) {
            originalRequest = *requestedWidth;
            stage = 5;
        }
        if (stage <= (reopen ? 2u : 22u) && !std::filesystem::exists(data / "done.txt")) {
            dynamicFrame(stage++, arrays);
            due = GetTickCount64() + 550;
        }
        return;
    }
    if (reopen && stage == 0) {
        const bool pass = panelControl || samples("reopened", arrays);
        if (panelControl)
            log("reopened panel components=" + std::to_string(arrays.components));
        if (pass && panelControl) {
            stage = 1;
            due = GetTickCount64() + 250;
            return;
        }
        if (pass && selectionControl) {
            stage = 30;
            return;
        }
        std::ofstream(data / "done.txt") << (pass ? "PASS\n" : "FAIL\n");
        stage = finalStage + 1;
        return;
    }
    if (stage == 0) {
        originalRequest = *requestedWidth;
        markers();
        if (!dynamicWidth && !injectFixtureMarkers()) {
            std::ofstream(data / "done.txt") << "FAIL\n";
            stage = finalStage + 1;
            return;
        }
        for (size_t n = 0; n < kinds.size(); ++n) {
            TCCommandV2 command{};
            command.size = sizeof(command);
            command.type = TC_COMMAND_BOARD_PLACE_COMPONENT;
            command.subject = handle;
            command.kind = kinds[n];
            command.x = column(n);
            command.y = row(n);
            uint64_t request = 0;
            auto status = commands.submit(commands.context, &command, &request);
            log("placement kind=" + std::to_string(kinds[n]) + " status=" + std::to_string(status));
        }
        if (selectionControl) {
            for (uint8_t offset : {1, 2, 3}) {
                const uint32_t kind = static_cast<uint32_t>(fixtureKind) + offset;
                TCCommandV2 command{};
                command.size = sizeof(command);
                command.type = TC_COMMAND_BOARD_PLACE_COMPONENT;
                command.subject = handle;
                command.kind = kind;
                command.x = offset == 1 ? -12 : offset == 2 ? -4 : 4;
                command.y = 22;
                command.rotation = offset == 1 ? 1 : offset == 2 ? 3 : 2;
                uint64_t request = 0;
                if (commands.submit(commands.context, &command, &request) != 0) {
                    std::ofstream(data / "done.txt") << "FAIL\n";
                    stage = finalStage + 1;
                    return;
                }
            }
        }
        if (panelControl) {
            TCCommandV2 command{};
            command.size = sizeof(command);
            command.type = TC_COMMAND_BOARD_PLACE_COMPONENT;
            command.subject = handle;
            command.kind = raw::kCustomComponentKind;
            command.custom_prototype_id = UINT64_C(0x454449545f303031);
            command.x = -20;
            command.y = 40;
            uint64_t request = 0;
            const int status = commands.submit(commands.context, &command, &request);
            log("panel legacy placement status=" + std::to_string(status));
            if (status != 0) {
                std::ofstream(data / "done.txt") << "FAIL\n";
                stage = finalStage + 1;
                return;
            }
        }
        due = GetTickCount64() + 1600;
    } else if (stage >= 1 && stage <= 9 && panelLifecycle) {
        if (!presenterSlot && !findPresenterSlot()) {
            std::ofstream(data / "done.txt") << "FAIL\n";
            stage = finalStage + 1;
            return;
        }
        if (!panelLifecycleProbe(stage - 1, handle, board)) {
            std::ofstream(data / "done.txt") << "FAIL\n";
            stage = finalStage + 1;
            return;
        }
        due = GetTickCount64() + 2500;
    } else if (stage >= 1 && stage <= 8 && panelControl) {
        if (!presenterSlot && !findPresenterSlot()) {
            std::ofstream(data / "done.txt") << "FAIL\n";
            stage = finalStage + 1;
            return;
        }
        if (!panelProbe(stage - 1, board)) {
            std::ofstream(data / "done.txt") << "FAIL\n";
            stage = finalStage + 1;
            return;
        }
        due = GetTickCount64() + 800;
    } else if (stage >= 1 && stage <= 4 && placementControl) {
        if (!placementProbe(stage - 1, arrays, handle)) {
            std::ofstream(data / "done.txt") << "FAIL\n";
            stage = finalStage + 1;
            return;
        }
        due = GetTickCount64() + 900;
    } else if (stage == 1 && selectionControl && (selectionUi || selectionVisual)) {
        if (!samples("baseline", arrays)) {
            std::ofstream(data / "done.txt") << "FAIL\n";
            stage = finalStage + 1;
            return;
        }
        if (selectionVisual) {
            if (!presenterSlot && !findPresenterSlot()) {
                std::ofstream(data / "done.txt") << "FAIL\n";
                stage = finalStage + 1;
                return;
            }
            clearSelections();
            const uint32_t point = uint16_t(-28) | (uint32_t(uint16_t(22)) << 16);
            selectRange(board, point, point);
            upgradePresenter(presenterSlot, 0x12);
            log("selection visual t=" + std::to_string(GetTickCount64() - probeStart) +
                " kind=125 count=" +
                std::to_string(selectionModel.selectedComponentCount()));
            stage = finalStage - 1;
            due = GetTickCount64() + 5000;
        } else {
            stage = 29;
            due = GetTickCount64() + 250;
        }
    } else if (stage == 1 && wireControl && wireStep < 4) {
        cursor(wireStep < 2 ? -2 : -3, wireStep % 2 == 0);
        ++wireStep;
        due = GetTickCount64() + 200;
        return;
    } else if (stage == 1 && measureCounter && counterStep < 2) {
        cursor(-4, counterStep == 0);
        ++counterStep;
        due = GetTickCount64() + 250;
        return;
    } else if (stage == 1) {
        if (!samples("baseline", arrays)) {
            std::ofstream(data / "done.txt") << "FAIL\n";
            stage = finalStage + 1;
            return;
        }
        for (uint64_t index = 0; index < arrays.components; ++index) {
            auto* record = const_cast<unsigned char*>(arrays.componentData + 8 + index * raw::kComponentStride);
            if (record[0] != fixtureKind || raw::readI16(record, 4) != row(8) || raw::readU64(record, 0xa8) ||
                raw::readPointer(record, 0xb0)) continue;
            // The sequence belongs to this fresh live record. The same native
            // allocator is used by the game's settings copy operation.
            setLength(record + 0xa8, 2);
            if (raw::readU64(record, 0xa8) != 2) continue;
            const auto id = raw::readU64(record, 8);
            log("settings fresh id=" + std::to_string(id) + " values=" + std::to_string(getSetting(0, record)) +
                "/" + std::to_string(getSetting(1, record)));
            setSetting(const_cast<void*>(board), 0, index, 100 + index);
            setSetting(const_cast<void*>(board), 1, index, 200 + index);
            log("settings written id=" + std::to_string(id) + " values=" + std::to_string(getSetting(0, record)) +
                "/" + std::to_string(getSetting(1, record)));
        }
        counter("before step", arrays);
        if (measureCounter) log("Counter step 3 status=" + std::to_string(tc::simulation::step(simulation, 3)));
        cursor(-1, true);
        due = GetTickCount64() + 150;
    } else if (stage == 2) {
        counter("before width edit", arrays);
        cursor(-1, false);
        due = GetTickCount64() + 200;
    } else if (stage <= 22) {
        const auto action = static_cast<int>((stage - 3) / 2);
        const bool down = stage % 2 != 0;
        if (down) *requestedWidth = 3;
        cursor(action, down);
        due = GetTickCount64() + 170;
    } else if (stage == 23) {
        due = GetTickCount64() + 1000;
    } else if (stage == 24 || stage == 26 || stage == 28) {
        samples(stage == 24 ? "edited" : stage == 26 ? "undo" : "redo", arrays);
        if (stage == 24) {
            counter("after width edit", arrays);
            if (measureCounter) cursor(-4, true);
        }
        due = GetTickCount64() + 300;
    } else if (stage == 25 || stage == 27) {
        if (stage == 25 && measureCounter && !postWidthStepReleased) {
            cursor(-4, false);
            postWidthStepReleased = true;
            due = GetTickCount64() + 250;
            return;
        }
        if (stage == 25) counter("after first post-edit step", arrays);
        TCCommandV2 command{};
        command.size = sizeof(command);
        command.type = stage == 25 ? TC_COMMAND_BOARD_UNDO : TC_COMMAND_BOARD_REDO;
        command.subject = handle;
        uint64_t request = 0;
        log("history submit status=" + std::to_string(commands.submit(commands.context, &command, &request)));
        due = GetTickCount64() + 900;
    } else if (stage == 29) {
        *requestedWidth = originalRequest;
        if (!clipboardControl && !deleteControl && !selectionControl) stage = finalStage - 1;
    } else if (stage < finalStage) {
        clipboardThread.store(GetCurrentThreadId(), std::memory_order_relaxed);
        log(std::string(selectionControl ? "selection stage=" : deleteControl ? "delete stage=" : "clipboard stage=") +
            std::to_string(stage - 30));
        const auto pass = selectionControl ? measureSelection(stage - 30, arrays, board)
                                        : deleteControl ? deleteProbe(stage - 30, arrays, handle)
                                        : clipboardProbe(stage - 30, arrays, handle);
        if (!pass) {
            std::ofstream(data / "done.txt") << "FAIL\n";
            stage = finalStage + 1;
            return;
        }
        due = GetTickCount64() + 250;
    } else {
        clipboardThread.store(0, std::memory_order_relaxed);
        const bool acceptedExpected = fixtureEdits == (enableWidth ? 2u : 0u);
        std::ofstream(data / "done.txt") <<
            ((reopen || selectionControl || placementControl ||
              (sizeCalls == kinds.size() && acceptedExpected)) ? "PASS\n" : "FAIL\n");
    }
    ++stage;
}
}

extern "C" TC_MOD_EXPORT int tc_mod_load(const TCHost* h, TCPlugin* plugin) {
    if (!h || !plugin || !h->resolve_symbol || !h->resolve_game_handle || !h->create_hook) return 1;
    host = h;
    probeStart = GetTickCount64();
    const auto enabled = [](const char* name) {
        const auto* value = std::getenv(name);
        return value && std::strcmp(value, "1") == 0;
    };
    reopen = enabled("TC_PHASE0_REOPEN");
    enableWidth = enabled("TC_PHASE0_ENABLE_WIDTH");
    dynamicWidth = enabled("TC_PHASE0_DYNAMIC_WIDTH");
    dynamicEdit = enabled("TC_PHASE0_DYNAMIC_EDIT");
    wireControl = enabled("TC_PHASE0_WIRE_CONTROL");
    measureCounter = enabled("TC_PHASE0_MEASURE_COUNTER");
    clipboardControl = enabled("TC_PHASE0_CLIPBOARD_CONTROL");
    clipboardOriginal = enabled("TC_PHASE0_CLIPBOARD_ORIGINAL");
    clipboardPasteOnly = enabled("TC_PHASE0_CLIPBOARD_PASTE_ONLY");
    placementControl = enabled("TC_PHASE0_PLACEMENT_CONTROL");
    placementOriginal = enabled("TC_PHASE0_PLACEMENT_ORIGINAL");
    panelControl = enabled("TC_PHASE0_PANEL_CONTROL");
    panelReject = enabled("TC_PHASE0_PANEL_REJECT");
    panelLifecycle = enabled("TC_PHASE0_PANEL_LIFECYCLE");
    deleteControl = enabled("TC_PHASE0_DELETE_CONTROL");
    selectionControl = enabled("TC_PHASE0_SELECTION_CONTROL");
    selectionUi = enabled("TC_PHASE0_SELECTION_UI");
    selectionVisual = enabled("TC_PHASE0_SELECTION_VISUAL");
    if (enabled("TC_PHASE0_SHIFT_KIND")) {
        fixtureKind = 126;
        kinds[8] = kinds[9] = fixtureKind;
    }
    data = std::filesystem::u8path(h->data_directory_utf8);
    std::filesystem::create_directories(data);
    if (!model.load(h) || tc::boardService(h, &boardApi) != TC_SERVICE_OK ||
        tc::commandService(h, &commands) != TC_SERVICE_OK ||
        ((measureCounter || dynamicWidth) && !tc::simulation::table(h, &simulation))) return 2;
    inputWidth = symbol<Width>("get_input_word_size__modelZboardZprototype95list_u4196");
    outputWidth = symbol<Width>("get_output_word_size__modelZboardZprototype95list_u4353");
    clampWidth = symbol<Clamp>("get_clamped_word_size__modelZboardZprototype95list_u4478");
    requestedWidth = symbol<int64_t*>("current_word_size__modelZmodel95types_u741");
    getIo = reinterpret_cast<decltype(getIo)>(h->engine_proc(h->context, "igGetIO"));
    mousePosition = reinterpret_cast<decltype(mousePosition)>(h->engine_proc(h->context, "ImGuiIO_AddMousePosEvent"));
    mouseButton = reinterpret_cast<decltype(mouseButton)>(h->engine_proc(h->context, "ImGuiIO_AddMouseButtonEvent"));
    keyEvent = reinterpret_cast<decltype(keyEvent)>(h->engine_proc(h->context, "ImGuiIO_AddKeyEvent"));
    worldToScreen = reinterpret_cast<decltype(worldToScreen)>(h->resolve_alias(h->context, "board.world_to_screen"));
    auto* size = symbol<void*>("set_component_size_to_word_size__presenterZutilitiesZhelper95functions_u5729");
    setLength = symbol<decltype(setLength)>("setLen__modelZsave95mongerZcommon_u4438");
    getSetting = symbol<decltype(getSetting)>("get_setting__presenterZutilitiesZhelper95functions_u2755");
    setSetting = symbol<decltype(setSetting)>("set_setting__presenterZutilitiesZhelper95functions_u2763");
    prototypeAt = symbol<decltype(prototypeAt)>("X5BX5D___modelZboardZprototype95list_u4259");
    prototypes = symbol<const void*>("PROTOTYPES__modelZboardZprototype95list_u3772");
    clearSelections = symbol<decltype(clearSelections)>("clear_selections__modelZboardZboard_u8323");
    selectComponent = symbol<decltype(selectComponent)>("select_component__modelZboardZboard_u9202");
    selectRange = symbol<decltype(selectRange)>("select_range__presenterZuser95inputZboard95ioZactionZdrag95select_u26");
    upgradePresenter = symbol<decltype(upgradePresenter)>("upgrade__presenterZcontext_u2766");
    sequenceDestroy = symbol<decltype(sequenceDestroy)>("eqdestroy___modelZsave95mongerZcommon_u4418");
    sequenceNew = symbol<decltype(sequenceNew)>("newSeq__modelZboardZboard_u5624");
    tryDelete = symbol<decltype(tryDelete)>("try_delete__modelZutilities_u8585");
    std::ostringstream resolved;
    resolved << "resolved width=" << bool(inputWidth && outputWidth && clampWidth) << " requested=" << bool(requestedWidth)
        << " io=" << bool(getIo) << " pos=" << bool(mousePosition) << " button=" << bool(mouseButton)
        << " transform=" << bool(worldToScreen) << " handler=" << bool(size) << " settings=" << bool(setLength && getSetting && setSetting);
    log(resolved.str());
    if (!inputWidth || !outputWidth || !clampWidth || !requestedWidth || !getIo || !mousePosition || !mouseButton ||
        !worldToScreen || !size || !setLength || !getSetting || !setSetting || !prototypeAt || !prototypes ||
        !clearSelections || !selectComponent || !selectRange || !upgradePresenter ||
        !sequenceDestroy || !sequenceNew || !tryDelete) return 3;
    if ((clipboardControl || selectionControl) && !selectionModel.load(h)) return 3;
    if ((clipboardControl || dynamicWidth) && !keyEvent) return 3;
    if (h->create_hook(h->context, size, reinterpret_cast<void*>(&observeSize),
                       reinterpret_cast<void**>(&originalSize))) return 4;
    if (reopen) {
        if (enableWidth && !injectFixtureMarkers()) return 6;
        auto* parse = symbol<void*>("parse__modelZsave95mongerZversionsZv16_u321");
        if (!parse || h->create_hook(h->context, parse, reinterpret_cast<void*>(&observeParseV16),
                                    reinterpret_cast<void**>(&originalParseV16))) return 4;
    }
    if (clipboardControl || deleteControl || selectionControl) {
        auto* indexError = symbol<void*>("raiseIndexError2");
        if (!indexError || h->create_hook(h->context, indexError, reinterpret_cast<void*>(&observeIndexError),
                                         reinterpret_cast<void**>(&originalIndexError))) return 4;
    }
    if (tc::events::subscribe(h, TC_EVENT_SAVE | TC_EVENT_SIM_COMMAND, event, nullptr) != TC_EVENT_OK)
        return 5;
    plugin->on_frame = frame;
    return 0;
}
