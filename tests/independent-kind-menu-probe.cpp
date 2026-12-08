#define TC_KIND_ORACLE_ENTRY run_kind_oracle
#include "kind-oracle-probe.cpp"
#undef TC_KIND_ORACLE_ENTRY
#include "independent-kind-menu-tree.hpp"

namespace {

using ReloadMenu = void(*)(void*, void*, int);
ReloadMenu reloadOriginal = nullptr;
const TCHost* menuHost = nullptr;
constexpr uint8_t registeredKind = 125;
bool foundMenuKind = false;
bool propertiesChecked = false;

bool menuGateProperties() {
    const auto detail = [](const std::string& text) {
        menuHost->log(menuHost->context, ("menu gate: " + text).c_str());
        return false;
    };
    TCBoardApiV6 board{};
    if (tc::boardService(menuHost, &board) != TC_SERVICE_OK) return detail("Board V6 unavailable");
    TCGameHandle current{};
    if (board.get_current(board.context, &current) != TC_HANDLE_OK) return detail("no current board");
    TCGameHandle components[16]{};
    TCGameHandle wires[16]{};
    TCBoardObjectBuffersV1 buffers{};
    buffers.size = sizeof(buffers);
    buffers.version = TC_BOARD_OBJECT_SNAPSHOT_VERSION_1;
    buffers.components = components;
    buffers.component_capacity = std::size(components);
    buffers.wires = wires;
    buffers.wire_capacity = std::size(wires);
    TCBoardObjectSnapshotV1 snapshot{};
    snapshot.size = sizeof(snapshot);
    const int captured = board.capture_objects(board.context, &current, &snapshot, sizeof(snapshot), &buffers);
    if (captured != TC_SNAPSHOT_OK) return detail("board capture status=" + std::to_string(captured));
    const void* original = nullptr;
    const void* extension = nullptr;
    for (size_t i = 0; i < snapshot.component_written; ++i) {
        TCComponentInfoV1 info{};
        info.size = sizeof(info);
        if (board.read_component(board.context, components + i, &info, sizeof(info)) != TC_SNAPSHOT_OK) {
            continue;
        }
        if (info.kind == 4) board.resolve(board.context, components + i, &original);
        if (info.kind != registeredKind) continue;
        board.resolve(board.context, components + i, &extension);
        TCPinInfoV1 pins[3]{};
        TCComponentPinBuffersV1 pinBuffers{};
        pinBuffers.size = sizeof(pinBuffers);
        pinBuffers.version = TC_COMPONENT_PINS_VERSION_1;
        pinBuffers.pins = pins;
        pinBuffers.pin_capacity = 3;
        TCComponentPinsV1 shape{};
        shape.size = sizeof(shape);
        const int pinsRead = board.read_component_pins(
            board.context, components + i, &shape, sizeof(shape), &pinBuffers);
        if (pinsRead != TC_SNAPSHOT_OK ||
            shape.kind != registeredKind || shape.input_count != 2 || shape.output_count != 1 ||
            shape.pin_written != 3 || pins[0].bits != 1 || pins[1].bits != 1 || pins[2].bits != 1) {
            return detail("pin status=" + std::to_string(pinsRead) + " input=" +
                          std::to_string(shape.input_count) + " output=" + std::to_string(shape.output_count));
        }
    }
    using Cost = void*(*)(void*, const void*);
    const auto cost = reinterpret_cast<Cost>(
        menuHost->resolve_symbol(menuHost->context, "get_cost__modelZscores_u2321"));
    if (!cost || !original || !extension) {
        return detail("cost input missing: original=" + std::to_string(original != nullptr) +
                      " extension=" + std::to_string(extension != nullptr));
    }
    bool wired = false;
    for (size_t i = 0; i < snapshot.wire_written; ++i) {
        TCWireEndsV1 ends{};
        ends.size = sizeof(ends);
        if (tc::readWireEnds(&board, wires + i, &ends) != TC_SNAPSHOT_OK) continue;
        for (const auto& end : ends.ends) {
            const void* record = nullptr;
            if ((end.flags & TC_WIRE_END_HAS_COMPONENT) && end.direction == TC_PIN_OUTPUT &&
                board.resolve(board.context, &end.component, &record) == TC_HANDLE_OK &&
                record == extension) wired = true;
        }
    }
    if (!wired) return detail("the fixture wire did not attach to kind 125's output");
    alignas(16) uint64_t originalCost[8]{}, extensionCost[8]{};
    cost(originalCost, original);
    cost(extensionCost, extension);
    if (originalCost[0] != extensionCost[0] || originalCost[1] != extensionCost[1]) {
        return detail("costs " + std::to_string(originalCost[0]) + "/" + std::to_string(originalCost[1]) +
                      " vs " + std::to_string(extensionCost[0]) + "/" + std::to_string(extensionCost[1]));
    }
    using CapturedPath = void(*)(tc::TCNimString*, uint8_t, uint64_t, uint8_t);
    const auto capturedPath = reinterpret_cast<CapturedPath>(
        menuHost->resolve_symbol(menuHost->context, "get_captured_path__presenterZio_u28"));
    const auto release = reinterpret_cast<void(*)(void*)>(
        menuHost->resolve_symbol(menuHost->context, "deallocShared"));
    if (!capturedPath || !release) return detail("native image lookup unavailable");
    const auto asset = [&](uint8_t kind) {
        tc::TCNimString path{};
        capturedPath(&path, kind, 0, 0);
        if (!path.data || !path.length || path.length > 4096) return std::string{};
        const auto* payload = static_cast<const char*>(path.data);
        std::string result(payload + 8, static_cast<size_t>(path.length));
        uint64_t flags = 0;
        std::memcpy(&flags, payload, sizeof(flags));
        if (!(flags & (uint64_t(1) << 62))) release(path.data);
        return result;
    };
    const auto originalAsset = asset(4);
    if (originalAsset.empty() || asset(registeredKind) != originalAsset) {
        return detail("kind 125 did not resolve the original AND image");
    }
    return true;
}

void menuFrame(void* context, const TCFrame* value) {
    frame(context, value);
    if (propertiesChecked || oracle::step != oracle::Step::kDone) return;
    propertiesChecked = true;
    menuHost->log(menuHost->context, menuGateProperties()
        ? "PASS 125 pins, wire, sprite and cost"
        : "FAIL independent kind pin, wire or cost check");
}

void reloadMenu(void* model, void* context, int mode) {
    reloadOriginal(model, context, mode);
    if (!context || foundMenuKind) return;
    const auto kinds = independent_menu_test::kinds(context);
    if (kinds[125] && kinds[126]) {
        foundMenuKind = true;
        menuHost->log(menuHost->context, "PASS original component menu contains kinds 125 and 126");
    }
}

} // namespace

extern "C" TC_MOD_EXPORT int tc_mod_load(const TCHost* h, TCPlugin* plugin) {
    menuHost = h;
    auto* target = h->resolve_symbol(h->context, "reload_component_menu__presenterZutilities_u14192");
    void* trampoline = nullptr;
    if (!target || h->create_hook(h->context, target,
                                 reinterpret_cast<void*>(&reloadMenu), &trampoline) != 0) return 1;
    reloadOriginal = reinterpret_cast<ReloadMenu>(trampoline);
    const auto result = run_kind_oracle(h, plugin);
    if (!result) plugin->on_frame = &menuFrame;
    return result;
}
