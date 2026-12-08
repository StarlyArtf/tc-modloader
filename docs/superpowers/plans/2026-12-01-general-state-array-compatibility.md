# General State and Array Compatibility Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the limited `Arr[U1]`-to-`U64` fallback with a transparent, per-instance state compatibility layer that preserves native Simplex array types, initialization, indexing, references, aliases, and reset behavior wherever the pinned 2.1.334 compiler permits them.

**Architecture:** Keep the authored Simplex declarations as the semantic source of truth. Flatten each instance's `State` fields into uniquely named board globals, preserving native `Arr[T]` values and authored initializers; generate no-`$state` reset, step, and evaluate wrappers that operate directly on those globals. Use the original compiler only as the execution and diagnosis oracle, and retain an explicit support map for constructs that still require a compatibility transform.

**Tech Stack:** Windows x64, C++17, PowerShell, Python probe runner, MinGW, Turing Complete 2.1.334, original `compile.dll`.

**Spec:** `docs/superpowers/specs/2026-12-01-declarative-independent-components-design.md`

## Global Constraints

- Use `D:/p/Turing Complete.exe` and `D:/p/compile.dll`; SHA-256 of the compiler is `95a1de0c1cda0844946435a846e64b45a18af5575221c3dab169074b91e60aec`.
- Every full build command must set `$env:TC_EXE = 'D:\p\Turing Complete.exe'`.
- Do not infer Simplex syntax or semantics from generated output alone; consult the array notes, width rules, semantics facts, reverse-engineered grammar, and measured manual listed in Task 1.
- A candidate transform must preserve legal source behavior or fail with a source-located diagnostic. Silent truncation, hidden capacity changes, and synthetic RAM-specific contracts are forbidden.
- Preserve `source,reopen,inline,multi,state,chain,counter,ramone,dualram`, the U1-U64 counter matrix, and scope-capture regressions at their current strength.
- All instance globals must include the board instance index and the complete field path so independent kinds, Mods, and same-kind instances cannot alias.
- Do not commit, merge, push, or otherwise publish the worktree unless the user explicitly requests it.

## Review Focus

- A flattened array assigned to a reference helper must mutate the caller's array exactly once, including when two references alias the same payload.
- Re-running `reset` or executing `array(<T>, n)` at runtime must preserve the original pointer/reference semantics and must not leave stale aliases silently reading the new or old allocation contrary to Simplex behavior.
- Dynamic indices, including out-of-range values, must retain the original unchecked pointer behavior rather than gaining Loader-only bounds checks.
- `U1`, `U8`, `U16`, `U32`, `U64`, and arrays larger than 64 elements must preserve full element width and high-bit carry/overflow behavior.
- Large arrays must not be copied into every per-cycle wrapper, and compile time, generated source size, memory use, and simulation frequency must remain measurable and bounded.

---

### Task 1: Original-Compiler Array Flattening Probe Matrix

**Files:**
- Create: `tests/simplex-state-array-probe.si`
- Create: `tests/simplex-state-array-multiwidth-probe.si`
- Create: `tests/simplex-state-array-reference-probe.si`
- Create: `tests/simplex-state-array-alias-probe.si`
- Create: `tests/simplex-state-array-dual-instance-probe.si`
- Create: `tests/simplex-state-array-large-probe.si`
- Create: `tests/simplex-state-array-nested-probe.si`
- Create: `tests/simplex-array-probe-matrix.ps1`
- Modify: `tests/test-catalog.json`

**Interfaces:**
- Consumes: original compiler runner `python D:\p\hoodoo-gpu\tools\check_simplex.py <file.si> --game D:\p --execute`.
- Produces: `build/simplex-array-probe-results.json`, with one record per case containing `case`, `source`, `compile`, `exitCode`, `stdout`, `stderr`, and classification `PASS`, `COMPILE_FAIL`, `RUNTIME_CRASH`, or `SEMANTIC_FAIL`.

- [x] **Step 1: Write the failing probe-matrix check**

Add a PowerShell test that reads `build/simplex-array-probe-results.json` and fails when it is absent or when any required case is unclassified. Required cases are `fixed-index`, `dynamic-index`, `loop-write`, `runtime-allocation`, `reset-reinitialize`, `reference-write`, `reference-alias`, `dual-isolation`, `nested-array`, `nested-struct`, and size/type variants `u1-128`, `u8-128`, `u16-64`, `u32-32`, and `u64-16`.

Run: `pwsh -File tests/simplex-array-probe-matrix.ps1 -Check`

Expected: FAIL because the result file does not exist.

- [x] **Step 2: Add isolated probe sources**

Each source uses concrete values and exits with a unique nonzero code on semantic mismatch. Flattened-state probes must model the intended Loader output:

```text
var instance_cells = array(<U8>, 8)

def reset_instance() None {
    instance_cells = array(<U8>, 8)
}

def step_instance(address: U8, value: U8, enable: U1) None {
    if enable == (U1 1) {
        instance_cells[Int address] = value
    }
}
```

The matrix must separately exercise fixed and dynamic indices, repeated loop writes, runtime allocation, reset/reallocation, `$Arr[T]` reference calls, two aliases to one array and two independent instance globals.

- [x] **Step 3: Run the matrix and record raw evidence**

Run: `pwsh -File tests/simplex-array-probe-matrix.ps1 -Record`

Expected: every case is classified; no case is left `UNCLASSIFIED`. Preserve compiler stdout/stderr and the process exit code, including distinct capture of access-violation exits.

- [x] **Step 4: Validate the probe check**

Run: `pwsh -File tests/simplex-array-probe-matrix.ps1 -Check`

Expected: PASS with the same case set and classifications recorded in Step 3.

- [x] **Step 5: Record the architecture ruling**

Append the exact matrix result to the design document. If all directly flattened array cases behave as native Simplex, continue with Tasks 2-5. If any case fails, diagnose the smallest failing source in isolation and stop before Task 2 to rule on the compatibility strategy.

---

### Task 2: Preserve Native `Arr[T]` State Field Types

**Files:**
- Modify: `src/independent_kind_simplex.hpp`
- Modify: `src/independent_kind_codegen.hpp`
- Test: `tests/declarative-components.cpp`

**Interfaces:**
- Consumes: `Program::StateField { name, type, initializer }`.
- Produces: `stateFields[*].type` remains the authored `Arr[T]`; `StateField::initializer` remains the authored native default/array initializer; `flatDefinitions(program,index)` emits `var tc_independent_field_<index>_<field> = <native initializer>`.

- [x] **Step 1: Write the failing native-U1-array test**

Extend `tests/declarative-components.cpp` with a State field `cells: Arr[U1]`, reset allocation `array(<U1>,128)`, fixed and dynamic writes, and reads. Assert the parsed field type is `Arr[U1]`, the declaration contains `array(<U1>,128)`, and neither `get_cells` nor `set_cells` nor a `U64` replacement exists.

Run: `C:\msys64\ucrt64\bin\g++.exe -std=c++17 -O2 -Wall -Wextra -static tests\declarative-components.cpp -o build\declarative-components-test.exe; if ($LASTEXITCODE -eq 0) { .\build\declarative-components-test.exe }`

Expected: FAIL on the current `cells: U64` and bit-helper assertions.

- [x] **Step 2: Remove unconditional U1 packing from parsing**

Delete the `type == "Arr[U1]"` rewrite and `packU1Arrays` call. Keep type/function renaming unchanged. Do not alter string or scalar field handling.

Run the command from Step 1.

Expected: PASS for the native array test and all existing parser tests.

- [x] **Step 3: Add the failing wrapper test**

Assert the generated reset body assigns the instance global directly:

```text
tc_independent_field_8_cells = array(<U1>, 128)
```

Assert the generated step body contains `tc_independent_field_8_cells[Int address] = d`, and the generated evaluate body reads `tc_independent_field_8_cells[Int in1]`.

Run the command from Step 1.

Expected: PASS only after `flattenStateBody` preserves the complete field expression.

- [x] **Step 4: Implement direct field flattening**

Keep the existing `state.<field>` to instance-global replacement, but ensure it replaces only the field selector and never rewrites the following index expression. Add no array helper functions and no type inference in the wrapper.

Run the command from Step 1.

Expected: PASS.

---

### Task 3: Multi-Width and Large-Array Wrapper Coverage

**Files:**
- Modify: `tests/declarative-components.cpp`
- Modify: `src/independent_kind_simplex.hpp`
- Test: `tests/simplex-array-probe-matrix.ps1`

**Interfaces:**
- Consumes: native array probe results from Task 1.
- Produces: parser/codegen acceptance for `Arr[U1]`, `Arr[U8]`, `Arr[U16]`, `Arr[U32]`, and `Arr[U64]`, including capacities `128`, `128`, `64`, `32`, and `16`.

- [x] **Step 1: Write failing multi-width and capacity assertions**

For each element width and capacity, assert:

```text
stateFields[0].type == "Arr[U<width>]"
flat field initializer == "array(<U<width>>, 0)"
reset text contains "array(<U<width>>, <capacity>)"
step and evaluate retain native indexing
```

Also assert no source-located capacity rejection remains for U1 arrays above 64 elements.

Run the focused C++ test.

Expected: FAIL because the current U1 capacity guard remains.

