#include "../sdk/tc_sim_capture.h"
#include "../sdk/tc_simulation.h"
#include "../sdk/tc_component_types.h"
#include <algorithm>
#include <array>
#define TC_KIND_ORACLE_ENTRY run_kind_oracle
#include "kind-oracle-probe.cpp"
#undef TC_KIND_ORACLE_ENTRY
#include "independent-kind-menu-tree.hpp"

namespace {

constexpr size_t kRows = 128;
constexpr size_t kMaxTruthChannels = 4;
size_t truthChannelCount = 3;
bool stateTrial = false;
bool chainTrial = false;
bool counterTrial = false;
bool dualRamTrial = false;
int secondRamKind = 0;
uint64_t secondRamId = 0;
bool ramOneTrial = false;
bool ramWidthTrial = false;
using GetTestState = int64_t (*)();
GetTestState truthTestState = nullptr;
bool chainSawZero = false;
bool chainSawOne = false;
std::array<bool, 3> counterCycleSeen{};
const unsigned char* const* truthOutputHistory = nullptr;
TCCaptureApiV1 truthCapture{};
TCSimulationApiV2 truthSimulation{};
enum class TruthState { Place, Start, Capture, Pause, ResetCheck, Done };
TruthState truthState = TruthState::Place;
bool fixtureLevelLoaded = false;
double levelRequestedAt = 0;
double captureStartedAt = 0;
double lastCaptureAdvanceAt = 0;
int64_t lastObservedCaptureCycle = -1;
int64_t targetCycle = -1;
double nextRun = 0;
double captureDeadline = 0;
constexpr uint64_t expected[] = {0, 0, 0, 1};
bool seen[4]{};
bool mismatch = false;
std::string details;
bool reopen = false;
uint64_t gateId = 0;
constexpr size_t kHistoryScan = 2304;
std::array<unsigned char, kHistoryScan> seenHistory{};
std::array<TCSimChannelV1, kMaxTruthChannels> timingChannels{};
std::array<uint64_t, kMaxTruthChannels> pausedValues{};
int64_t pausedCycle = -1;
double pauseDeadline = 0;
bool timingAllSeen = false;
bool ramResetChecked = false;
bool resetEvaluationRequested = false;
int64_t flattenedTestState = -2;
double resetDeadline = 0;
using ReloadMenu = void(*)(void*, void*, int);
ReloadMenu reloadMenuOriginal = nullptr;
bool fullMenuSeen = false;

void reloadFullMenu(void* model, void* context, int mode) {
    reloadMenuOriginal(model, context, mode);
    if (fullMenuSeen || !context) return;
    const auto kinds = independent_menu_test::kinds(context);
    if (std::all_of(kinds.begin() + 125, kinds.end(), [](bool found) { return found; })) {
        fullMenuSeen = true;
        logLine("PASS original menu contains all 131 independent kinds");
    }
}

void truthResult(const std::string& report) {
    truthState = TruthState::Done;
    logLine(report);
    const auto pending = data_folder / "truth-table.tmp";
    std::ofstream stream(pending);
    stream << report;
    stream.close();
    if (!stream) {
        logLine("Could not write the truth-table report");
        return;
    }
    std::error_code error;
    std::filesystem::rename(pending, data_folder / "truth-table.txt", error);
    if (error) logLine("Could not publish the truth-table report: " + error.message());
}

void appendHistoryLayout() {
    const auto* history = truthOutputHistory ? *truthOutputHistory : nullptr;
    if (!history) {
        details += "\nhistory=<missing>";
        return;
    }
    details += "\nhistory=";
    size_t printed = 0;
    for (size_t offset = 0; offset < kHistoryScan; ++offset) {
        if (!history[offset]) continue;
        if (printed++) details += ",";
        details += std::to_string(offset) + ":" + std::to_string(history[offset]);
    }
    if (!printed) details += "<zero>";
}

void sampleHistory() {
    const auto* history = truthOutputHistory ? *truthOutputHistory : nullptr;
    if (!history) return;
    for (size_t offset = 0; offset < seenHistory.size(); ++offset)
        seenHistory[offset] |= history[offset];
}

void finalizeTruth() {
    if (stateTrial) {
        details += "\nsim_cycle=" + std::to_string(tc::simulation::cycle(truthSimulation)) +
            " paused_cycle=" + std::to_string(pausedCycle);
        appendHistoryLayout();
        details += "\nhistory_seen=";
        size_t seenCount = 0;
        for (size_t offset = 0; offset < seenHistory.size(); ++offset) {
            if (!seenHistory[offset]) continue;
            if (seenCount++) details += ",";
            details += std::to_string(offset) + ":" + std::to_string(seenHistory[offset]);
        }
        if (!seenCount) details += "<zero>";
    }
    if (chainTrial) {
        details += "\nchain paused=" + std::to_string(pausedValues[2]) +
            " saw_zero=" + std::to_string(chainSawZero) +
            " saw_one=" + std::to_string(chainSawOne);
    }
    if (counterTrial) {
        bool complete = true;
        details += "\ncounter-cycle=";
        for (size_t cycle = 0; cycle < counterCycleSeen.size(); ++cycle) {
            complete = complete && counterCycleSeen[cycle];
            if (cycle) details += ",";
            details += std::to_string(cycle) + ":" +
                (counterCycleSeen[cycle] ? "ok" : "missing");
        }
        if (!complete) mismatch = true;
        details += "\ncounter final=" + std::to_string(pausedValues[2]);
    }
    if (stateTrial && truthTestState) {
        const auto test = ramResetChecked ? flattenedTestState : truthTestState();
        details += "\nflattened_test_state=" + std::to_string(test);
        if (test != 1) mismatch = true;
    }
    truthResult(std::string(timingAllSeen && !mismatch ? "PASS" : "FAIL") +
        " AND truth table kind=" + std::to_string(target_kind) + details + "\n" +
        "gate_id=" + std::to_string(gateId) + " wires=6\n" +
        (dualRamTrial ? "second_gate_id=" + std::to_string(secondRamId) + "\n" : ""));
}

bool truthChannels(std::array<TCSimChannelV1, kMaxTruthChannels>& channels) {
    TCBoardApiV6 board{};
    TCGameHandle current{};
    if (tc::boardService(host, &board) != TC_SERVICE_OK ||
        board.get_current(board.context, &current) != TC_HANDLE_OK) return false;
    TCGameHandle components[32]{}, wires[32]{};
    TCBoardObjectBuffersV1 buffers{};
    buffers.size = sizeof(buffers);
    buffers.version = TC_BOARD_OBJECT_SNAPSHOT_VERSION_1;
    buffers.components = components;
    buffers.component_capacity = std::size(components);
    buffers.wires = wires;
    buffers.wire_capacity = std::size(wires);
    TCBoardObjectSnapshotV1 snapshot{};
    snapshot.size = sizeof(snapshot);
    if (board.capture_objects(board.context, &current, &snapshot, sizeof(snapshot), &buffers) != TC_SNAPSHOT_OK) {
        return false;
    }
    if (snapshot.wire_written != 6) return false;
    for (size_t i = 0; i < snapshot.wire_written; ++i) {
        TCWireEndsV1 ends{};
        ends.size = sizeof(ends);
        if (tc::readWireEnds(&board, wires + i, &ends) != TC_SNAPSHOT_OK) continue;
        for (const auto& end : ends.ends) {
            if (!(end.flags & TC_WIRE_END_HAS_COMPONENT)) continue;
            TCComponentInfoV1 component{};
            component.size = sizeof(component);
            if (board.read_component(board.context, &end.component, &component, sizeof(component)) != TC_SNAPSHOT_OK ||
                component.x != target_x) continue;
            const bool targetGate = component.kind == static_cast<uint32_t>(target_kind) &&
                component.y == target_y;
            const bool secondRam = dualRamTrial &&
                component.kind == static_cast<uint32_t>(secondRamKind) &&
                component.y == target_y - 6;
            const bool chainedGate = chainTrial && component.y == target_y - 6;
            if (!targetGate && !secondRam && !chainedGate) continue;
            if (chainedGate && end.direction != TC_PIN_OUTPUT) continue;
            if (secondRam && end.direction != TC_PIN_OUTPUT) continue;
            if (targetGate) gateId = component.id;
            if (secondRam) secondRamId = component.id;
            size_t channel = end.direction == TC_PIN_OUTPUT
                                 ? ((chainedGate || secondRam) ? 3u : 2u + end.pin_index)
                                 : end.pin_index;
            if (channel >= truthChannelCount) continue;
            TCWireInfoV1 wire{};
            wire.size = sizeof(wire);
            if (board.read_wire(board.context, wires + i, &wire, sizeof(wire)) != TC_SNAPSHOT_OK ||
                !(wire.flags & TC_WIRE_INFO_HAS_STATE_SLOT) || wire.bit_width != 1) continue;
            channels[channel].size = sizeof(TCSimChannelV1);
            channels[channel].version = TCSIM_CHANNEL_VERSION_1;
            channels[channel].bits = 1;
            channels[channel].byte_offset = wire.state_byte_offset;
        }
    }
    if (chainTrial && !channels[1].bits && channels[0].bits)
        channels[1] = channels[0];
    for (size_t i = 0; i < truthChannelCount; ++i) {
        if (!channels[i].bits) return false;
        for (size_t j = 0; j < i; ++j)
            if (channels[i].byte_offset == channels[j].byte_offset && !chainTrial) return false;
    }
    return gateId != 0;
}

void truthFrame(void* context, const TCFrame* value) {
    if (truthState == TruthState::Done) return;
    sampleHistory();
    if (truthState == TruthState::Pause) {
        if (value->time_seconds < pauseDeadline) return;
        std::array<uint64_t, kMaxTruthChannels> after{};
        uint32_t stable = 0;
        const auto sampleStatus = tc::simulation::sample(
            truthSimulation, timingChannels.data(),
            static_cast<uint32_t>(truthChannelCount), after.data(), nullptr, &stable);
        const auto pausedNow = tc::simulation::cycle(truthSimulation);
        if (sampleStatus != TC_SIMULATION_OK || !stable ||
            pausedNow != pausedCycle || after != pausedValues) {
            details += "\npause_check status=" + std::to_string(sampleStatus) +
                " stable=" + std::to_string(stable) +
                " cycle=" + std::to_string(pausedNow) +
                " values=" + std::to_string(pausedValues[0]) + "," +
                std::to_string(pausedValues[1]) + "," + std::to_string(pausedValues[2]) +
                " after=" + std::to_string(after[0]) + "," +
                std::to_string(after[1]) + "," + std::to_string(after[2]);
            mismatch = true;
        }
        if (ramOneTrial || dualRamTrial) {
            flattenedTestState = truthTestState ? truthTestState() : -2;
            if (tc::simulation::reset(truthSimulation) != TC_SIMULATION_OK) {
                mismatch = true;
                finalizeTruth();
                return;
            }
            resetDeadline = value->time_seconds + 0.75;
            truthState = TruthState::ResetCheck;
            return;
        }
        finalizeTruth();
        return;
    }
    if (truthState == TruthState::ResetCheck) {
        if (value->time_seconds < resetDeadline) return;
        if (ramWidthTrial && !resetEvaluationRequested) {
            // A reset leaves the controller at -1 and clears the wire buffer.
            // Evaluate the first cycle to observe the authored array contents.
            if (tc::simulation::cycle(truthSimulation) != -1 ||
                tc::simulation::runTo(truthSimulation, 0) != TC_SIMULATION_OK) {
                truthResult("FAIL could not evaluate the RAM after reset");
                return;
            }
            resetEvaluationRequested = true;
            resetDeadline = value->time_seconds + 0.1;
            return;
        }
        std::array<uint64_t, kMaxTruthChannels> after{};
        uint32_t stable = 0;
        int64_t resetCycle = -1;
        const auto resetStatus = tc::simulation::sample(
            truthSimulation, timingChannels.data(), static_cast<uint32_t>(truthChannelCount),
            after.data(), &resetCycle, &stable);
        if (ramWidthTrial && !stable && value->time_seconds < resetDeadline + 3.0) return;
        details += "\nreset_check cycle=" + std::to_string(resetCycle) +
            " stable=" + std::to_string(stable) +
            " values=" + std::to_string(after[2]) + "," + std::to_string(after[3]);
        // The read-only peer's first cycle checks its three zero-initialized cells.
        const uint64_t expectedPeer = ramWidthTrial && dualRamTrial && secondRamKind != target_kind ? 1 : 0;
        if (resetStatus != TC_SIMULATION_OK || (ramWidthTrial && (!stable || resetCycle != 0)) ||
            after[2] != 0 || (dualRamTrial && after[3] != expectedPeer)) {
            mismatch = true;
        }
        ramResetChecked = true;
        finalizeTruth();
        return;
    }
    if (!fixtureLevelLoaded) {
        if (!sim_model) return;
        using LoadLevel = void(*)(void*, const tc::TCNimString*);
        const auto loadLevel = reinterpret_cast<LoadLevel>(
            host->resolve_symbol(host->context, "load_level__modelZutilities_u7740"));
        if (!loadLevel) {
            truthResult("FAIL the fixture level could not be opened");
            return;
        }
        static struct { uint64_t flags; char name[10]; } payload{
            (uint64_t(1) << 62) | 9u, "bit_adder"
        };
        const tc::TCNimString level{9, &payload};
        fixtureLevelLoaded = true;
        levelRequestedAt = value->time_seconds;
        loadLevel(sim_model, &level);
        return;
    }
    if (truthState == TruthState::Place) {
        if (reopen) {
            recompile();
            if (!recompiled) return;
        } else {
            frame(context, value);
            if (oracle::step != oracle::Step::kDone) return;
        }
        // The asynchronous recompile can still replace the wire offsets.
        nextRun = value->time_seconds + (stateTrial ? 0.1 : 2.0);
        captureDeadline = nextRun + (ramWidthTrial ? 90 : 8);
        truthState = TruthState::Start;
        return;
    }

    if (truthState == TruthState::Start) {
        if (value->time_seconds < nextRun) return;
        std::array<TCSimChannelV1, kMaxTruthChannels> channels{};
        if (!truthChannels(channels)) {
            if (std::getenv("TC_DECLARATIVE_TRACE")) {
                std::string evidence = "channel-wait gate=" + std::to_string(gateId) + ":";
                for (size_t i = 0; i < truthChannelCount; ++i)
                    evidence += " " + std::to_string(i) + "=" +
                        std::to_string(channels[i].byte_offset) + "/" +
                        std::to_string(channels[i].bits);
                logLine(evidence);
            }
            if (value->time_seconds >= captureDeadline) {
                std::string evidence = "channel evidence gate=" + std::to_string(gateId) + ":";
                for (size_t i = 0; i < truthChannelCount; ++i)
                    evidence += " " + std::to_string(i) + "=" +
                        std::to_string(channels[i].byte_offset) + "/" +
                        std::to_string(channels[i].bits);
                logLine(evidence);
                truthResult("FAIL no distinct simulator channels on the placed gate");
            }
            return;
        }
        if (!tc::sim_capture::table(host, &truthCapture) ||
            !tc::simulation::table(host, &truthSimulation)) {
            truthResult("FAIL could not start per-cycle capture");
            return;
        }
        timingChannels = channels;
        if (tc::sim_capture::configure(truthCapture, channels.data(), static_cast<uint32_t>(truthChannelCount), kRows) != TC_SIM_CAPTURE_OK ||
            tc::sim_capture::start(truthCapture) != TC_SIM_CAPTURE_OK) {
            truthResult("FAIL could not start per-cycle capture");
            return;
        }
        truthState = TruthState::Capture;
        captureStartedAt = value->time_seconds;
        if (stateTrial) targetCycle = ramWidthTrial ? 3 : 7;
    }
    const auto cycle = tc::simulation::cycle(truthSimulation);
    uint64_t cycles[kRows]{}, values[kRows * kMaxTruthChannels]{};
    uint32_t rows = 0;
    const int read = tc::sim_capture::read(truthCapture, cycles, values, kRows, &rows);
    if (read != TC_SIM_CAPTURE_OK) {
        truthResult("FAIL could not read the per-cycle capture");
        return;
    }
    if (std::getenv("TC_DECLARATIVE_TRACE")) {
        TCCaptureStatusV1 status{};
        tc::sim_capture::status(truthCapture, &status);
        std::string trace = format(
            "timing-trace t=%.3f sim=%lld status_rows=%llu written=%llu "
            "first=%llu last=%llu gaps=%llu restarts=%llu recording=%u injected=%u rows=%u",
            value->time_seconds, static_cast<long long>(cycle),
            static_cast<unsigned long long>(status.rows),
            static_cast<unsigned long long>(status.written),
            static_cast<unsigned long long>(status.first_cycle),
            static_cast<unsigned long long>(status.last_cycle),
            static_cast<unsigned long long>(status.gaps),
            static_cast<unsigned long long>(status.restarts),
            status.recording, status.injected, rows);
        for (uint32_t row = 0; row < rows; ++row) {
            trace += " " + std::to_string(cycles[row]) + ":";
            for (size_t channel = 0; channel < truthChannelCount; ++channel) {
                if (channel) trace += ",";
                trace += std::to_string(values[row * truthChannelCount + channel]);
            }
        }
        logLine(trace);
    }
    int64_t newestCapture = -1;
    std::string capturedRows;
    for (uint32_t row = 0; row < rows; ++row) {
        newestCapture = std::max(newestCapture, static_cast<int64_t>(cycles[row]));
        const auto a = values[row * truthChannelCount], b = values[row * truthChannelCount + 1], output = values[row * truthChannelCount + 2];
        const auto input = a * 2 + b;
        if (stateTrial) {
            if (!capturedRows.empty()) capturedRows += ",";
            capturedRows += std::to_string(cycles[row]) + ":" +
                std::to_string(static_cast<unsigned long long>(output));
            if (chainTrial) {
                if (!output) chainSawZero = true;
                else if (chainSawZero) chainSawOne = true;
                else mismatch = true;
            }
            if (counterTrial) {
                const auto counterCycle = cycles[row];
                if (counterCycle < counterCycleSeen.size())
                    counterCycleSeen[static_cast<size_t>(counterCycle)] = true;
            }
        }
        uint64_t cycleOutput = output;
        if (stateTrial && !ramWidthTrial) {
            const auto* history = truthOutputHistory ? *truthOutputHistory : nullptr;
            const auto completed = static_cast<int64_t>(cycles[row]) + 1;
            if (!history || completed < 0 || completed > 4) {
                truthResult("FAIL unexpected cycle or missing level output history");
                return;
            }
            constexpr size_t bytesPerRow = 18, carryZOffset = 9;
            const auto* entry = history + completed * bytesPerRow + carryZOffset;
            std::memcpy(&cycleOutput,entry+1,sizeof(cycleOutput));
        } else if (!stateTrial) {
            mismatch = mismatch || output != expected[input];
        }
        if (truthChannelCount == 4 && !chainTrial && !dualRamTrial)
            mismatch = mismatch || values[row * truthChannelCount + 3] != (a ^ b);
        if (seen[input]) continue;
        seen[input] = true;
        details += format("\ncycle=%lld input=%llu%llu output=%llu",
                          static_cast<long long>(cycles[row]), static_cast<unsigned long long>(a),
                          static_cast<unsigned long long>(b), static_cast<unsigned long long>(cycleOutput));
        if (stateTrial) details += " committed=" + std::to_string(output);
    }
    bool complete = true;
    for (bool entry : seen) complete = complete && entry;
    if (newestCapture > lastObservedCaptureCycle) {
        lastObservedCaptureCycle = newestCapture;
        lastCaptureAdvanceAt = value->time_seconds;
    }
    const bool timingComplete = !stateTrial || newestCapture >= 4;
    const auto verdict = ramWidthTrial && truthTestState ? truthTestState() : 0;
    const bool ramFinished = verdict == 2 || (verdict == 1 && rows >= 3 && newestCapture >= 2);
    if ((complete && timingComplete) || ramFinished || value->time_seconds >= captureDeadline) {
        tc::sim_capture::stop(truthCapture);
        if (ramWidthTrial && (verdict != 1 || rows < 3 || newestCapture < 2)) mismatch = true;
        timingAllSeen = stateTrial || complete;
        if (stateTrial) {
            details += "\ncaptured_rows=" + capturedRows;
            details += "\nlevel_ready_ms=" +
                std::to_string(static_cast<uint64_t>((captureStartedAt - levelRequestedAt) * 1000));
            details += "\ncapture_elapsed_ms=" +
                std::to_string(static_cast<uint64_t>(
                    std::max(0.0, lastCaptureAdvanceAt - captureStartedAt) * 1000));
            details += "\ncapture_rows=" + std::to_string(rows);
            pausedCycle = tc::simulation::cycle(truthSimulation);
            if (tc::simulation::sample(truthSimulation, timingChannels.data(),
                                       static_cast<uint32_t>(truthChannelCount),
                                       pausedValues.data()) != TC_SIMULATION_OK ||
                tc::simulation::pause(truthSimulation) != TC_SIMULATION_OK) {
                truthResult("FAIL could not pause and refresh the timing fixture");
                return;
            }
            pauseDeadline = value->time_seconds + 1.0;
            truthState = TruthState::Pause;
            return;
        }
        finalizeTruth();
        return;
    }
    // The tick before the first increment is numbered -1. Keep that sample
    // before the capture ring starts a new window on the transition to 0.
    const int64_t targetLimit = stateTrial ? (ramWidthTrial ? 4 : 7) : 3;
    if (value->time_seconds >= nextRun && (targetCycle < targetLimit || cycle < targetCycle)) {
        if (cycle >= targetCycle) ++targetCycle;
        const auto beforeRun = tc::simulation::cycle(truthSimulation);
        const auto runStatus = tc::simulation::runTo(truthSimulation, targetCycle);
        if (std::getenv("TC_DECLARATIVE_TRACE")) {
            logLine("ram-run target=" + std::to_string(targetCycle) +
                    " before=" + std::to_string(beforeRun) +
                    " after=" + std::to_string(tc::simulation::cycle(truthSimulation)) +
                    " status=" + std::to_string(runStatus));
        }
        if (runStatus != TC_SIMULATION_OK) {
            truthResult("FAIL could not run the level's simulation");
            return;
        }
        nextRun = value->time_seconds + 0.5;
    }
}

} // namespace

