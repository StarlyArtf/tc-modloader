/* Offline checks for the per-cycle capture kernel (src/scope_capture.hpp).

   The kernel is the part of the scope that must never be wrong: a ring the
   simulation thread writes, a reader on the render thread, the trigger, and the
   gap/restart bookkeeping that says whether the capture really saw every cycle.
   The state reader is a function pointer, so this test installs a synthetic
   one and drives the tick by hand - no game, no threads. */
#include "../src/scope_capture.hpp"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
    if (condition) return;
    ++failures;
    std::cout << "FAIL " << what << "\n";
}

/* A synthetic simulation state: a byte-addressable array the tick reads through
   the installed reader. */
std::vector<uint8_t> gState;

uint64_t readState(uint64_t offset) {
    uint64_t value = 0;
    if (offset + 8 > gState.size()) return 0;
    std::memcpy(&value, gState.data() + offset, sizeof(value));
    return value;
}

void poke(uint64_t offset, uint64_t value) {
    std::memcpy(gState.data() + offset, &value, sizeof(value));
}

tc::scope_capture::Store& store() { return tc::scope_capture::store(); }

TCSimChannelV1 channel(uint64_t id, uint64_t offset, uint32_t bits) {
    TCSimChannelV1 value{};
    value.size = sizeof(value);
    value.version = TCSIM_CHANNEL_VERSION_1;
    value.channel_id = id;
    value.byte_offset = offset;
    value.bits = bits;
    return value;
}

}  // namespace