- [x] **Step 2: Remove the U1 capacity guard with the pack transform**

After Task 2 deletes the pack transform, verify no remaining `U1 State arrays larger than 64 elements are unsupported` diagnostic can be reached. Add only diagnostics for unsupported syntax proven by the probe matrix.

Run the focused C++ test.

Expected: PASS.

- [x] **Step 3: Compile emitted wrappers with the original compiler**

Generate equivalent reset, step, and evaluate wrappers for all five widths and feed them to `check_simplex.py --execute`. Assert compilation succeeds and each process returns 0.

Run: `pwsh -File tests/simplex-array-probe-matrix.ps1 -Check`

Expected: PASS with `u1-128`, `u8-128`, `u16-64`, `u32-32`, and `u64-16` still classified `PASS`.

---

### Task 4: Real-Game RAM Width and Scale Matrix

**Files:**
- Modify: `tests/declarative-components-playtest.ps1`
- Modify: `tests/independent-kind-sim-probe.cpp`
- Modify: `tests/test-catalog.json`

**Interfaces:**
- Consumes: generated native `Arr[T]` instance state.
- Produces: game cases `ram-u1`, `ram-u8`, `ram-u16`, `ram-u32`, `ram-u64`, `ram-large-u1`, and `dualram-multiwidth`.

- [x] **Step 1: Add failing game fixtures for U8**

Add a RAM whose cells are `Arr[U8]`; write `0x12` then `0xA5`, read both, overwrite one, and require values to persist. The level test returns `win` only after every expected cycle.

Run: `pwsh -File tests/declarative-components-playtest.ps1 -GameSource D:/p -Cases ram-u8`

Expected: FAIL against the current `U1`-only fixture and assumptions.

- [x] **Step 2: Add missing width and capacity fixtures**

Cover `U1` with 128 cells, `U16` with 64, `U32` with 32, and `U64` with 16. Each case checks rising-edge write enable, no falling-edge write, repeated high-level no write, dynamic addresses, retaining an unwritten old value, overwrite, reset, and read-after-write.

- [x] **Step 3: Add two-instance bidirectional isolation**

Instantiate the same multi-width RAM kind twice. Write different addresses and values in each instance, verify neither overwrites the other, switch both read addresses independently, reset, and verify both return to the authored initial content.

- [x] **Step 4: Run the width matrix**

Run from PowerShell: `& ./tests/declarative-components-playtest.ps1 -GameSource D:/p -Cases @('ram-u1','ram-u8','ram-u16','ram-u32','ram-u64','ram-large-u1','dualram-multiwidth','dualram-same-kind')`

Expected: every case reports `PASS`, all values reach the committed capture, and reset checks return zero or the authored initial pattern.

---

### Task 5: Reference, Alias, Runtime Allocation, and Reset Semantics

**Files:**
- Modify: `src/independent_kind_codegen.hpp`
- Modify: `tests/declarative-components.cpp`
- Modify: `tests/declarative-components-playtest.ps1`

**Interfaces:**
- Consumes: `$` reference parameters and authored helpers taking `$Arr[T]`.
- Produces: generated calls that pass `$tc_independent_field_<index>_<field>` when and only when the original call required `$`.

- [ ] **Step 1: Write failing reference-call tests**

Add a helper:

```text
def store_cell($cells: Arr[U8], index: Int, value: U8) None {
    cells[index] = value
}
```

Assert the flattened step preserves the call as `store_cell($tc_independent_field_<index>_cells, index, value)`.

Run the focused C++ test.

Expected: FAIL because the current flattening only understands direct `state.field` access.

- [ ] **Step 2: Implement reference argument rewriting**

For each function reachable from reset/step/evaluate, inspect its signature. When a State field is passed to a `$` parameter, prefix the flattened global with `$`; when passed by value, do not add `$`. Reject a helper that accepts `State` itself until Task 6 provides a verified transformation.

Run the focused C++ test.

Expected: PASS.

- [x] **Step 3: Verify alias and reallocation behavior with the original compiler**

Run cases that obtain two aliases to the same array, mutate through one, observe through the other, then execute `array(<T>, n)` again and determine exactly what each alias reads afterward.

Run: `pwsh -File tests/simplex-array-probe-matrix.ps1 -Check`

Expected: classifications match Task 1 evidence with no semantic changes.

- [x] **Step 4: Add a real-game reset/reallocation regression**

Run a multi-cycle parameterized component that writes an array, resets simulation, and verifies the authored reset allocation and contents. Do not require a synthetic test-only reset entry.

Run from PowerShell: `& ./tests/declarative-components-playtest.ps1 -GameSource D:/p -Cases @('ram-u8','dualram-multiwidth','dualram-same-kind')`