extern "C" TC_MOD_EXPORT int tc_mod_load(const TCHost* h, TCPlugin* plugin) {
    const int status = run_kind_oracle(h, plugin);
    if (!status) {
        const char* phase = std::getenv("TC_INDEPENDENT_AND_PHASE");
        reopen = phase && std::strcmp(phase, "reopen") == 0;
#ifndef TC_DECLARATIVE_COMPONENT_PROBE
        if (target_kind >= 125) {
            tc::component_types::ApiV3 api{};
            if (!tc::component_types::tableV3(h, &api)) return 1;
            // The example Mod registers first. This Mod also starts at local ID 9.
            for (uint32_t kind = 126; kind <= 256; ++kind) {
                const auto name = "Test AND " + std::to_string(kind);
                const tc::component_types::IndependentDefinition definition{
                    sizeof(definition), TC_INDEPENDENT_KIND_DEFINITION_VERSION_1,
                    kind - 117u, name.c_str(), "builtin/AND", 0, 0
                };
                uint32_t allocated = 0;
                const int result = tc::component_types::registerIndependent(api, &definition, &allocated);
                if (kind == 256 && result == TC_COMPONENT_TYPES_ERR_CAPACITY) break;
                if (kind == 256 || result != TC_COMPONENT_TYPES_OK || allocated != kind) {
                    logLine("FAIL independent allocation expected=" + std::to_string(kind) +
                            " returned=" + std::to_string(allocated) + " status=" + std::to_string(result));
                    return 1;
                }
            }
            logLine("PASS registered 126 through 255; the next allocation reported capacity");
            void* target = h->resolve_symbol(h->context, "reload_component_menu__presenterZutilities_u14192");
            if (!target || h->create_hook(h->context, target, reinterpret_cast<void*>(&reloadFullMenu),
                                          reinterpret_cast<void**>(&reloadMenuOriginal)) != 0) return 1;
        }
#else
        if (const auto* variant = std::getenv("TC_DECLARATIVE_TEST")) {
            const bool sameKindRam = std::strcmp(variant,"dualram-same-kind") == 0;
            if (std::strcmp(variant,"multi") == 0 || std::strcmp(variant,"dualram") == 0 ||
                std::strcmp(variant,"dualram-multiwidth") == 0 || sameKindRam)
                truthChannelCount = 4;
            chainTrial = std::strcmp(variant,"chain") == 0;
            counterTrial = std::strncmp(variant,"counter",7) == 0;
            ramOneTrial = std::strcmp(variant,"ramone") == 0;
            dualRamTrial = std::strcmp(variant,"dualram") == 0 ||
                std::strcmp(variant,"dualram-multiwidth") == 0 || sameKindRam;
            if (dualRamTrial) {
                if (extra_placements.size() != 1) return 1;
                secondRamKind = std::get<0>(extra_placements.front());
            }
            ramWidthTrial = std::strncmp(variant,"ram-",4) == 0 ||
                std::strcmp(variant,"dualram-multiwidth") == 0 || sameKindRam;
            ramOneTrial = ramOneTrial || ramWidthTrial;
            stateTrial = std::strcmp(variant,"state") == 0 ||
                chainTrial || counterTrial || ramOneTrial || dualRamTrial || ramWidthTrial;
            truthTestState = reinterpret_cast<GetTestState>(h->resolve_symbol(
                h->context,"sim_get_test_state__modelZsimulationZcontroller_u26"));
            truthOutputHistory = static_cast<const unsigned char* const*>(h->resolve_symbol(
                h->context,"simulation_output_history_pins__modelZsimulator95types_u85"));
        }
#endif
        plugin->on_frame = &truthFrame;
    }
    return status;
}