int main() {
    gState.assign(256, 0);
    auto& capture = store();
    capture.setStateReader(&readState);

    /* Configuration is validated, and a bad one changes nothing. */
    const TCSimChannelV1 channels[2] = {channel(1, 0, 1), channel(2, 8, 8)};
    check(capture.configure(nullptr, 2, 16, nullptr) == TC_SIM_CAPTURE_ERR_ARGUMENT,
          "a null channel list was accepted");
    check(capture.configure(channels, 0, 16, nullptr) == TC_SIM_CAPTURE_ERR_ARGUMENT,
          "an empty channel list was accepted");
    check(capture.configure(channels, 2, 0, nullptr) == TC_SIM_CAPTURE_ERR_RANGE,
          "a zero depth was accepted");
    TCSimChannelV1 bad = channels[0];
    bad.bits = 0;
    check(capture.configure(&bad, 1, 16, nullptr) == TC_SIM_CAPTURE_ERR_ARGUMENT,
          "a zero-width channel was accepted");
    check(capture.configure(channels, 2, 16, nullptr) == TC_SIM_CAPTURE_OK,
          "a capture could not be configured");
    check(capture.start() == TC_SIM_CAPTURE_OK, "the capture could not be started");

    /* Nothing is recorded until the tick sees a cycle, and each tick adds one
       row with that cycle's value. */
    TCCaptureStatusV1 status{};
    capture.fill(&status);
    check(status.recording == 1 && status.rows == 0 && status.channel_count == 2,
          "a started capture did not reset to empty");
    poke(0, 1);
    poke(8, 0xab);
    capture.tick(0);
    poke(0, 0);
    poke(8, 0xcd);
    capture.tick(1);
    poke(0, 1);
    poke(8, 0xef);
    capture.tick(2);
    uint64_t cycles[8] = {};
    uint64_t values[16] = {};
    uint32_t rows = 8;
    check(capture.read(cycles, values, 8, &rows) == TC_SIM_CAPTURE_OK && rows == 3,
          "three ticks did not leave three rows");
    check(cycles[0] == 0 && cycles[1] == 1 && cycles[2] == 2, "the cycles are wrong");
    check(values[0] == 1 && values[1] == 0xab, "the first row is wrong");
    check(values[2] == 0 && values[3] == 0xcd, "the second row is wrong");
    check(values[4] == 1 && values[5] == 0xef, "the third row is wrong");
    capture.fill(&status);
    check(status.gaps == 0 && status.rows == 3 && status.first_cycle == 0 &&
              status.last_cycle == 2,
          "a clean run reported a gap or the wrong window");

    /* A cycle that jumps means cycles were missed: that is the number a scope
       must be able to show as zero, and here it must not be zero. */
    capture.tick(5);
    capture.fill(&status);
    check(status.gaps == 1, "a skipped cycle was not counted as a gap");

    /* The cycle going backwards is a new run: the capture starts over instead
       of splicing two runs together. */
    capture.tick(0);
    capture.fill(&status);
    check(status.rows == 1 && status.restarts == 1 && status.first_cycle == 0,
          "a restart did not clear the capture");

    /* A compiled program can report one cycle twice.  The first report follows
       the committed state at `cycle += 1`; a second same-cycle report belongs
       to a refresh/reposition path and must not overwrite committed data. */
    capture.setPreferFirst(true);
    capture.start();
    for (uint64_t cycle = 0; cycle < 4; ++cycle) {
        poke(0, cycle);
        poke(8, cycle + 1);
        capture.tick(cycle);
        poke(8, 0x80 + cycle); /* the settled values arrive with the second site */
        capture.tick(cycle);
    }
    rows = 8;
    check(capture.read(cycles, values, 8, &rows) == TC_SIM_CAPTURE_OK && rows == 4,
          "a doubly reported cycle did not stay one row");
    check(cycles[0] == 0 && cycles[3] == 3, "the doubly reported cycles are wrong");
    check(values[1] == 1 && values[7] == 4,
          "a refresh report overwrote the committed cycle");
    capture.fill(&status);
    check(status.restarts == 0 && status.gaps == 0 && status.written == 4,
          "a repeated cycle was counted as a restart or a gap");
    capture.setPreferFirst(false);

    /* Combinational programs keep the later settled report. */
    check(capture.configure(channels, 2, 4, nullptr) == TC_SIM_CAPTURE_OK,
          "combinational duplicate capture could not be configured");
    capture.start();
    poke(8, 1);
    capture.tick(0);
    poke(8, 0x81);
    capture.tick(0);
    rows = 4;
    check(capture.read(cycles, values, 4, &rows) == TC_SIM_CAPTURE_OK && rows == 1,
          "combinational duplicate capture did not keep one row");
    check(values[1] == 0x81,
          "the later combinational report did not overwrite the first");

    /* Mixed state and combinational channels: state advances once per cycle,
       and the first state-advancing report owns the row, including the
       combinational columns sampled with it. */
    TCSimChannelV1 mixedChannels[3] = {channels[0], channels[1], channels[1]};
    mixedChannels[0].bits = 8;
    mixedChannels[2].byte_offset = 16;
    capture.setPreferFirst(true);
    check(capture.configure(mixedChannels, 3, 4, nullptr) == TC_SIM_CAPTURE_OK,
          "mixed capture could not be configured");
    capture.start();
    for (uint64_t cycle = 10; cycle < 13; ++cycle) {
        const uint64_t state = cycle - 9;
        poke(0, state);
        poke(8, 0x55 + (state - 1) * 0x11);
        poke(16, 0xA5 + (state - 1) * 0x11);
        capture.tick(cycle);
        poke(8, 0xee);
        poke(16, 0xee);
        capture.tick(cycle);
    }
    rows = 4;
    check(capture.read(cycles, values, 4, &rows) == TC_SIM_CAPTURE_OK && rows == 3,
          "mixed duplicate capture did not keep one row");
    check(cycles[0] == 10 && cycles[1] == 11 && cycles[2] == 12,
          "mixed capture lost a state-advancing cycle");
    check(values[0] == 1 && values[1] == 0x55 && values[2] == 0xA5,
          "the first mixed row is wrong");
    check(values[3] == 2 && values[4] == 0x66 && values[5] == 0xB6,
          "state advancement or combinational sampling is wrong");
    check(values[6] == 3 && values[7] == 0x77 && values[8] == 0xC7,
          "the last mixed row is wrong");
    capture.fill(&status);
    check(status.written == 3 && status.restarts == 0 && status.gaps == 0,
          "a mixed refresh was counted as a state-advancing cycle");

    /* The ring keeps the most recent `depth` cycles and reports the oldest
       first, which is the pre-trigger window. */
    check(capture.configure(channels, 2, 4, nullptr) == TC_SIM_CAPTURE_OK,
          "a short capture could not be configured");
    capture.start();
    for (uint64_t cycle = 0; cycle < 10; ++cycle) {
        poke(8, cycle + 1);
        capture.tick(cycle);
    }
    rows = 8;
    check(capture.read(cycles, values, 8, &rows) == TC_SIM_CAPTURE_OK && rows == 4,
          "the ring did not keep exactly its depth");
    check(cycles[0] == 6 && cycles[3] == 9, "the ring kept the wrong window");
    check(values[1] == 7 && values[7] == 10, "the ring rows are misaligned");
    capture.fill(&status);
    check(status.gaps == 0 && status.written == 10 && status.rows == 4,
          "the ring lost or miscounted rows");
    rows = 2;
    check(capture.read(cycles, values, 2, &rows) == TC_SIM_CAPTURE_ERR_RANGE && rows == 2,
          "a reader with too little room was not told");

    /* The trigger: rising edge on channel 0, and the ring is the pre-trigger
       window, so a caller can draw "so many cycles either side". */
    TCCaptureTriggerV1 trigger{};
    trigger.size = sizeof(trigger);
    trigger.version = TCCAPTURE_TRIGGER_VERSION_1;
    trigger.channel = 0;
    trigger.edge = TCCAPTURE_EDGE_RISING;
    check(capture.configure(channels, 2, 8, &trigger) == TC_SIM_CAPTURE_OK,
          "a capture with a trigger could not be configured");
    TCCaptureTriggerV1 badTrigger = trigger;
    badTrigger.size = 4;
    check(capture.configure(channels, 2, 8, &badTrigger) == TC_SIM_CAPTURE_ERR_ARGUMENT,
          "a short trigger struct was accepted");
    badTrigger = trigger;
    badTrigger.channel = 5;
    check(capture.configure(channels, 2, 8, &badTrigger) == TC_SIM_CAPTURE_ERR_RANGE,
          "a trigger on a channel that does not exist was accepted");
    check(capture.configure(channels, 2, 8, &trigger) == TC_SIM_CAPTURE_OK &&
              capture.start() == TC_SIM_CAPTURE_OK,
          "the trigger capture could not be armed");
    for (uint64_t cycle = 0; cycle < 6; ++cycle) {
        poke(0, cycle < 3 ? 0 : 1);
        capture.tick(cycle);
    }
    capture.fill(&status);
    check(status.triggered == 1 && status.trigger_cycle == 3,
          "the rising edge was not caught at cycle 3");
    check(status.rows == 6, "the trigger run did not keep its rows");

    /* Falling edge and value match, on the second channel. */
    trigger.channel = 1;
    trigger.edge = TCCAPTURE_EDGE_FALLING;
    capture.configure(channels, 2, 8, &trigger);
    capture.start();
    for (uint64_t cycle = 0; cycle < 5; ++cycle) {
        poke(8, cycle < 2 ? 7 : 0);
        capture.tick(cycle);
    }
    capture.fill(&status);
    check(status.triggered == 1 && status.trigger_cycle == 2,
          "the falling edge was not caught at cycle 2");
    trigger.edge = TCCAPTURE_EDGE_MATCH;
    trigger.value = 9;
    trigger.mask = 0;
    capture.configure(channels, 2, 8, &trigger);
    capture.start();
    for (uint64_t cycle = 0; cycle < 4; ++cycle) {
        poke(8, cycle == 2 ? 9 : 1);
        capture.tick(cycle);
    }
    capture.fill(&status);
    check(status.triggered == 1 && status.trigger_cycle == 2,
          "a value match was not caught at cycle 2");

    /* Stopping keeps what was captured; a stopped capture records nothing. */
    capture.stop();
    const uint64_t heldBefore = status.rows;
    capture.tick(100);
    capture.fill(&status);
    check(status.recording == 0 && status.rows == heldBefore,
          "a stopped capture kept recording");

    /* The injection: one call before every per-cycle step, and a program with
       no cycle step is left untouched. */
    std::string source =
        "def mode_run(target: Int) None {\n"
        "    while cycle < target {\n"
        "        cycle += 1 // signals the front end\n"
        "    }\n"
        "}\n";
    const int sites = store().inject(source);
    check(sites == 1, "the cycle step was not instrumented");
    const std::string gatePrefix = "if load(<U8>, Ptr ";
    const auto gateAt = source.find(gatePrefix);
    check(gateAt != std::string::npos,
          "idle simulation still calls the capture DLL every cycle");
    if (gateAt != std::string::npos) {
        const auto address = std::stoull(source.substr(gateAt + gatePrefix.size()));
        auto* gate = reinterpret_cast<std::atomic<uint8_t>*>(static_cast<uintptr_t>(address));
        check(gate->load() == 0, "the generated capture gate is active while stopped");
        capture.start();
        check(gate->load() == 1, "starting capture did not open the generated gate");
        capture.stop();
        check(gate->load() == 0, "stopping capture did not close the generated gate");
    }
    check(source.find("game_engine.'tc_scope_tick'(U64 cycle)\n        }\n        cycle += 1") !=
              std::string::npos,
          "the tick was not inserted before the cycle step");
    std::string other = "def other() None {\n    var x = 1\n}\n";
    check(store().inject(other) == 0 && other.find("tc_scope_tick") == std::string::npos,
          "a program with no cycle step was rewritten");

    std::string paced =
        "def mode_run(target: Int) None {\n"
        "    while cycle < target {\n"
        "        cycle += 1 // real cycle\n"
        "    }\n"
        "    while cycle > run_target_cycle {\n"
        "        sleep(1.ms())\n"
        "        cycle -= 1\n"
        "        mode_refresh()\n"
        "        cycle += 1 // pacing rollback, not a state step\n"
        "    }\n"
        "}\n";
    store().setPreferFirst(false);
    std::string combinationalPaced = paced;
    const int combinationalPacedSites = store().inject(combinationalPaced);
    check(combinationalPacedSites == 2,
          "combinational compilation did not keep both per-cycle reports");
    store().setPreferFirst(true);
    const int pacedSites = store().inject(paced);
    check(pacedSites == 1,
          "the pacing rollback cycle was mistaken for a state-advancing cycle");
    size_t tickCount = 0;
    for (size_t at = 0; (at = paced.find("tc_scope_tick", at)) != std::string::npos;
         at += 13)
        ++tickCount;
    check(tickCount == 1, "pacing rollback overwrote a captured cycle");
    store().setPreferFirst(false);

    /* The sampling mode is selected per compilation.  Recompile both ways and
       exercise duplicate reports so the mode is proven to affect capture, not
       just the injection count. */
    std::string recompiledCombination = paced;
    check(store().inject(recompiledCombination) == 2,
          "recompilation did not restore combinational sampling");
    capture.configure(channels, 2, 4, nullptr);
    capture.start();
    poke(8, 0x21);
    capture.tick(20);
    poke(8, 0x31);
    capture.tick(20);
    rows = 4;
    check(capture.read(cycles, values, 4, &rows) == TC_SIM_CAPTURE_OK && rows == 1 &&
              values[1] == 0x31,
          "a combinational recompile did not keep the later report");

    std::string recompiledState = paced;
    store().setPreferFirst(true);
    check(store().inject(recompiledState) == 1,
          "recompilation did not restore state sampling");
    capture.configure(channels, 2, 4, nullptr);
    capture.start();
    poke(8, 0x41);
    capture.tick(30);
    poke(8, 0x51);
    capture.tick(30);
    rows = 4;
    check(capture.read(cycles, values, 4, &rows) == TC_SIM_CAPTURE_OK && rows == 1 &&
              values[1] == 0x41,
          "a stateful recompile did not keep the first report");

    /* A simulation reset moves back to cycle zero.  The ring restarts while
       retaining the stateful sampling mode compiled for this program. */
    poke(8, 0x61);
    capture.tick(0);
    poke(8, 0x71);
    capture.tick(0);
    rows = 4;
    check(capture.read(cycles, values, 4, &rows) == TC_SIM_CAPTURE_OK && rows == 1 &&
              cycles[0] == 0 && values[1] == 0x61,
          "simulation reset did not restart the stateful capture cleanly");
    capture.fill(&status);
    check(status.restarts == 1 && status.written == 1,
          "simulation reset bookkeeping is wrong");

    store().setPreferFirst(false);

    if (failures == 0)
        std::cout << "PASS scope capture: ring window, gaps, restarts, trigger and injection\n";
    return failures == 0 ? 0 : 1;
}