Expected: PASS.

---

### Task 6: Nested State, Struct Arrays, Multidimensional Arrays, and Helpers

**Files:**
- Modify: `src/independent_kind_simplex.hpp`
- Modify: `src/independent_kind_codegen.hpp`
- Modify: `tests/declarative-components.cpp`
- Modify: `tests/declarative-components-playtest.ps1`

**Interfaces:**
- Consumes: parsed nested type trees and reachable helper signatures.
- Produces: either native nested-array flattening or source-located diagnostics for precisely reproduced compiler defects.

- [ ] **Step 1: Add failing parser tests for nested type trees**

Cover `inner: Point`, `rows: Arr[Arr[U16]]`, and `records: Arr[Point]`, where `Point` is declared before `State`. Assert field types and defaults remain structurally complete.

Run the focused C++ test.

Expected: FAIL until nested field metadata is preserved and classified.

- [ ] **Step 2: Add original-compiler probes before choosing a transform**

Run isolated cases for nested struct reads/writes in loops, arrays of structs, and multidimensional dynamic indexing. Classify compile failure, runtime crash, wrong semantics, and pass exactly as in Task 1.

Run: `pwsh -File tests/simplex-array-probe-matrix.ps1 -Check`

Expected: all new cases classified; any failing case has a minimal reproduction path.

- [ ] **Step 3: Implement only the verified recursive flattening**

If nested values work natively, flatten each leaf path uniquely. If a specific struct-in-loop defect remains, transform only that proven shape into leaf globals while preserving helper call order and alias behavior. Add a diagnostic rather than guessing for any unproven transformation.

Run: `C:\msys64\ucrt64\bin\g++.exe -std=c++17 -O2 -Wall -Wextra -static tests\declarative-components.cpp -o build\declarative-components-test.exe; if ($LASTEXITCODE -eq 0) { .\build\declarative-components-test.exe }`

Expected: PASS.

- [ ] **Step 4: Add game acceptance**

Add one nested-state fixture, one struct-array fixture, and one multidimensional-array fixture. Assert values, instance isolation, reset, and pausing without state advancement.

Run: `pwsh -File tests/declarative-components-playtest.ps1 -GameSource D:/p -Cases nested-state,struct-array,matrix-array`

Expected: PASS, or an explicit unsupported diagnostic backed by the original-compiler probe.

---

### Task 7: High-Bit Arithmetic, Performance, Diagnostics, and Full Regression

**Files:**
- Modify: `tests/declarative-components-playtest.ps1`
- Modify: `docs/superpowers/specs/2026-12-01-declarative-independent-components-design.md`
- Modify: `docs/superpowers/plans/2026-12-01-declarative-independent-components.md`
- Modify: `tests/test-catalog.json`

**Interfaces:**
- Consumes: all prior tasks.
- Produces: documented support boundaries, high-bit regressions, and performance evidence.

- [x] **Step 1: Add full-value high-bit counter assertions**

For each unsigned width, drive values across `0x7f..`, `0xff..`, and each type's highest bit so pass requires the complete counter value, not only bit 0. Include deliberate overflow from max to zero.

Run the U1-U64 counter matrix.

Expected: FAIL until full values are asserted at every type width.

- [x] **Step 2: Add large-array performance measurements**

Record compile wall time, generated source bytes, loader process peak working set, level start latency, and simulation cycles per wall-clock second for 128-cell `U1`, 128-cell `U8`, and a comparable scalar-state fixture. Assert generated wrappers contain no whole-array copy per cycle and no per-cycle `clone`.

Expected: measurements include all cases and show no per-cycle copy in generated source.

- [x] **Step 3: Document the verified compatibility matrix**

Add sections for native flattening, retained `Arr[T]` types, reset allocation, references and aliases, nested values, known original-compiler defects, exact diagnostics, and performance measurements. Remove or explicitly deprecate the U64 bit-pack compatibility description.

- [x] **Step 4: Run the complete build**

Run: `$env:TC_EXE='D:\p\Turing Complete.exe'; pwsh -File build.ps1`

Expected: exit 0.

- [x] **Step 5: Run the real-game gates for the current array scope**

Run: `pwsh -File tests/declarative-components-playtest.ps1 -GameSource D:/p`

Verified on 2.1.334: the established declarative gate, all RAM cases and the full counter matrix passed in a single 28-case round. The separate scope-capture test recorded 30 consecutive rows with zero gaps. Nested compatibility remains under Task 6.

- [ ] **Step 6: Run repository hygiene checks**

Run: `git diff --check`

Expected: no output and exit 0. Inspect all new probe artifacts and keep only reproducible evidence used by tests or documentation.
