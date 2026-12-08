<!-- [TORMENTNEXUS_AUTO_INJECTED] -->
> [!IMPORTANT]
> You are running within the TormentNexus environment. You MUST use your available tools frequently and proactively for researching, editing, executing, and validating your work. Always prioritize tool execution.

# AGENTS.md

**Generated:** 2026-12-01 | **Commit:** `3dbac7594` | **Branch:** main | **Version:** 6.5.147

> Full guidelines: [docs/UNIVERSAL_LLM_INSTRUCTIONS.md](docs/UNIVERSAL_LLM_INSTRUCTIONS.md)

## Overview

**bobfilez** - C++20 file organization/deduplication engine with plugin architecture. CLI-first (`fo_cli`), BobUI/Qt6-native UI direction with BTK kept as research baseline, 130+ library submodules. Part of the bob software ecosystem.

## Structure

```
bobfilez/
├── core/           # fo_core static library (interfaces, providers, engine, DB)
├── cli/            # fo_cli executable (15+ commands)
├── gui/            # fo_gui / fo_omni QML shell (PARKED — not a supported UI, see Product Verdict)
├── frontends/qt/   # Qt6 demo lane (FROZEN designated successor on paper only)
├── archive/        # Archived GUI lanes (bobui/juce/btk/bobgui_app) + historical cleanup
├── bobui_web/      # Web dashboard — THE supported UI (web-first, see Product Verdict)
├── tests/          # GTest unit/integration tests (158 tests)
├── benchmarks/     # Google Benchmark harness
├── libs/           # 130+ git submodules (DO NOT modify directly)
├── docs/           # Documentation (ROADMAP, SUBMODULES, LLM_INSTRUCTIONS)
├── scripts/        # Build/packaging scripts
├── wix/            # MSI installer templates
└── vcpkg/          # Package manager submodule
```

## Build Commands

```powershell
build.bat                                    # Quick build (Windows)
scripts\build_headless.bat                  # Verified MSVC/Ninja fallback build (GUI/Omni off)
scripts\build_bobui_inplace.bat             # Configure/build BobUI itself under libs/bobui/build-bobui
scripts\build_bobui_gui.bat                 # BobUI-backed GUI/Omni probe/build entrypoint
scripts\build_qt_gui.bat                    # Plain Qt demo build entrypoint (external Qt discovery)
scripts\build_juce_gui.bat                  # JUCE demo build entrypoint
scripts\build_btk_inplace.bat               # BTK research build under libs/btk/build-btk
scripts\build_btk_gui.bat                   # BTK research probe/build entrypoint
scripts\build_bobgui_gui.bat                # BobGUI framework + demo app build entrypoint
cmake -S . -B build -G Ninja && cmake --build build  # Manual/full environment path
.\build-msvc\tests\fo_tests.exe            # Headless test suite
.\build-msvc\tests\fo_tests.exe --gtest_filter=*Name*  # Single headless test
.\build-msvc\cli\fo_cli.exe --help         # Headless CLI smoke test
```

## Where to Look

| Task | Location | Notes |
|------|----------|-------|
| Add scanner/hasher/provider | `core/src/`, `core/include/fo/core/` | Use Registry pattern |
| Add CLI command | `cli/cmd_*.cpp` | Follow existing cmd_ pattern |
| Add test | `tests/test_*.cpp` | GTest fixtures |
| Update dependencies | `vcpkg.json` | Then rebuild |
| Submodule info | `docs/SUBMODULES.md` | Auto-generated dashboard |

## Code Patterns

**Registry Pattern** (providers):

```cpp
static auto reg = []() {
    Registry<IFileScanner>::instance().add("name", []() {
        return std::make_unique<MyScannerImpl>();
    });
    return true;
}();
```

**Feature Guards**: `#ifdef FO_HAVE_TESSERACT`, `#ifdef FO_HAVE_BLAKE3`, etc.

**Platform Guards**: `#ifdef _WIN32` for Windows-specific code.

## Anti-Patterns (NEVER)

- ❌ `as any`, `@ts-ignore` equivalents — no type suppression
- ❌ Modify files in `libs/` directly — they're submodules
- ❌ Hardcode version — read from `VERSION.md`
- ❌ Skip tests after changes — always verify with `fo_tests.exe`
- ❌ Commit without conventional prefix — use `feat:`, `fix:`, `chore:`, `docs:`

## Conventions

- **C++20**: `std::filesystem`, `std::optional`, `std::chrono`
- **Naming**: `snake_case` functions/variables, `CamelCase` classes
- **Headers**: `.hpp`, `#pragma once`, includes grouped (std → external → internal)
- **Versioning**: `VERSION.md` = single source of truth, SemVer

## Version Update Protocol

1. Edit `VERSION.md` (single line)
2. Add entry to `CHANGELOG.md`
3. Commit: `git commit -m "chore: bump version to X.Y.Z"`
4. Push

## Submodule Commands

```powershell
git submodule update --init --recursive      # Initialize all
git submodule status                         # Check status
python scripts/generate_dashboard.py         # Update dashboard
```

## Product Verdict & Direction (2026-12-01 three-model consensus)

> **Consensus:** Muse (Bobbi) + Gemini + ChatGPT, independently briefed and unanimous.
> Full record: `scripts/archive/consensus-2026-12-01.md`.
>
> **Banner: "the engine is real, the empire is not — thirty days making the engine
> undeniable and the docs honest, and the empire waits."**

**What bobfilez is:** a research monorepo wrapped around ONE real product core — a
C++20 file organization/deduplication engine. **Functional beta approaching
productization; not a shipping product.** The milestone that matters: an independent
user can install it, organize real files safely, recover from failures, and understand
the results unaided.

**UI direction — web-first PERMANENTLY (unanimous).** `bobui_web` is the supported UI.
The four non-Qt native demo lanes (BobUI, JUCE, BTK, BobGUI) are **archived** in
`archive/gui-lanes-2026-12-01/`. Qt6 survives **only as a frozen designated successor
on paper** (standard toolchain; the plausible path if native is ever truly needed) —
never as an active lane. Do not relitigate this decision.

**Scope — 30-day feature freeze (unanimous).** Focus: core engine + CLI/web parity +
release reliability. The Omni*suite (OmniCrypt/Vision/Audio/Cluster/TimeMachine/…)
is **frozen full stop** — separate products pretending to be features. No new Omni*
scaffolding, no new native GUI frameworks, no new submodules, no big rewrites while
integrations are unfinished. New features only by completing/integrating/improving
existing functionality.

### Subsystem maturity matrix (verdict pass)

| Subsystem | Verdict | Evidence |
|-----------|---------|----------|
| fo_core engine (scan/hash/dedupe/organize/lint/search/audit/vault) | **SHIPPED** | 158/158 CTest, 0 warnings MSVC |
| fo_cli (15+ commands) | **SHIPPED** | exercised by CliFixture integration tests |
| bobui_web dashboard + Express bridge | **SHIPPED** | 41/41 Node wiring tests, ~100% CLI parity |
| fo_c_api (C ABI) | **SHIPPED** | c_api_smoke.c + gtest coverage |
| SearchEngine (engine + CLI + C API) | **SHIPPED** | 15 engine tests + CLI wiring |
| Oracle RAG | **PARTIAL** | Phase-1 search/score/citations; honesty-tested; no local LLM synthesis yet |
| Clerk / Watch daemons | **PARTIAL** | background start/stop wired; not production-hardened |
| Enhanced file ops / batch rename / conversion / metadata / OCR | **PARTIAL** | real providers, tested basics; not all edge paths proven |
| OmniCrypt, OmniVision, OmniAudio, OmniCluster, OmniMount, OmniGit, OmniPeek, OmniSec, OmniClerk, OmniTerminal, OmniShare, OmniGraph, OmniFlow, OmniVerse, TimeMachine, OmniOracle (beyond Phase-1) | **SCAFFOLD** | feature claims + partial code/tests; frozen — do not build on them |
| Native GUI lanes (BobUI/JUCE/BTK/BobGUI) | **ARCHIVED** | none build end-to-end; frozen out per consensus |
| Qt6 demo lane | **FROZEN (paper)** | designated successor only; not active |
| QML OmniShell (gui/, gui/omni) | **PARKED** | ~10k lines QML, blocked on toolchains; not a supported UI |

**Prohibitions (30 days):** no new native GUI frameworks; no new Omni* scaffolding;
no new submodules (existing ones untouched per Robert); no architectural rewrites
while integrations are unfinished.

## Current Status (v6.5.166)

> Historical changelog-style entries below. Claims predating the 2026-12-01
> verdict pass are historical records — the **Product Verdict & Direction**
> section above is the source of truth for what is shipped/partial/scaffold.

- ✅ **Parallel Search (v6.5.166)**: `num_threads` existed but nothing read it — search was fully serial. Two-phase walk + parallel match/grep: filename search 76.4s→15.0s (5.1x), content search 435.3s→56.4s (7.7x) on the 20k-file scale tree. 579 tests unchanged, deterministic ordering preserved.
- ✅ **Benchmark Baseline (v6.5.165)**: first full-suite baseline captured (ScanWin32 ~2.3x std walk; Fast64 3.16 GiB/s vs BLAKE3 288 MiB/s; content grep ~15x filename search = the parallel-I/O target). Documented in `benchmarks/README.md`.
- ✅ **Replace Crash Windows (v6.5.164)**: `replace.after-backup`/`replace.after-write` checkpoints + `ReplaceCrashWindowsKeepBackups` (579 tests) — the crash harness now covers every mutating family (Move/Rename/Delete/Vault/Replace). Phase A crash-harness task complete; `OperationType::Copy` has no producer so its gap is moot.
- ✅ **Flow DB Selector (v6.5.163)**: `db` param on all three flow routes (list `?db=`, run `body.db`, save `body.db`) + dashboard field — one workflow store addressable end-to-end. 49 wiring tests.
- ✅ **Batch-Rename Fuzz Target (v6.5.162)**: third fuzz surface (15-rule rename chain — ReplaceRule/RegexGroupsRule/TruncateRule/InsertRule through `apply_rules`) — 5.4M runs, 125 corpus units, zero crashes. Three fuzz surfaces total, all clean.
- ✅ **Search/Regex Fuzz Target (v6.5.161)**: second fuzz surface (`SearchEngine::search` with fuzzed patterns/modes/flags) — 185,800 runs, 36 corpus units, zero crashes. Also fixed the fuzz CMake sanitizer scoping (new targets linked without a `main` until generalized).
- ✅ **Flow Save Surface Wired (v6.5.160)**: `POST /api/flow/save` + dashboard "Save workflows" button + 3 wiring tests (47 total) — closes the v6.5.158 persistence loop end-to-end. Regression-pinned: the button was created but never DOM-appended in the first cut.
- ✅ **RuleEngine Fuzz Campaign (v6.5.159)**: fuzz target expanded from 1 surface to 4 (validator, expansion, multi-rule matching, YAML loader) — 288k+ real parser execs, corpus 4→84 persisted units, zero crashes. Coverage breadth beat iteration count (old narrow target: 17.8M trivial runs, no signal).
- ✅ **OmniFlow Persistence Wired (v6.5.158)**: the engine's SQLite save/load existed but had zero callers (dead code). Now: CLI `flow save` + auto-load on list/run (`--db=` convention), C API `fo_bobfilez_flow_save/load` with a shared engine across the flow surface, 6 tests (578 total).
- ✅ **Perf Harness Alive (v6.5.157)**: `fo_benchmarks.exe` was silently dead — four FFmpeg-era DLLs missing from the deploy made the loader fail (exit 127) which LOOKED like "zero benchmarks registered". DLLs restored, deploy warning now names the real target + consequence, `scripts/gen_bench_tree.py` generates deterministic trees locally (no external downloads), `benchmarks/README.md` documents the gotcha. BM_Hasher_Fast64 measures ~1.55 GiB/s.
- ✅ **Windows Filename-Hazard Lint Rules (v6.5.156)**: std linter detects ReservedName (CON/PRN/AUX/NUL/COM1-9/LPT1-9), TrailingDotSpace, and LongPath (>259) — the same classes organize refuses to write are now findable on existing trees. Pure predicates (filesystem cannot create these hazards faithfully) + clean-tree no-false-positive integration. Tests 568 → 572.
- ✅ **Cloud Scanners Real Again (v6.5.155)**: pagination stress mode (1,250 objects x 3 providers, all pass) exposed and fixed three bugs — the Azure `env_lookup` thread_local aliasing bug (container name became the connection string; every Azure scan died with WinHTTP 12005), the URI path-gate rejection (`gdrive://` roots), and harness assertions that counted dict keys instead of items. Open item "pagination stress tests" CLOSED.
- ✅ **Rename-Batch Crash Windows (v6.5.154)**: `RenameBatchCrashWindowsLoseNothing` — intent-commit and post-rename kill windows lose nothing; partial batches complete on re-run and fully undo by batch.
- ✅ **Safety Contract Page (v6.5.153)**: `/safety.html` documents the seven tested guarantees (preview-first, quarantine not delete, full undo/--restore/--dismiss, crash safety, tamper-evident ledger, forged-journal refusal, vault sealing), each pinned to its test by name. Linked from all three dashboard lanes. **Roadmap Phase B (Trust & Safety) complete.**
- ✅ **`undo --restore` (v6.5.152)**: quarantine deletes reversible (identity-verified, no-replace, recreated sources skipped by name); wired through CLI, unified dashboard, React History.
- ✅ **Test Tree Complete (v6.5.151)**: all 46 test files wired (34 recovered TUs compile clean against current APIs); suite 95 → 566 GTest cases (565 pass / 1 env-skip). Triage fixed two real core deadlocks (`stop_autodev_loop` join-under-lock; `~EnhancedCopyEngine` same class) and two stale-test drifts. 566/566 ctest + 43/43 wiring (pending final gate).
- ✅ **Safety Standard**: `organize`/`rename`/`rename-batch`/`delete-duplicates` are preview-by-default (`--apply` to act, `--dry-run` always wins); delete-duplicates quarantines into `to-delete/` and never hard-deletes; quarantine invisible to all scanners.
- ✅ **Multi-Model Consensus Execution**: 3-leg consensus (muse.ai sidechat + Gemini + ChatGPT via Edge CDP) drove the honesty pass (AGENTS.md Product Verdict + maturity matrix), GUI-lane archival (`archive/gui-lanes-2026-12-01/`, Qt6 frozen), and roadmap rewrite.
- ✅ **C API Export Tested + Missing-Root Rejection**: export json/csv/html covered (last untested C API family); `collect_files` rejects missing roots at all 11 call sites (was plausible empty success).
- ✅ **Validation**: 165/165 ctest + 41/41 wiring, 0 warnings /W4 MSVC.

- ✅ **C API Organize Dry-Run**: Extended the direct `fo_c_api` seam with organize dry-run JSON and summary helpers, enabling native consumers to preview file organization moves safely through the C ABI.
- ✅ **C API Count Helpers**: Extended the direct `fo_c_api` seam with count JSON and summary helpers that combine file counting with duplicate detection and wasted-space calculation.
- ✅ **SearchEngine Integration**: Added `SearchEngine` as an accessible member of the `Engine` class via `engine.search_engine()`, requiring out-of-line constructor/destructor management for MSVC 2019 compatibility.
- ✅ **21 New Tests (74 → 95)**: Added 15 comprehensive SearchEngine tests and 5 new C API tests, all passing.

- ✅ **BobGUI General Consistency and Field Awareness**: Refined the BobGUI lane to use explicitly structured idle output (Panel Mode, Field Roles, Current Working Values), standardized "Ready" and "Running" status label patterns, and provided more specific success messaging that acknowledges retained field state.
- ✅ **BobGUI Status + Field-Role Clarity**: Refined the BobGUI lane so ready/running status text now better reflects backend mode and active operation names, while the ignore-reset guidance now more explicitly explains the role of the ignore pattern and reason fields for repeated rule-management workflows.
- ✅ **BobGUI Output Formatting Polish**: Refined the BobGUI lane so pending output now includes clearer context/execution structure, workflow-aware target headings, and more consistent result-section headings across both direct and CLI-backed output paths.
- ✅ **BobGUI Operation Label Polish**: Refined the BobGUI lane so pending output, CLI/direct result headers, and related status phrasing now use clearer human-facing operation names instead of exposing raw internal operation keys.
- ✅ **BobGUI Field Persistence Polish**: Refined the BobGUI lane so idle output now shows the panel's current working values and success messages better acknowledge retained path/reason state, helping repeated workflows feel more deliberate.
- ✅ **BobGUI General Success-State Polish**: Refined the BobGUI lane so successful actions across the wider workflow family now use more contextual status text, while startup and cleared-output guidance both use a stronger shared idle-state explanation of backend mode and control responsibilities.
- ✅ **BobGUI Ignore Success-State**: Refined the BobGUI completion flow so successful ignore add/remove actions now clear the pattern field and present more workflow-aware status text, leaving the UI in a cleaner next-step state for repeated rule management.
- ✅ **BobGUI Post-Action Guidance**: Refined the BobGUI output surface so completed actions now include contextual next-step guidance and richer in-progress messaging, helping the user maintain momentum across the now-broader operational workflow set.
- ✅ **BobGUI Action Grouping Polish**: Refined the BobGUI lane by grouping controls into clearer sections for filesystem actions, operational listings/ignore actions, and utilities, while also making several button labels more explicit and aligned with the actual workflow behavior.
- ✅ **BobGUI Usability Polish**: Refined the BobGUI control surface with richer in-progress output, clearer initial guidance, and small operational helpers such as **Reset Ignore Fields** and **Clear Output**, making the now-broader BobGUI workflow surface easier to operate.
- ✅ **BobGUI Direct Ignore Actions**: Extended the direct `fo_c_api` seam with ignore add/remove JSON/summary helpers and upgraded BobGUI with dedicated ignore pattern/reason inputs plus add/remove buttons, making ignore management actionable in direct mode instead of read-only.
- ✅ **BobGUI Direct History + Ignore**: Extended the direct `fo_c_api` seam with history and ignore-rule JSON/summary helpers, allowing BobGUI to prefer direct native integration for those database-backed workflows too while preserving per-operation CLI fallback resilience.
- ✅ **History + Ignore Frontend Parity**: Expanded the React/Express SPA with real **History** and **Ignore Rules** tabs plus add/remove ignore-rule management, and expanded BobGUI with path-free **History** / **Ignore Rules** operations routed honestly through its per-operation CLI fallback model.
- ✅ **Lint Matrix Completion**: Expanded the remaining practical frontend gaps for lint by adding a real **Lint** tab to the BTK demo and exposing the existing `/api/lint` capability through the React/Express SPA, making lint one of the clearest cross-lane workflows in the current frontend matrix.
- ✅ **Native Lint Parity**: Expanded the Qt, BobUI, and JUCE demo lanes so each now exposes a real **Lint** workflow backed by the registered `std` linter, reducing another clear practical feature gap between the web/CLI/BobGUI layers and the native demo matrix.
- ✅ **BobGUI Lint Direct Parity**: Extended the direct `fo_c_api` seam and `frontends/bobgui_app` so lint now participates in the same preferred-direct / fallback-CLI BobGUI model as scan, duplicates, statistics, hash, and metadata.
- ✅ **BobGUI Resilient Fallback**: Refined `frontends/bobgui_app` so the BobGUI lane now falls back to `fo_cli` per operation when a direct `fo_c_api` action is unavailable or fails, instead of treating direct mode as brittle all-or-nothing behavior.
- ✅ **BTK Frontend Parity Expansion**: Expanded the `frontends/btk` demo so the BTK/CopperSpice lane now exposes **Statistics**, **Hasher**, and **Metadata** in addition to **Scanner** and **Duplicates**, reducing one of the clearest remaining practical capability gaps inside the native demo matrix.
- ✅ **Native Metadata Parity**: Expanded the Qt, BobUI, and JUCE demo lanes so each now exposes a real **Metadata** workflow backed by the registered metadata provider, reducing one of the clearest remaining practical feature gaps between the web lane and the native demo matrix.
- ✅ **BobGUI Summary Mode**: Extended the direct `fo_c_api` seam with human-readable summary helpers and updated `frontends/bobgui_app` so BobGUI direct mode now renders structured summary output instead of raw JSON while keeping the `fo_cli` fallback path intact.
- ✅ **BobGUI Direct Wiring + C Consumer Validation**: Updated `frontends/bobgui_app` so the BobGUI lane now prefers direct `fo_c_api` integration when available and otherwise falls back to `fo_cli`. Added Meson-side direct C API discovery, a real C consumer smoke test (`tests/c_api_smoke.c`), and root-level `enable_testing()` so `ctest --test-dir build-msvc` now correctly exercises the full validation surface.
- ✅ **BobGUI C API Shim**: Added a small native C ABI library target, `fo_c_api`, exposing JSON-returning wrappers for scan, duplicates, statistics, hash, and metadata workflows plus explicit string-lifetime helpers and error reporting. This creates the first honest direct-integration seam for future BobGUI/native-C consumers without forcing them through the full C++ API surface.
- ✅ **BobGUI CLI Bridge Expansion**: Reworked `frontends/bobgui_app/main.c` from a static placeholder into a functional BobGUI-native control surface with a path entry, action buttons, status messaging, a scrollable output view, and asynchronous CLI-backed actions for scan, duplicates, statistics, hash, and metadata.
- ✅ **Frontend Parity Expansion**: Continued the new `frontends/` strategy by broadening the practical workflow surface instead of leaving the newer lanes at scan-only scaffolding.
- ✅ **React Web UI (No-Build SPA)**: The `bobui_web/public/react/app.js` React frontend now exposes interactive **Scanner**, **Duplicates**, **Statistics**, **Hasher**, and **Metadata** views backed by the Express/CLI bridge, with corrected handling for the real CLI JSON shapes.
- ✅ **Qt Demo Expansion**: Expanded `fo_qt_demo` into a broader Qt Widgets frontend with **Dashboard**, **Scanner**, **Duplicates**, **Statistics**, and **Hasher** tabs, each calling real `fo_core` logic off the UI thread.
- ✅ **BobUI Demo Expansion**: Expanded the `fo_bobui_demo` QML lane to the same next-tier workflow family through `QmlEngineWrapper`, proving that the BobUI demo can drive real scan/duplicate/stat/hash backend actions once a compatible Qt runtime is present.
- ✅ **Pure Qt Lane Decoupling**: Stopped routing the plain Qt demo through BobUI-specific Qt package discovery and updated `scripts/build_qt_gui.bat` to auto-detect the visible `D:\Qt\6.11.0\mingw_64` host kit while warning honestly about the current MinGW-vs-MSVC mismatch.
- ✅ **JUCE Native Parity**: Expanded the `fo_juce_demo` target (`frontends/juce/src/main.cpp`) to invoke an asynchronous native OS file browser (`juce::FileChooser`). It triggers a directory selection which routes directly into the C++ `fo::core::Registry<fo::core::IFileScanner>` executing a true backend `std` scan, aggregating byte sizes, and safely reporting accurate results directly to the JUCE GUI canvas without blocking the main message thread.
- ✅ **Multi-Frontend Matrix**: Added demo targets for plain Qt6, BobUI, JUCE, BTK, and BobGUI to explicitly support the multi-framework requirement. Added a lightweight React Web UI alongside the classic `bobui_web` dashboard. Added `libs/JUCE` as a submodule and officially tracked `libs/bobui` and `libs/btk` in `.gitmodules`. Added explicit build scripts for the new frontend demos.

- ✅ **BobUI Runtime Reality Check**: Refined the active BobUI direction so bobfilez now treats BobUI as the active Omni/UI layer while discovering Qt6 packages via `QT6_ROOT` / `QT_ROOT` / `QTDIR` / `CMAKE_PREFIX_PATH` instead of over-assuming the local BobUI tree is always a complete self-contained Qt6 QML provider.
- ✅ **BobUI MSVC qtmochelpers Fix**: Patched `libs/bobui/src/corelib/kernel/qtmochelpers.h` so the in-place MSVC BobUI build gets past the old `qlocale.cpp` / `qtmochelpers.h` generic-lambda lookup failure; pushed the fix upstream and advanced the bobfilez gitlink to the merged BobUI `main` state.
- ✅ **BobUI Host Runtime Boundary Clarified**: Confirmed BobUI's own CI expects external Qt modules such as `qtdeclarative`, and confirmed this host's visible Qt6 QML desktop kit under `D:\Qt` is currently `mingw_64` rather than MSVC; the current native blocker is therefore an honest runtime/toolchain mismatch plus the still-incomplete local BobUI QML package surface, not just the old `QLocale` source failure.
- ✅ **Native UI Profile Listing**: Added a user-facing `--list-native-ui-profiles` command so the launch-profile architecture is discoverable without inspecting code, while preserving the default launch behavior when the flag is absent.
- ✅ **Explorer-Only Native Launch Profile**: Added the second genuinely alternate named launch profile, `omni-explorer-only`, backed by its own focused root QML surface (`qrc:/ExplorerShell.qml`) hosting `ExplorerWindow` with a local `FileModel` and minimal shell shim.
- ✅ **Dashboard-Only Native Launch Profile**: Added the first genuinely alternate named launch profile, `omni-dashboard-only`, backed by a different root QML surface (`qrc:/DashboardShell.qml`) instead of being a fake alias of the full shell root.
- ✅ **Native UI Profile CLI Selection**: Implemented the seventh Option C refinement by adding a command-line selection seam for named launch profiles with explicit CLI > env > default precedence.
- ✅ **Native UI Profile Environment Selection**: Implemented the sixth Option C refinement by adding an environment-driven selection seam for named launch profiles via `BOBFILEZ_NATIVE_UI_PROFILE`, with safe fallback to the default profile when unset or unknown.
- ✅ **Native UI Profile Registry**: Implemented the fifth Option C refinement by adding a small registry/helper layer for named launch profiles and runtime bundles, allowing the bootstrap to select the default profile by name instead of directly constructing policy inline.
- ✅ **BTK Upstream Refresh**: Updated `libs/btk` to the newer upstream master, rebased the two required local MSVC fixes on top of it, confirmed BTK still builds successfully on this host, and verified bobfilez still stops at the same honest downstream boundary: missing `Declarative`.
- ✅ **Native UI Launch Profiles and Runtime Bundles**: Implemented the fourth Option C refactor by replacing the raw launch-config callback bag with clearer named policy units: `NativeUiRuntimeBundle` for runtime/registration policy and `NativeUiLaunchProfile` for shell launch policy.
- ✅ **Native UI Launch Config**: Implemented the third Option C refactor by turning active shell launch policy into explicit configuration data (`NativeUiLaunchConfig`) so the bootstrap no longer hardcodes the main QML URL, registration bundle, runtime factory, and root-object failure policy inline.
- ✅ **Native UI Runtime Policy Extraction**: Implemented the second Option C refactor by separating bootstrap orchestration, declarative runtime construction, and QML type-registration policy into narrower units (`NativeUiBootstrap`, `NativeUiRuntime`, and `OmniQmlRegistration`) while preserving the active runtime behavior.
- ✅ **Native UI Bootstrap Seam**: Implemented the first real Option C refactor by extracting the active shell runtime bootstrap out of `gui/omni/src/main.cpp` and into a narrower `NativeUiBootstrap` seam, reducing direct provider coupling while preserving the current runtime behavior.
- ✅ **BTK Framework Decision Matrix**: Converted the BTK probe series into an explicit architecture decision. The documented least-destructive app strategy is now to keep bobfilez on its modern QQml-style shell path, reduce provider coupling, and treat BTK modernization as a separate upstream R&D effort rather than the immediate shell runtime target.
- ✅ **BTK Native Provider Probe Round 5**: Confirmed the compatibility gap is also a framework-generation mismatch: BTK's current declarative surface is `QDeclarative*`-era and no real `QQml*` / `QQuick*` provider surface was found, while bobfilez's active native bootstrap is explicitly `QQmlApplicationEngine`-based.
- ✅ **BTK Native Provider Probe Round 4**: Experimentally re-enabled BTK `Declarative` just long enough to prove the gap is deeper than a missing top-level component toggle: the module immediately hits stale declarative-specific CMake, obsolete metatype usage, and fatal missing QtScript-era headers such as `QtScript/qscriptvalue.h`.
- ✅ **BTK Native Provider Probe Round 3**: Repaired BTK's earlier MSVC build blockers, confirmed `scripts/build_btk_inplace.bat` now produces real framework outputs such as `CsCore2.1.lib`, and proved the next bobfilez-side blocker is now the absence of an exported `Declarative` / QML component in the current BTK package surface.
- ✅ **BTK Native Provider Probe Round 2**: Added a dedicated BTK build-tree package-prep step, repaired import-prefix handling for the prepared BTK/CopperSpice export files, and confirmed the remaining blocker is now the absence of built BTK libraries (for example `CsCore2.1.lib`) after BTK's own build fails in `btkinputowner.*`.
- ✅ **BTK Native Provider Probe**: Registered `libs/btk` as a real tracked submodule, confirmed BTK configures in place on this host, fixed the initial BTK package-hint ordering bug in `cmake/BTKFrameworkSetup.cmake`, and demonstrated that the current blocker is now BTK build/export readiness rather than legacy BobUI wiring.
- ✅ **BTK Native Framework Switch**: Replaced the active BobUI/Qt-fork integration path with a BTK-oriented provider model, added `cmake/BTKFrameworkSetup.cmake`, renamed the native GUI scripts to `build_btk_*.bat`, removed the BobUI-specific `OmniQmlRegistration` bootstrap dependency, and replaced active BobUI QML imports in the photo panels.
- ✅ **QtQuick.Controls Gamification Reduction**: Removed `QtQuick.Controls` usage from `GamificationPanel.qml`, replacing labels, the `ProgressBar`, the `GroupBox` section, and the stock `ToolTip` behavior with plain `QtQuick` primitives and local helper components, reducing the global controls-import footprint from 35 QML files to 34.
- ✅ **Fifth Routed-Panel Controls-Free Milestone**: Confirmed the panel-layer migration rule now extends beyond simple dashboard cards into a lightweight hover-detail surface, still without reintroducing stock Controls.
- ✅ **QtQuick.Controls Forensic Reduction**: Removed `QtQuick.Controls` usage from `ForensicPanel.qml`, replacing labels, buttons, the `GroupBox` section, and the stock `ScrollBar` attachment with plain `QtQuick` primitives and local helper components, reducing the global controls-import footprint from 36 QML files to 35.
- ✅ **Fourth Routed-Panel Controls-Free Milestone**: Confirmed the panel-layer migration rule is holding across multiple dashboard-style surfaces, strengthening confidence in continued selective reduction.
- ✅ **QtQuick.Controls Recovery Reduction**: Removed `QtQuick.Controls` usage from `RecoveryPanel.qml`, replacing labels, buttons, and the `GroupBox` section with plain `QtQuick` primitives and local helper components, reducing the global controls-import footprint from 37 QML files to 36.
- ✅ **Third Routed-Panel Controls-Free Milestone**: Confirmed the panel-layer pattern is now supported by three successful dashboard-style conversions, strengthening the case for continuing with similar low-diversity panels before richer surfaces.
- ✅ **QtQuick.Controls Swarm Reduction**: Removed `QtQuick.Controls` usage from `SwarmPanel.qml`, replacing labels, buttons, the `GroupBox` section, and the `ProgressBar` with plain `QtQuick` primitives and local helper components, reducing the global controls-import footprint from 38 QML files to 37.
- ✅ **Second Routed-Panel Controls-Free Milestone**: Confirmed the panel-layer pattern is holding: self-contained dashboard-style panels remain the safest next-wave candidates after the shell-assets layer.
- ✅ **QtQuick.Controls Digital Rot Reduction**: Removed `QtQuick.Controls` usage from `DigitalRotPanel.qml`, replacing labels, buttons, and the `GroupBox` section with plain `QtQuick` primitives and local helper components, reducing the global controls-import footprint from 39 QML files to 38.
- ✅ **First Routed-Panel Controls-Free Milestone**: Confirmed the campaign has successfully moved beyond shell assets and into the routed panel layer, starting with the simplest interaction-light panel target.
- ✅ **QtQuick.Controls Dashboard Reduction**: Removed `QtQuick.Controls` usage from `Dashboard.qml`, replacing labels, buttons, `GroupBox`, and `ProgressBar` usage with plain `QtQuick` primitives and local helper components, reducing the global controls-import footprint from 40 QML files to 39.
- ✅ **Shell-Assets Controls-Free Milestone**: Confirmed `gui/omni/assets/` now contains zero QML files importing `QtQuick.Controls`.
- ✅ **QtQuick.Controls Main Host Reduction**: Removed `QtQuick.Controls` usage from `main.qml` by converting the localized notification-center surface to plain `QtQuick` primitives, reducing the global controls-import footprint from 41 QML files to 40.
- ✅ **QtQuick.Controls OmniPeek Reduction**: Removed `QtQuick.Controls` usage from `OmniPeekOverlay.qml`, replacing labels, header/buttons, and the `ScrollView`/`TextArea` stack with lighter `QtQuick` primitives and reducing the global controls-import footprint from 42 QML files to 41.
- ✅ **QtQuick.Controls Explorer Reduction**: Removed `QtQuick.Controls` usage from `ExplorerWindow.qml`, replacing labels, buttons, delegates, and the stock scroll bar with lighter `QtQuick` primitives and reducing the global controls-import footprint from 43 QML files to 42.
- ✅ **QtQuick.Controls Second Reduction**: Removed `QtQuick.Controls` usage from `DesktopIcons.qml`, `NexusPulse.qml`, and `WindowManager.qml`, reducing the global controls-import footprint further from 46 QML files to 43.
- ✅ **QtQuick.Controls Initial Reduction**: Removed `QtQuick.Controls` usage from `Taskbar.qml` and `StartMenu.qml`, replacing trivial stock controls with lighter `QtQuick` primitives and reducing the global controls-import footprint from 48 QML files to 46.
- ✅ **BobUI Registration Alignment**: Corrected the stale `OmniUI/core` path to the real `OmniUI/omnicore` layout, wired BobUI omnicore sources/includes into the GUI targets, and added a real `OmniUI::registerQmlTypes()` call in the native shell bootstrap.
- ✅ **GraphicalEffects Full Removal**: Simplified the six remaining real GraphicalEffects users and fully removed `QtGraphicalEffects` / `Qt5Compat.GraphicalEffects` usage from the entire `gui/` tree.
- ✅ **GraphicalEffects Import Cleanup**: Audited actual versus dead effect usage and removed stale `QtGraphicalEffects` / `Qt5Compat.GraphicalEffects` imports from 27 QML files while preserving the small set of files that still genuinely use `DropShadow` / `FastBlur`.
- ✅ **QtCharts Removal**: Removed the dead `QtCharts` import from `EnhancedFileOpsPanel.qml`; the panel's live speed graph was already implemented with a `Canvas`, so this safely shrank the GUI dependency surface without affecting behavior.
- ✅ **Markdown WebEngine Removal**: Added a native `NativeMarkdownView` preview item, removed `QtWebEngine` / `WebEngineView` usage from `MarkdownViewerPanel.qml`, and removed `WebEngineQuick` from the `fo_omni` dependency set while confirming the remaining BobUI consumer blocker is still `Qt6Qml`.
- ✅ **BobUI Native Migration Audit**: Added `docs/ai/implementation/BOBUI_NATIVE_MIGRATION_AUDIT.md` and confirmed the current shell is still ~10k lines of QML; removing `WebEngineQuick` is feasible, but removing `QtQuick` itself is not realistic with current BobUI because BobUI widgets are built on `QQuickItem` / `QQuickPaintedItem`.
- ✅ **BobUI In-Place Build Probe**: Added `scripts/build_bobui_inplace.bat` and confirmed BobUI can export a top-level `Qt6Config.cmake` from an in-place developer build, but the current BobUI tree still lacks `Qt6Qml` and therefore is not yet a full drop-in provider for bobfilez's GUI targets.
- ✅ **BOBGUI Comparison Added**: Added `libs/bobgui` as a submodule and documented the architectural comparison in `docs/ai/implementation/BOBGUI_VS_BOBUI.md`; conclusion: BobUI remains the correct primary native UI foundation for bobfilez.
- ✅ **BobUI Submodule Updated**: Advanced `libs/bobui` to `581de545a4` from upstream `origin/main`.
- ✅ **BobUI-First GUI Provider Wiring**: Added `cmake/BobUIQtSetup.cmake` and updated the root build so GUI / Omni targets prefer the local BobUI fork (`libs/bobui` / `BOBUI_ROOT`) as the Qt6 package provider instead of assuming a separately installed stock Qt.
- ✅ **BobUI Probe Script & Findings**: Added `scripts/build_bobui_gui.bat` and confirmed that a raw `libs/bobui` checkout is detected but still fails GUI configure until BobUI exports a built Qt6 package layout (`Qt6Config.cmake`).
- ✅ **BobUI Integration Documentation**: Added `docs/ai/implementation/BOBUI_PROVIDER_SETUP.md` and updated `README.md` to clarify that BobUI is a Qt fork supplying normal `Qt6::*` targets, not a separate target namespace.
- ✅ **Go-Port Status Clarified**: Confirmed there is no active bobfilez Go port in the current repository state, and removed the obsolete `filez-java/` experiment so no alternate port is currently maintained in-tree.
- ✅ **Headless Build Stabilization**: Added `scripts/build_headless.bat`, optionalized native `ffmpeg`/`chromaprint` behind the `media-analysis` feature in `vcpkg.json`, fixed headless MSVC compile issues across the expanded core/CLI surface, and verified a successful `build-msvc` build.
- ✅ **Build Verification**: Confirmed `fo_core`, `fo_cli`, `fo_tests`, and benchmark binaries build successfully in the headless MSVC profile; ran `build-msvc/tests/fo_tests.exe` with **63 / 63 tests passing**.
- ✅ **Tracked-Only Status Workflow**: Added `scripts/repo_status.py` and documented that `git status --untracked-files=no` avoids the current Windows long-path warning path while still surfacing tracked changes and dirty submodules.
- ✅ **Generated Build Artifact Purge**: Removed tracked/generated component `build_output/` trees and documented the cleanup in `docs/ai/implementation/REPO_HYGIENE_CLEANUP.md`.
- ✅ **OmniShell Route Audit**: Added `docs/ai/implementation/OMNISHELL_ROUTE_AUDIT.md` to map shell route coverage across `main.qml`, Start Menu, Taskbar, and explorer-driven launch surfaces.
- ✅ **Taskbar Launcher Wiring**: Replaced placeholder taskbar app icons with real Bobfilez launchers for Explorer, OmniGit, OmniVision, OmniAudio, OmniTerminal, and OmniShare, including active-panel indicators.
- ✅ **OmniShell Bootstrap Stabilization**: Fixed the standalone OmniUI target to compile `TreemapModel.cpp`, register `fo::gui::TreemapModel` correctly, and boot from `qrc:/main.qml` using a lean Qt-native startup path.
- ✅ **Grand Architecture**: Added `ARCHITECTURE.md` to document the unified OmniShell / Omni-tool architecture, subsystem taxonomy, product-parity goals, and current codebase metrics.
- ✅ **OmniShare Secure File Drops**: Built-in HTTPS-style share-link workflow with expiring links, revocation, and self-hosted transfer concepts.
- ✅ **OmniTerminal AI Shell**: Embedded terminal surface with AI command suggestions and shell-session orchestration concepts.
- ✅ **OmniCluster Distributed Compute**: Swarm-backed multi-node compute abstraction for render/crack/OCR-style grid workloads.
- ✅ **OmniCrypt**: Military-grade encryption (XChaCha20-Poly1305) and LSB Steganography (`opencv`) allowing users to hide encrypted payloads invisibly inside carrier images or videos for plausible deniability.
- ✅ **OmniVerse 3D Explorer**: Spatial Computing UI. Renders the file system as an interactive 3D universe using `raylib`, complete with physics and VR support.
- ✅ **OmniGit Version Control**: Integrated `libgit2` for professional Git repository management, visual commit graphs, inline diffing, and staging.
- ✅ **OmniPeek Quick Look**: Press `Spacebar` to instantly preview 3D models (`raylib`), videos (`mpv`), binaries (`radare2`), and databases (`sqlite3`) via a floating holographic overlay.
- ✅ **OmniClerk (AI Secretary)**: Autonomous document ingestion pipeline using Tesseract OCR, BERT NER, and auto-filing.
- ✅ **OmniSec Cybersecurity**: Built-in malware analysis, binary reverse engineering, and password cracking using `ssdeep`, `radare2`, and `hashcat`.
- ✅ **OmniAudio DAW**: Professional Digital Audio Workstation integrated into the shell with multitrack mixing, VST/DSP effects, Shazam-style track identification, and AI Stem Separation (Vocals/Drums/Bass) via Meta Audiocraft.
- ✅ **OmniVision NLE**: Non-Linear Editor integrated into the shell using OpenTimelineIO, OpenColorIO, and MPV for pro-grade media editing and color grading.
- ✅ **OmniMount VFS**: Native OS integration via Dokany/FUSE allowing semantic searches, live folders, and data swarms to be mounted as real OS drive letters (e.g., `Z:\`).
- ✅ **OmniOracle**: Local LLM RAG (Retrieval-Augmented Generation) copilot that allows conversational interaction with the filesystem, automated workflow dispatching, and intelligent document summarization.
- ✅ **OmniTimeMachine**: Continuous Data Protection (CDP) engine capturing binary deltas (via `librsync`/`zstd` concepts) to allow instant file reversion.
- ✅ **Time Machine UI**: Timeline scrubbing interface (`TimeMachinePanel.qml`) allowing users to visualize and restore previous states of any file.
- ✅ **OmniFlow Automation**: Node-based visual programming editor (`OmniFlowPanel.qml`) allowing users to drag and drop Triggers, Conditions, and Actions.
- ✅ **OmniGraph**: Semantic Knowledge Graph database tracking relationships between files, tags, people, and locations.
- ✅ **Graph Visualization**: Interactive Force-Directed Graph UI (`OmniGraphPanel.qml`) allowing natural navigation of data without rigid folder structures.
- ✅ **Digital Notary**: Cryptographic file signing (Ed25519/SHA-512) to ensure authenticity and tamper-proof distribution.
- ✅ **Remote Explorer**: Integrated SFTP, SMB, and Cloud storage directly into the OmniShell sidebar for native remote file management.
- ✅ **Self-Healing Filesystem**: Proactive bit-rot detection and automated recovery from swarm/cloud mirrors.
- ✅ **Forensic Recovery UI**: Comprehensive panel for undeleting files and restoring corrupted data via "The Data Resurrection" suite.
- ✅ **OmniShell v5**: Full Windows 11 Shell replacement with window tiling, snapping, desktop icons, and multi-monitor coordination.
- ✅ **Data Swarm (P2P)**: Distributed Nexus for node-to-node synchronization of indexes and audit logs.
- ✅ **Media Asset Manager (MAM)**: Universal control center for video/audio/image assets with batch AI tagging and transcoding.
- ✅ **AI Semantic Tagging**: Autonomous content analysis (MobileNet/BERT) to assign descriptive tags.
- ✅ **Forensic Audit UI**: High-integrity ledger verification panel for corporate and legal file auditing.
- ✅ **Live Data Topology**: TreemapPanel wired to real C++ `TreemapEngine` for live disk usage visualization.
- ✅ **Web Dashboard 2.0**: High-fidelity HTML/CSS shell dashboard with live file explorer and system telemetry.
- ✅ **Native Cloud Integration**: AWS S3, Google Drive, and Azure mounted as virtual drives in OmniShell.
- ✅ **OmniCommand Dashboard**: High-fidelity system telemetry, Nexus task monitoring, and storage health metrics.
- ✅ **Gamified Cleanup**: XP/Level system and achievements for disk organization.
- ✅ **Live Folders (VFS)**: Dynamic virtual directories based on Everything-style queries.
- ✅ **Autonomous Data Pruning**: AI agent identifies "Digital Rot" (obsolete installers, media cache, forgotten data).
- ✅ **Forensic Audit Ledger**: Immutable, append-only operation log with tamper-detection hashes (Migration 5).
- ✅ **OmniShell Transformation**: High-fidelity Windows 11 Shell replacement with Taskbar, Start Menu, Desktop Icons, and Multi-window Manager.
- ✅ **Visual Discovery**: Tinder-style near-duplicate image cleaner (confirm/reject swipes).
- ✅ **Zero-Copy Sorter**: Integrated ReFS/Btrfs reflink sorting for instant moves/copies.
- ✅ **Shadow Deduplication**: Background worker (Nexus-managed) that silently identifies redundant data and notifies the shell.
- ✅ **Encrypted Vault**: Password-protected AES-256-GCM storage for sensitive files flagged by PII Sentinel.
- ✅ **Nexus Master Clock**: Unified scheduling and resource arbitration across all engines.
- ✅ **Java Parity**: Brought Java port up to v4.0 architectural parity.
- ✅ **Enhanced File Ops (TeraCopy+FastCopy+UltraCopier+SuperCopier parity)**: `EnhancedCopyEngine` with I/O tuning, job queue, per-file error handler, live speed graph, NTFS ADS/ACL preservation, `AdvancedArchiveManager` with in-archive browser/editor.
- ✅ **Universal File Conversion**: FFmpeg/ImageMagick/Pandoc/Ghostscript/Calibre/Poppler/wkhtmltopdf/libvips backends.
- ✅ **Batch Rename**: 15-rule chain engine with Character Map and Scripting support.
- ✅ **Search Engine**: Everything+grepWin+AgentRansack parity with index-accelerated search.

- ✅ **Forensic Audit Ledger**: Immutable, append-only operation log with tamper-detection hashes (Migration 5).
- ✅ **Visual Discovery**: Tinder-style near-duplicate image cleaner (confirm/reject swipes).
- ✅ **Zero-Copy Sorter**: Integrated ReFS/Btrfs reflink sorting for instant moves/copies.
- ✅ **Shadow Deduplication**: Background worker (Nexus-managed) that silently identifies redundant data and notifies the shell.
- ✅ **Encrypted Vault**: Password-protected AES-256-GCM storage for sensitive files flagged by PII Sentinel.
- ✅ **Nexus Master Clock**: Unified scheduling and resource arbitration across all engines.
- ✅ **Java Parity**: Brought Java port up to v4.0 architectural parity.
- ✅ **Enhanced File Ops (TeraCopy+FastCopy+UltraCopier+SuperCopier parity)**: `EnhancedCopyEngine` with I/O tuning, job queue, per-file error handler, live speed graph, NTFS ADS/ACL preservation, `AdvancedArchiveManager` with in-archive browser/editor.
- ✅ **Universal File Conversion**: FFmpeg/ImageMagick/Pandoc/Ghostscript/Calibre/Poppler/wkhtmltopdf/libvips backends.
- ✅ **Batch Rename**: 15-rule chain engine with Character Map and Scripting support.
- ✅ **Search Engine**: Everything+grepWin+AgentRansack parity with index-accelerated search.

**Next Steps**: Use `python scripts/repo_status.py` for clean tracked-change inspection, continue investigating the remaining long-path untracked-scan issue with extended-path tooling if full `git status` must be cleaned up, finish build verification after dependency compilation completes, and continue backend-hardening for scaffold-heavy Omni systems.

## Handoff Protocol

Update this section when finishing a session:

---

### Update: 2026-12-08 (Session 64)

**Author:** Claude (autopilot)

**Scope:** v6.5.166 parallel search (the v6.5.165 identified target)

**Delivered:**

- ✅ Two-phase `SearchEngine::search`: serial traversal (symlink/ignore/depth only) + parallel match/grep workers (`num_threads` — existed in options but was never read; search was fully serial). Lock-free, per-slot results merged in walk order.
- ✅ Measured on the 20k-file / 33.8k-dir gen_bench_tree tree: filename 76.4s→15.0s (5.1x), content 435.3s→56.4s (7.7x). 579/579 tests unchanged.
- ✅ Gotcha caught pre-build: a stray `n` character in an edit's comment line (`once\nn    // max_results`) — always grep the edit site before building.

**Next:** scale benchmarks on bigger trees (verify scaling), Phase A remainder (real labeled datasets), bobui_web polish, owner decisions.

---

### Update: 2026-12-08 (Session 63)

**Author:** Claude (autopilot)

**Scope:** v6.5.165 first full benchmark baseline (Phase A profiling groundwork)

**Delivered:**

- ✅ Full 9-benchmark baseline captured + documented (`benchmarks/README.md`): ScanWin32 ~2.3x std walk, Fast64 3.16 GiB/s vs BLAKE3 288 MiB/s, content grep ~15x filename search.
- ✅ Optimization target for the profiling task identified: content-mode search parallel I/O.
- ✅ C API surface audit: consumer coverage complete (all headline commands have json/summary pairs; mutations scoped to preview + undo/ignore by safety contract).

**Next:** content-search parallel I/O (the identified hot path), scale benchmarks via gen_bench_tree, bobui_web polish, owner decisions.

---

### Update: 2026-12-08 (Session 62)

**Author:** Claude (autopilot)

**Scope:** v6.5.164 replace crash windows (Phase A fault-harness complete)

**Delivered:**

- ✅ `replace.after-backup`/`replace.after-write` checkpoints in `SearchEngine::replace_in_files` + `ReplaceCrashWindowsKeepBackups` (579 tests). Crash harness now covers Move/Rename/Delete/Vault/Replace.
- ✅ Audit note: `OperationType::Copy` journal records have NO producer (only `FileOpType::Copy` in the copy engine — different enum); the Copy crash gap is moot until something journals Copy.
- ✅ Phase A roadmap: pagination-stress + crash-harness tasks ticked with evidence.

**Next:** bobui_web polish continues, Phase A remainder (benchmarks on real datasets, hot-path profiling), owner decisions.

---

### Update: 2026-12-08 (Session 61)

**Author:** Claude (autopilot)

**Scope:** v6.5.163 flow DB selector consistency (bridge polish)

**Delivered:**

- ✅ `db` selector on all three flow routes (`list ?db=`, `run body.db`, `save body.db`) + "Workflow db (optional)" dashboard field. One workflow store addressable end-to-end (save previously accepted a store the UI could not read back).
- ✅ 2 wiring tests (49 total).

**Next:** bobui_web polish continues, Phase A remainder, owner decisions.

---

### Update: 2026-12-08 (Session 60)

**Author:** Claude (autopilot)

**Scope:** v6.5.162 batch-rename fuzz target (third fuzz surface)

**Delivered:**

- ✅ `fuzz/fuzz_batch_rename.cpp` — 3-rule chain through `BatchRenameEngine::apply_rules` (regex flavours, groups template, truncate, all five insert positions incl. negative AtIndex). 5.4M runs at ~45k exec/s, 125 corpus units, zero crashes.
- ✅ Fuzz CMake sanitizer foreach now covers all three targets.

**Fuzz campaign tally:** rule_engine (288k, 84 units) + search_regex (185k, 36 units) + batch_rename (5.4M, 125 units) = ~5.9M execs, zero crashes across the engine's three parser surfaces.

**Next:** bobui_web polish, owner decisions; archive fuzzing deprioritized (popen wrappers report failure on garbage — low yield vs in-process parsers).

---

### Update: 2026-12-08 (Session 59)

**Author:** Claude (autopilot)

**Scope:** v6.5.161 search/regex fuzz target (second fuzz surface)

**Delivered:**

- ✅ `fuzz/fuzz_search_regex.cpp` — real `SearchEngine::search()` walk, fuzzed query/mode/flags across Literal/Wildcard/Regex/FuzzyPath. 185,800 runs, 36 corpus units (`fuzz/corpus_search/`), zero crashes.
- ✅ Fuzz CMake sanitizer options generalized over both targets (the new one linked with no `main` — LNK2019 — until then).

**Next:** more fuzz surfaces (archive manager), bobui_web polish, owner decisions.

---

### Update: 2026-12-08 (Session 58)

**Author:** Claude (autopilot)

**Scope:** v6.5.160 flow-save surface wiring (Section 5: every backend feature reaches the UI)

**Delivered:**

- ✅ `POST /api/flow/save` (optional `db` param, `--db=` convention) + "💾 Save workflows" button on the OmniFlow dashboard card.
- ✅ 3 wiring tests (47 total) pinning the full CLI → bridge → dashboard chain, incl. a regression pin for the un-appended-button bug caught pre-ship.

**Next:** broader fuzz surfaces (archive/search), bobui_web polish pass, owner decisions.

---

### Update: 2026-12-08 (Session 57)

**Author:** Claude (autopilot)

**Scope:** v6.5.159 RuleEngine fuzz campaign + target expansion

**Delivered:**

- ✅ Fuzz target expanded 1→4 surfaces (validate_template, apply_rules expansion, multi-rule tags, load_rules_from_yaml). 288k+ parser execs, corpus 4→84 units persisted in `fuzz/corpus_rule_engine/`, zero crashes/leaks.
- ✅ Harness facts recorded (expand_template private; file_info.hpp doesn't exist; build_fuzzer.bat works on VS18 clang-cl).
- ✅ Also: OmniFlow persistence (v6.5.158) and a session-summary phantom-identifier reconciliation (`git log -S` verification) landed this cycle.

**Gotcha:** the pipe-lie trap (`build | tail && fuzz`) fuzzed a stale binary twice — always check the build's own exit code.

**Next:** continuous fuzzing corpus growth (infra ready), bobui_web polish, owner decisions.

---

### Update: 2026-12-08 (Session 56)

**Author:** Claude (autopilot)

**Scope:** v6.5.158 OmniFlow persistence wiring (dead-code feature made reachable)

**Delivered:**

- ✅ `fo flow save [--db=]` + auto-load on `list`/`run`; C API `fo_bobfilez_flow_save/load`; one shared engine across the C API flow surface.
- ✅ 6 persistence tests (round-trip, merge-over-seeds, failure contracts) — 578 total.
- ✅ Bug caught by smoke: flags don't reach `pargs` (consumed into `cfg`); `--db=` was silently ignored in a first cut. Fixed via `engine.database().db_path()`.
- ✅ Housekeeping: `opencv_world4100.dll` restored to the lean-deps store; TODO item "vcpkg tree repair + fresh build validation" closed with evidence.

**Next:** fuzz campaigns (RuleEngine), bobui_web polish, owner decisions.

---

### Update: 2026-12-08 (Session 55)

**Author:** Claude (autopilot)

**Scope:** v6.5.157 perf-harness revival + synthetic tree generator

**Delivered:**

- ✅ Root-caused the "zero benchmarks" mystery: loader failure (exit 127, 4 missing FFmpeg-era DLLs after the interrupted vcpkg restore) masquerading as empty registration. Restored DLLs to `build-lean-deps/x64-windows/bin/` + benchmarks dir; `BM_Hasher_Fast64` runs at ~1.55 GiB/s.
- ✅ `copy_runtime_deps.cmake` warning honesty (named "fo_tests" for every target — that hid the deploy↔runtime link).
- ✅ `scripts/gen_bench_tree.py` (seeded, idempotent, nondestructive) + `benchmarks/README.md` with the diagnostic playbook.

**Gotchas (also in HANDOFF):** pipes lie about exit codes (`| head; echo $?` reports head's status); Windows names the direct dependency, not the missing one; verify loader before trusting "no output" as "no results".

**Next:** optional BOSS corpora download, linter-rule expansion as warranted, Phase A remainder.

---

### Update: 2026-12-08 (Session 54)

**Author:** Claude (autopilot)

**Scope:** v6.5.156 Windows filename-hazard lint rules

**Delivered:**

- ✅ Three new LintTypes: `ReservedName`, `TrailingDotSpace`, `LongPath` — the hazard classes `organize` refuses to WRITE are now DETECTABLE on existing trees (audit before mutation).
- ✅ Pure predicates in `lint_interface.hpp` (the filesystem cannot faithfully create these hazards through normal APIs — Win32 strips "bad." to "bad" and refuses CON.txt — so rules are proven directly: case/extension variants, near-misses, exact 259/260 boundary) + clean-tree no-false-positive integration + long-path walk leg.
- ✅ CLI labels: RESERVED NAME / TRAILING DOT-SPACE / LONG PATH. Live smoke clean. Tests 568 → 572.

**Next:** benchmark dataset acquisition (BOSS/Synthetic-1M — network retry), further linter rules if warranted, Phase A remainder.

---

### Update: 2026-12-08 (Session 53)

**Author:** Claude (autopilot)

**Scope:** v6.5.155 Cloud-Scanner Suite — pagination stress + 3 real bugs

**Delivered:**

- ✅ `mock_cloud_scanners.py --stress`: 5 pages x 250 objects per provider (token/continuation/marker hand-offs all exercised); 1,250/1,250 pass on GDrive, S3, Azure.
- ✅ **Azure env-aliasing bug**: `env_lookup` shares one thread_local buffer; the factory kept two pointers and the container name became the connection string (host-less URL -> WinHTTP 12005 on every request). Fixed + `FO_AZURE_DEBUG=1` diagnostic (key names only).
- ✅ URI path-gate fix (`gdrive://`/`s3://`/`azure://` no longer rejected as nonexistent paths) + harness assertion fix (count `items`, not dict keys — the old "2 files" assert false-passed any payload).
- ✅ Audit: linter promise gap closed in reality (8/8 types implemented); `env_lookup` multi-call sites audited (only the Azure factory was bitten).

**Next:** benchmark dataset acquisition (BOSS/Synthetic-1M), linter-rule expansion, Phase A remainder.

---

### Update: 2026-12-08 (Session 51)

**Author:** Claude (autopilot)

**Scope:** v6.5.153 Safety Contract Page — Phase B completion

**Delivered:**

- ✅ `/safety.html` — seven test-pinned guarantees in plain language (`Pinned by:` names on every claim), linked from unified nav/footer/Group F and the React header (plain anchor, zero new hooks).
- ✅ Wiring test `safety contract page is served and linked from every lane` (wiring 43 → 44).
- ✅ Roadmap Phase B (Trust & Safety) fully DONE.
- ✅ Verified lint "blocker" reports naming nonexistent files (`ai_upscale_interface.hpp`, `pattern_scorer.cpp`/`nlp_utils.cpp`/`sse_handler.cpp`) — misattributions from another codebase; nothing to fix. Verify a file exists before honoring a lint finding.

**Next:** Phase A items (fault-injection for rename-batch windows, benchmark datasets, pagination stress) and linter-rule expansion.

---

### Update: 2026-12-08 (Session 49)

**Author:** Claude (autopilot)

**Scope:** v6.5.151 Test-Tree Wiring Complete + Deadlock Fixes

**Delivered:**

- ✅ Wired all 34 recovered test files: 33 into `fo_tests`, `test_autonomous_dev_protocol.cpp` standalone (its "int main" is a string literal in test data → links `gtest_main`). Compile triage CLEAN — no divergent-line drift at compile level. Suite 95 → 566 cases (565 pass / 1 known env-skip / 0 fail).
- ✅ Fixed two real core deadlocks found by the new tests: `stop_autodev_loop()` joined the watcher worker under `mtx_` while the callback takes `mtx_` (permanent hang; reproduced in `CheckpointIntegration`); `~EnhancedCopyEngine` joined workers under `queue_mtx_` while worker bodies take it. Both now join outside the lock.
- ✅ Fixed two stale-test drifts: IgnoreRepository regex-era patterns → glob contract; DistributedSync simulation wired its peer after the broadcast (hub delivered "to 0 peers").
- ✅ Repaired the `build-lean-deps` store (leptonica/abseil/tesseract/onnxruntime/opencv_world DLLs deleted by killed builds; configure hard-fails on CMake export validation). Restored from `build-msvc/cli|tests` applocal copies. `flatc.exe` still missing (tool-only).
- ✅ Validation: 566-case suite green, `fo_autonomous_dev_protocol_test` 3/3, `fo_c_api_smoke` exit 0, Node wiring 43/43.

**Known issues / next steps:**

1. Muse.ai consensus dispatch still blocked (request text in `scripts/archive/qa-audit-2026-12-07/`).
2. Stash@{1} apply decision pending.
3. Design note: swarm late-subscribers get no replay of missed updates.

---

### Update: 2026-12-07 (Session 48)

**Author:** Claude (autopilot)

**Scope:** v6.5.150 QA Audit Pass (dual-agent E2E) + Silent-Regression Recovery + Build-Host Hardening

**Delivered:**

- ✅ Recovered a silent work regression: HEAD left detached at Dec-3 commit `58ee92068` (Dec-6 checkout) had reverted uncommitted work with backdated mtimes; full recovery via `git reflog` + `checkout main` + `pull --ff-only`. Branch reconciliation: all recovery/backup branches 0 unique commits (fully absorbed); stashes triaged (deletion-heavy marker stash NOT applied).
- ✅ Audit via live Edge CDP :9222 + API sweep (32 calls / 27 endpoints): all non-2xx = correct contract behavior; Oracle RAG live-verified; tray smoke clean.
- ✅ **P1 fixed**: React Export tab crash (`exportPath` state hook missing entirely in `public/react/app.js`) — live-verified. **P2 fixed**: favicon 404.
- ✅ Build-host hardening: `VCPKG_VISUAL_STUDIO_PATH` pinned to VS2019 BuildTools in `build_headless.bat` (vcpkg's detect_compiler wedges against the VS18 Insiders install); root-caused the real wedge = parallel vcpkg instances deadlocking on `--x-wait-for-lock` over `vcpkg/.vcpkg-root` — run exactly ONE install at a time. Gotchas recorded in MEMORY.md.
- ✅ Docs: TODO live list, MEMORY observations, IDEAS status pass + new Product & Distribution section, HANDOFF v6.5.150, CHANGELOG, VERSION.md + version.hpp synced.
- ⚠️ Muse.ai consensus dispatch BLOCKED (send API 503 + composer collapsed); request staged in the thread composer for manual send.

**Known issues / next steps:**

1. vcpkg manifest reinstall running at handoff (aws-cpp-sdk-* half-deleted by earlier killed builds); then full build + ctest (expect 202/202 + 43/43 wiring).
2. Wire the 34 recovered test files (46 exist, 12 wired in tests/CMakeLists.txt) — never compiled vs current main; expect API drift.
3. One kill sweep used an unscoped process filter — flag if another project's build died ~23:16 EST 2026-12-07.

---

### Update: 2026-12-01 (Session 47)

**Author:** Claude

**Scope:** v6.5.147 Multi-Model Consensus Execution: Honesty Pass + GUI Archival + Safety Standard

**Delivered:**

- ✅ Ran 3-leg model consensus (muse.ai bobfilez sidechat + Gemini + ChatGPT via Edge CDP 9222); all three unanimous: "the engine is real, the empire is not — make the engine undeniable, make the docs honest." Artifacts in `scripts/archive/consensus-*-2026-12-01`.
- ✅ Docs honesty pass: AGENTS.md Product Verdict + subsystem maturity matrix (SHIPPED/PARTIAL/SCAFFOLD/ARCHIVED); README matched to reality.
- ✅ GUI lanes archived to `archive/gui-lanes-2026-12-01/` (BobUI/JUCE/BTK/BobGUI demos + probe scripts); Qt6 frozen on paper; CMake unwired; web dashboard is the primary UI.
- ✅ **Safety standard (release-qualification catch)**: `organize`/`rename`/`rename-batch`/`delete-duplicates` are preview by default; `--apply` acts; `--dry-run` always wins. Qualification run discovered `organize` silently moved files into the CWD — fixed and pinned by `MutatingCommandsPreviewByDefault`.
- ✅ `delete-duplicates` never hard-deletes: quarantines into `to-delete/` (no-replace moves, collision-safe, cross-volume verified); quarantine invisible to all scanners; `DeleteDuplicatesNeverHardDeletes` + `QuarantineFolderIsInvisibleToScans` prove it.
- ✅ Web bridge honesty: `--apply` passed on `dryRun:false` for organize/rename/rename-batch; convert `quality` param finally forwarded (was silently dropped).
- ✅ C API export (json/csv/html) test coverage — last untested C API family; `collect_files` now rejects missing roots at all 11 call sites (was returning plausible empty success).
- ✅ `vault_list` de-handrolled (shared `duplicate_c_string`, kills C4996); `.clangd` config ends the recurring include-resolution false error.
- ✅ Fixed broken if-chain in `react/app.js` (duplicate `delete-dupes` branch made Search unreachable) + template-literal pass; 105 legacy `### Version` CHANGELOG headings disambiguated (MD024).
- ✅ Junk purge: ~15k-file `temp_btk_probe` + stray root files preserved in `scripts/archive/junk-2026-12-01/`; restored accidentally deleted LICENSE.txt (root + archive copy).
- ✅ Validation: **165/165 ctest + 41/41 wiring**, 0 warnings /W4 MSVC. Commits: `d06b4fea2`, `86e6455ac`, `759baa969`.

**Known issues / next steps:**

1. pi-lens `no-confused-move-forward` flags 10 `std::move` sites in `fo_cli.cpp` — false positives (rule's `confused_move_forward` post-filter is unimplemented in the pi-lens runner; file has zero forwarding references). Not "fixed" by degrading moves to copies.
2. Deferred per consensus: C export surface beyond current three, local-LLM Oracle deepening.
3. Submodule pointer churn stays uncommitted (consensus convention).
4. `build-msvc/compile_commands.json` is generated; the root copy is a symlink-ish convenience for clangd.

---

### Update: 2026-11-27 (Session 46)

**Author:** Claude

**Scope:** v6.5.138-139 Dashboard Comprehensive Feature Coverage + UI Redesign

**Delivered:**

- ✅ Exposed all missing CLI options in dashboard: min/max size, exclude globs, threads, keep strategy, perceptual hash algorithm, ADS cache, invert search, HTML thumbnails.
- ✅ Extended server bridges: `/api/hash` useAdsCache, `/api/delete-duplicates` keep strategy, `/api/similar` phashAlgo, `/api/export` thumbnails.
- ✅ Redesigned dashboard from 5 to 7 value-ordered groups (A·Files, B·Duplicates, C·Organize, D·Verify, E·Media & AI, F·Protect, G·Automate) with quick-start action bar.
- ✅ Fixed `/api/providers` Promise.all concurrency guard hit ("Server busy" on linters) by switching to sequential CLI queries.
- ✅ Fixed all lint blockers (unused req/paths params) in server.js.
- ✅ All 22/22 API endpoints verified passing, 13/13 CLI commands passing, 144/144 CTest + 40/40 wiring tests passing.
- ✅ Installed pystray+Pillow for system tray (was falling back to tkinter).
- ✅ Archived unused `package.sh` to `scripts/archive/`.

**Known issues / next steps:**

1. Tray log shows EADDRINUSE when server already running externally — benign (health check catches it at runtime) but could be quieter.
2. Roadmap's parked Omni-tool aspirations still need cleanup pass.
3. `linters` provider was the only one affected by the concurrency bug — other provider queries happened to complete before hitting the limit.
4. Consider adding `--use-ads-cache` checkbox to Duplicates card too (currently only on Hash).

---

### Update: 2026-04-08 (Session 45)

**Author:** Claude

**Scope:** v6.0.73 C API Organize + Count + SearchEngine Integration

**Delivered:**

- ✅ Added `fo_bobfilez_organize_dry_run_json/summary_text()` to the C API for safe organization previews.
- ✅ Added `fo_bobfilez_count_json/summary_text()` to the C API for combined file/duplicate counting with wasted-space calculation.
- ✅ Integrated `SearchEngine` into `Engine` class via `engine.search_engine()` accessor.
- ✅ Moved Engine and SearchEngine constructors/destructors out-of-line for MSVC 2019 compatibility.
- ✅ Added `tests/test_search_engine.cpp` with 15 comprehensive SearchEngine tests.
- ✅ Added 5 new C API tests for organize and count operations.
- ✅ Updated C API smoke test to exercise organize and count.
- ✅ Test count: 74 → **95 all passing**.
- ✅ Added `docs/ai/implementation/C_API_ORGANIZE_COUNT_SEARCH_2026_04_08.md`.
- ✅ Bumped to v6.0.73.

**Next Steps:**

1. Wire SearchEngine into CLI `search` command for proper `SearchOptions`-driven search.
2. Add C API for export (JSON/CSV/HTML).
3. Expand linter rules (BrokenSymlink, LargeLogFiles, DuplicateNames).
4. Wire organize dry-run and count into BobGUI panel.

---

### Update: 2026-04-04 (Session 44)

**Author:** GPT

**Scope:** v6.0.29 BTK Native Provider Probe Round 2

**Delivered:**

- ✅ Added `scripts/prepare_btk_buildtree_package.py` and `scripts/prepare_btk_buildtree_package.bat`.
- ✅ Updated `scripts/build_btk_gui.bat` to prepare a consumer-facing BTK build-tree package surface before probing bobfilez's BTK-backed GUI configure.
- ✅ Repaired the earlier import-prefix issue in the prepared BTK/CopperSpice export files so imported targets now point at `libs/btk/build-btk` instead of a broken relative prefix.
- ✅ Re-ran the BTK-backed GUI probe and confirmed the next blocker is now the absence of built BTK libraries such as `CsCore2.1.lib`, which directly traces back to BTK's own compile failure in `btkinputowner.*`.
- ✅ Added `docs/ai/implementation/BTK_PROVIDER_PROBE_ROUND2.md` documenting the improved prep step and the newly narrowed blocker.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Fix BTK's own `btkinputowner.*` MSVC build failure so BTK can produce `CsCore2.1.lib` / related binaries.
2. Re-probe bobfilez GUI / Omni against that finished BTK build surface.
3. Only after BTK is building successfully should deeper BTK-native GUI adoption work continue.

---

### Update: 2026-04-04 (Session 43)

**Author:** GPT

**Scope:** v6.0.28 BTK Native Provider Probe

**Delivered:**

- ✅ Registered `libs/btk` as a real tracked submodule in the superproject.
- ✅ Ran `scripts/build_btk_inplace.bat` and confirmed BTK configures successfully on this machine before failing during its own compile in `btkinputowner.*`.
- ✅ Fixed the initial BTK provider-hint ordering bug in `cmake/BTKFrameworkSetup.cmake` so bobfilez prefers the generated `libs/btk/build-btk` package config over the raw source-tree template.
- ✅ Ran `scripts/build_btk_gui.bat` and confirmed the next blocker is now BTK build/export readiness: generated `BTKConfig.cmake` references missing companion export files for downstream consumption.
- ✅ Added `docs/ai/implementation/BTK_PROVIDER_PROBE.md` documenting the BTK in-place build result and the downstream package-export failure.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Fix BTK's own `btkinputowner.*` MSVC build failure or produce a valid BTK install/export prefix.
2. Re-probe bobfilez GUI / Omni against that finished BTK package surface.
3. Continue historical BobUI-reference cleanup later, but keep the active build/debug path focused on BTK readiness first.

---

### Update: 2026-04-04 (Session 42)

**Author:** GPT

**Scope:** v6.0.27 BTK Native Framework Switch

**Delivered:**

- ✅ Replaced the active BobUI/Qt-fork provider wiring with a BTK-oriented integration path.
- ✅ Added `cmake/BTKFrameworkSetup.cmake` and switched root/native build discovery to `BTK_ROOT` / `FO_BTK_ROOT`.
- ✅ Renamed the native helper scripts to `scripts/build_btk_gui.bat` and `scripts/build_btk_inplace.bat`.
- ✅ Removed the BobUI-specific `OmniQmlRegistration` bootstrap dependency from `gui/omni/src/main.cpp` and removed BobUI `omnicore` source-tree inclusion from active GUI CMake files.
- ✅ Replaced active BobUI QML imports in `PhotoDevelopPanel.qml` and `PhotoLibraryPanel.qml` with local Qt Quick / Qt Quick Controls primitives.
- ✅ Added `docs/ai/implementation/BTK_PROVIDER_SWITCH.md` documenting the provider-model change and the architectural difference between BobUI and BTK.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Populate and validate a real `libs/btk` checkout with a longer clone/build window.
2. Re-probe `FO_BUILD_GUI=ON` / `FO_BUILD_OMNI=ON` against an actual BTK build/install prefix.
3. Continue removing remaining BobUI-specific references from active docs and integration notes where they still describe the current path rather than historical work.

---

### Update: 2026-04-04 (Session 41)

**Author:** GPT

**Scope:** v6.0.26 QtQuick.Controls Gamification Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` usage from `gui/panels/GamificationPanel.qml`.
- ✅ Replaced labels, the `ProgressBar`, the `GroupBox` achievements section, and the daily-quest button with plain `QtQuick` primitives plus local helper components (`PanelButton`, `SlimProgressBar`, `StatCard`).
- ✅ Replaced the stock `ToolTip` behavior on achievements with a small local hover-popup rectangle, preserving lightweight hover detail without retaining Controls.
- ✅ Re-measured the global controls footprint and confirmed the import count dropped from 35 QML files to 34.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_GAMIFICATION_REDUCTION.md` documenting why `GamificationPanel.qml` was a safe next escalation and how the local hover-popup replacement fits the migration strategy.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Continue with other self-contained, dashboard-style routed panels before richer control-dense surfaces.
2. Keep the controls-import count as the primary quantitative migration metric.
3. Continue favoring small local helper components over premature shared abstractions.

---

### Update: 2026-04-04 (Session 40)

**Author:** GPT

**Scope:** v6.0.25 QtQuick.Controls Forensic Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` usage from `gui/panels/ForensicPanel.qml`.
- ✅ Replaced labels, buttons, the `GroupBox` chain-of-custody section, and the stock `ScrollBar` attachment with plain `QtQuick` primitives plus local helper components (`PanelButton`, `StatCard`).
- ✅ Added local `integrityFillColor()` and `integrityTextColor()` helpers to keep the verification badge styling explicit and readable.
- ✅ Re-measured the global controls footprint and confirmed the import count dropped from 36 QML files to 35.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_FORENSIC_REDUCTION.md` documenting why `ForensicPanel.qml` was a strong next dashboard-style panel target.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Continue with other self-contained, dashboard-style routed panels before richer control-dense surfaces.
2. Keep the controls-import count as the primary quantitative migration metric.
3. Continue favoring small local helper components over premature shared abstractions.

---

### Update: 2026-04-04 (Session 39)

**Author:** GPT

**Scope:** v6.0.24 QtQuick.Controls Recovery Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` usage from `gui/panels/RecoveryPanel.qml`.
- ✅ Replaced labels, buttons, and the `GroupBox` integrity-exceptions section with plain `QtQuick` primitives plus local helper components (`PanelButton`, `StatCard`).
- ✅ Added a small local `corruptionColor()` helper to keep stat styling explicit and readable.
- ✅ Re-measured the global controls footprint and confirmed the import count dropped from 37 QML files to 36.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_RECOVERY_REDUCTION.md` documenting why `RecoveryPanel.qml` was a strong follow-up dashboard-style panel target.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Continue with other self-contained, dashboard-style routed panels before richer control-dense surfaces.
2. Keep the controls-import count as the primary quantitative migration metric.
3. Continue favoring small local helper components over premature shared abstractions.

---

### Update: 2026-04-04 (Session 38)

**Author:** GPT

**Scope:** v6.0.23 QtQuick.Controls Swarm Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` usage from `gui/panels/SwarmPanel.qml`.
- ✅ Replaced labels, buttons, the `GroupBox` detected-nodes section, and the `ProgressBar` throughput indicator with plain `QtQuick` primitives plus local helper components (`PanelButton`, `SlimProgressBar`).
- ✅ Added a small local `statusColor(status)` helper to keep status styling readable and explicit.
- ✅ Re-measured the global controls footprint and confirmed the import count dropped from 38 QML files to 37.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_SWARM_REDUCTION.md` documenting why `SwarmPanel.qml` was the correct next dashboard-style panel target.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Continue with other self-contained, dashboard-style routed panels before richer control-dense surfaces.
2. Keep the controls-import count as the primary quantitative migration metric.
3. Continue favoring small local helper components over premature shared abstractions.

---

### Update: 2026-04-04 (Session 37)

**Author:** GPT

**Scope:** v6.0.22 QtQuick.Controls Digital Rot Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` usage from `gui/panels/DigitalRotPanel.qml`.
- ✅ Replaced labels, buttons, and the `GroupBox` suggestions section with plain `QtQuick` primitives plus local helper components (`PanelButton`, `StatCard`).
- ✅ Simplified the local helper implementation by exposing a `clicked` signal from `PanelButton` instead of stacking extra mouse handlers in button instances.
- ✅ Re-measured the global controls footprint and confirmed the import count dropped from 39 QML files to 38.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_DIGITAL_ROT_REDUCTION.md` documenting why this was the correct first routed-panel target and why it marks a migration-phase shift.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Continue with the next simplest routed panels rather than the menu-heavy or form-heavy ones.
2. Keep the controls-import count as the primary quantitative migration metric.
3. Use small local helper components where they improve clarity without forcing premature cross-panel abstractions.

---

### Update: 2026-04-04 (Session 36)

**Author:** GPT

**Scope:** v6.0.21 QtQuick.Controls Dashboard Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` usage from `gui/omni/assets/Dashboard.qml`.
- ✅ Replaced labels, settings button, `GroupBox`, and `ProgressBar` usage with plain `QtQuick` primitives plus local inline helpers (`SlimProgressBar`, `QuickActionChip`).
- ✅ Re-measured the global controls footprint and confirmed the import count dropped from 40 QML files to 39.
- ✅ Confirmed the larger milestone that `gui/omni/assets/` now contains zero QML files importing `QtQuick.Controls`.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_DASHBOARD_REDUCTION.md` documenting the conversion strategy and shell-assets completion milestone.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Move the controls-reduction campaign into the simplest routed panel files.
2. Keep the controls-import count as the primary quantitative migration metric.
3. Continue avoiding the heaviest control-dense panels until lighter panel candidates are exhausted.

---

### Update: 2026-04-04 (Session 35)

**Author:** GPT

**Scope:** v6.0.20 QtQuick.Controls Main Host Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` usage from `gui/omni/assets/main.qml`.
- ✅ Converted the localized notification-center subsection from `Label` / trivial `Button` usage to `Text` plus a lightweight custom rectangle-button shell.
- ✅ Re-measured the global controls footprint and confirmed the import count dropped from 41 QML files to 40.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_MAIN_REDUCTION.md` documenting why `main.qml` was a safe localized target and what remains deferred.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Continue with localized shell/overlay surfaces before richer panel forms.
2. Keep the controls-import count as a quantitative migration metric.
3. Delay the heavy panel-control families until a clearer replacement strategy exists.

---

### Update: 2026-04-04 (Session 34)

**Author:** GPT

**Scope:** v6.0.19 QtQuick.Controls OmniPeek Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` usage from `gui/omni/assets/OmniPeekOverlay.qml`.
- ✅ Replaced labels, header/button shells, and the `ScrollView` + `TextArea` preview stack with lighter `QtQuick` primitives (`Text`, `Rectangle`, `MouseArea`, `HoverHandler`, `Flickable`, `TextEdit`).
- ✅ Re-measured the global controls footprint and confirmed the import count dropped from 42 QML files to 41.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_OMNIPEEK_REDUCTION.md` documenting the conversion, tradeoffs, and why this was still a safe incremental target.
- ✅ Re-ran headless validation so the versioned state remains current.

**Next Steps:**

1. Continue with other self-contained shell/overlay surfaces before richer panel forms.
2. Keep tracking the global controls-import count after each pass.
3. Delay heavy control families until enough low-risk reductions are complete.

---

### Update: 2026-04-04 (Session 33)

**Author:** GPT

**Scope:** v6.0.18 QtQuick.Controls Explorer Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` usage from `gui/omni/assets/ExplorerWindow.qml`.
- ✅ Replaced labels, toolbar buttons, command-bar action button, sidebar/file-list delegates, and stock scroll bar usage with lighter `QtQuick` primitives.
- ✅ Re-measured the global controls footprint and confirmed the import count dropped from 43 QML files to 42.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_EXPLORER_REDUCTION.md` documenting the conversion, tradeoffs, and why ExplorerWindow was the next safe escalation target.
- ✅ Re-ran headless build + full tests so the versioned state remains validated.

**Next Steps:**

1. Continue with shell-adjacent surfaces before richer control-heavy panels.
2. Keep measuring import-count reduction after each pass.
3. Avoid touching heavy control sets until the simple surface wins are mostly exhausted.

---

### Update: 2026-04-04 (Session 32)

**Author:** GPT

**Scope:** v6.0.17 QtQuick.Controls Second Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` imports from `DesktopIcons.qml`, `NexusPulse.qml`, and `WindowManager.qml`.
- ✅ Replaced the remaining trivial `Label` usage in the first two with `Text` and removed the dead Controls import from the third.
- ✅ Re-measured the global controls footprint and confirmed the import count dropped from 46 QML files to 43.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_SECOND_REDUCTION.md` documenting the file choices, rationale, and measurement update.
- ✅ Re-ran headless build + full tests so the versioned state remains validated.

**Next Steps:**

1. Continue with other shell-adjacent files that mostly use `Label` / trivial `Button` usage.
2. Keep deferring richer control categories until enough low-risk wins are accumulated.
3. Preserve quantitative import-count measurement after each pass.

---

### Update: 2026-04-04 (Session 31)

**Author:** GPT

**Scope:** v6.0.16 QtQuick.Controls Initial Reduction

**Delivered:**

- ✅ Removed `QtQuick.Controls` imports from `gui/omni/assets/Taskbar.qml` and `gui/omni/assets/StartMenu.qml`.
- ✅ Replaced stock convenience controls (`Label`, trivial `Button`, `ToolTip`) with simpler `Text` / `Rectangle` / `MouseArea` patterns.
- ✅ Measured the remaining controls footprint and confirmed the `QtQuick.Controls` import count dropped from 48 QML files to 46.
- ✅ Added `docs/ai/implementation/QTQUICK_CONTROLS_INITIAL_REDUCTION.md` documenting the selection criteria, exact changes, and deferred heavier control categories.
- ✅ Re-ran headless build + full tests so the versioned state remains validated.

**Next Steps:**

1. Continue with other shell-adjacent files that mostly use `Label` / trivial `Button` controls.
2. Defer richer control sets (`ComboBox`, `GroupBox`, `ProgressBar`, `CheckBox`, etc.) until the low-risk wins are exhausted.
3. Keep using BobUI registration wiring as the structural baseline for future UI work.

---

### Update: 2026-04-04 (Session 30)

**Author:** GPT

**Scope:** v6.0.15 BobUI Registration Alignment

**Delivered:**

- ✅ Corrected GUI integration paths from stale `OmniUI/core` references to the real `OmniUI/omnicore` layout in both GUI CMake files.
- ✅ Added recursive BobUI omnicore source inclusion plus current include paths (`omnicore/include`, `omnicore/src`, `deps/juce`, `deps/imgui`).
- ✅ Updated `gui/omni/src/main.cpp` to include `OmniQmlRegistration.h` and call `OmniUI::registerQmlTypes()` before registering bobfilez-local bridge types.
- ✅ Added `docs/ai/implementation/BOBUI_REGISTRATION_WIRING.md` documenting the stale-path bug, the structural correction, and the remaining Qt module/provider limitation.
- ✅ Re-ran headless validation to keep the versioned state aligned while full GUI buildability remains blocked upstream by missing `Qt6Qml` / `Qt6Quick` / `Qt6QuickControls2` support.

**Next Steps:**

1. Continue targeting stock `QtQuick.Controls` / `QtQuick.Layouts` surfaces next.
2. Reuse the corrected `omnicore` + registration baseline for all future BobUI probing.
3. Keep separating structural integration fixes from provider-surface limitations in documentation and planning.

---

### Update: 2026-04-04 (Session 29)

**Author:** GPT

**Scope:** v6.0.14 GraphicalEffects Full Removal

**Delivered:**

- ✅ Removed the last real `QtGraphicalEffects` / `Qt5Compat.GraphicalEffects` usages from:
  - `AcrylicBackground.qml`
  - `Dashboard.qml`
  - `ExplorerWindow.qml`
  - `OmniPeekOverlay.qml`
  - `Taskbar.qml`
  - `OmniVersePanel.qml`
- ✅ Replaced `DropShadow` / `FastBlur` styling with simpler border/tint/backplate fallbacks that preserve shell usability.
- ✅ Added `docs/ai/implementation/GRAPHICALEFFECTS_FULL_REMOVAL.md` documenting the implementation and tradeoffs.
- ✅ Re-ran headless build + full test suite to keep the versioned state validated.
- ✅ Confirmed there are no remaining GraphicalEffects imports or effect-item usages anywhere under `gui/`.

**Next Steps:**

1. Target stock `QtQuick.Controls` / `QtQuick.Layouts` usage or wire real BobUI type registration next.
2. Keep reducing dependency surface while preserving shell continuity.
3. Avoid trying to remove `QtQuick` itself until BobUI architecture changes.

---

### Update: 2026-04-04 (Session 28)

**Author:** GPT

**Scope:** v6.0.13 GraphicalEffects Import Cleanup

**Delivered:**

- ✅ Audited all QML imports of `QtGraphicalEffects` / `Qt5Compat.GraphicalEffects` and separated real effect users from dead imports.
- ✅ Removed stale effect imports from 27 QML files that did not actually instantiate effect items.
- ✅ Confirmed the remaining real effect users are now limited to a small, focused set of shell/chrome surfaces.
- ✅ Added `docs/ai/implementation/GRAPHICALEFFECTS_IMPORT_CLEANUP.md` documenting the audit, cleanup scope, and next-step target list.

**Next Steps:**

1. Replace or simplify the remaining six real effect users.
2. Keep pruning dead declarative-module surface before attempting broad rewrites.
3. Continue preserving behavior while shrinking dependency noise.

---

### Update: 2026-04-04 (Session 27)

**Author:** GPT

**Scope:** v6.0.12 QtCharts Removal

**Delivered:**

- ✅ Removed `import QtCharts 2.5` from `gui/panels/EnhancedFileOpsPanel.qml`.
- ✅ Confirmed the panel's real-time throughput graph was already canvas-rendered and did not actually rely on any QtCharts types.
- ✅ Added `docs/ai/implementation/QTCHARTS_REMOVAL.md` documenting why this was safe and how it fits the phased BobUI migration plan.
- ✅ Confirmed there are no remaining `QtCharts` references under `gui/`.

**Next Steps:**

1. Target `QtGraphicalEffects` / `Qt5Compat.GraphicalEffects` next.
2. Keep dependency cuts incremental and behavior-preserving.
3. Continue avoiding broad QML rewrites until the smaller module-surface cleanup is further along.

---

### Update: 2026-04-04 (Session 26)

**Author:** GPT

**Scope:** v6.0.11 Markdown WebEngine Removal

**Delivered:**

- ✅ Added `gui/omni/src/NativeMarkdownView.h/.cpp` as a native markdown preview surface backed by `QQuickPaintedItem`, `QTextDocument`, and the core `MarkdownRenderer`.
- ✅ Updated `gui/panels/MarkdownViewerPanel.qml` to remove `QtWebEngine` / `WebEngineView` and use `Omni.Native 1.0` `MarkdownView` instead.
- ✅ Updated `gui/omni/CMakeLists.txt` to remove `WebEngineQuick` from required Qt components and link libraries.
- ✅ Updated `gui/CMakeLists.txt`, `gui/omni/src/main.cpp`, and `core/include/fo/core/markdown_viewer_interface.hpp` to support the native preview path cleanly.
- ✅ Added `docs/ai/implementation/MARKDOWN_WEBENGINE_REMOVAL.md` documenting the implementation, tradeoffs, and validation.
- ✅ Re-ran the BobUI consumer probe and confirmed the remaining blocker is still `Qt6Qml`, not `WebEngineQuick`.

**Next Steps:**

1. Use the same strategy on `QtCharts` next.
2. After that, audit and replace `QtGraphicalEffects` / `Qt5Compat.GraphicalEffects`.
3. Keep the migration incremental and avoid broad QML deletion until more BobUI-native surfaces are real.

---

### Update: 2026-04-04 (Session 25)

**Author:** GPT

**Scope:** v6.0.10 BobUI Native Migration Cost Audit

**Delivered:**

- ✅ Added `docs/ai/implementation/BOBUI_NATIVE_MIGRATION_AUDIT.md` with a detailed breakdown of what it would cost to remove QML / Quick / WebEngine from bobfilez.
- ✅ Quantified the current native UI surface as 49 QML files, 9,844 QML lines, and 39 shell/panel routes.
- ✅ Confirmed that current BobUI widgets/layouts are Quick-based (`QQuickItem` / `QQuickPaintedItem`), so a BobUI-first migration does not currently remove the `QtQuick` dependency.
- ✅ Confirmed current bobfilez bootstrap is still only registering `FileModel` and `TreemapModel`, not the broader BobUI QML type surface.
- ✅ Produced a phased recommendation: remove `WebEngineQuick` first, then reduce other stock Qt module usage, then incrementally adopt BobUI widgets while keeping QML as a composition layer for now.

**Next Steps:**

1. Start with the smallest high-value cut: replace `MarkdownViewerPanel.qml` / `QtWebEngine`.
2. Audit `QtCharts` and `GraphicalEffects` replacements next.
3. Only pursue wholesale QML reduction after BobUI-native widget adoption is real and wired.

---

### Update: 2026-04-04 (Session 24)

**Author:** GPT

**Scope:** v6.0.9 In-Place BobUI Build Probe

**Delivered:**

- ✅ Added `scripts/build_bobui_inplace.bat` to configure/build BobUI itself under `libs/bobui/build-bobui`.
- ✅ Confirmed BobUI can configure in place and export `lib/cmake/Qt6/Qt6Config.cmake` when the MSVC minimum-version gate is explicitly overridden.
- ✅ Re-ran bobfilez against the BobUI build tree and confirmed the next blocker is missing `Qt6Qml` (and therefore no current path to `Qt6Quick`, `Qt6QuickControls2`, or `Qt6WebEngineQuick`).
- ✅ Updated `docs/ai/implementation/BOBUI_PROVIDER_SETUP.md` with the exact provider/build findings.

**Next Steps:**

1. Decide whether to expand BobUI's module surface or refactor bobfilez away from its current QML/Quick/WebEngine dependency set.
2. Keep using `scripts/build_bobui_inplace.bat` and `scripts/build_bobui_gui.bat` as the standard BobUI validation scripts.
3. Do not assume the remaining issue is just package discovery; the missing component set is now the primary blocker.

---

### Update: 2026-04-04 (Session 23)

**Author:** GPT

**Scope:** v6.0.8 BOBGUI Evaluation vs BobUI

**Delivered:**

- ✅ Added `libs/bobgui` as a new submodule pointing to `https://github.com/robertpelloni/bobgui`.
- ✅ Inspected `bobgui` and `bobui` side-by-side for architecture, build system, language model, and practical fit.
- ✅ Added `docs/ai/implementation/BOBGUI_VS_BOBUI.md` capturing the comparison and recommendation.
- ✅ Confirmed that for bobfilez specifically, **BobUI is the better library** because it aligns with the existing Qt/QML/Omni direction and avoids a frontend rewrite.

**Next Steps:**

1. Keep `bobgui` as a reference/alternative toolkit only.
2. Continue pursuing BobUI as the native shell/UI foundation.
3. Build/install BobUI so bobfilez can finally resolve `Qt6Config.cmake` from a BobUI-built prefix.

---

### Update: 2026-04-04 (Session 22)

**Author:** GPT

**Scope:** v6.0.7 BobUI Update, GUI Probe, and Java-Port Removal

**Delivered:**

- ✅ Updated `libs/bobui` from `01634f269f` to `581de545a4` on `origin/main`.
- ✅ Removed the obsolete `filez-java/` tree plus Java-only packaging artifacts (`scripts/package_java_msi.bat`, `wix/filez_java.wxs`).
- ✅ Added `scripts/build_bobui_gui.bat` as a repeatable BobUI-backed GUI/Omni configure/build probe.
- ✅ Confirmed the current GUI blocker precisely: BobUI source checkout is detected, but configure still fails until BobUI exports `Qt6Config.cmake` / `qt6-config.cmake` from a built/install prefix.
- ✅ Updated `README.md`, `DEPLOY.md`, `CHANGELOG.md`, `HANDOFF.md`, and `docs/ai/implementation/BOBUI_PROVIDER_SETUP.md` to reflect the new BobUI-first path and alternate-port cleanup.

**Next Steps:**

1. Build/install BobUI itself so its Qt6 package configs exist.
2. Point `BOBUI_ROOT` at that built/exported prefix and rerun `scripts/build_bobui_gui.bat`.
3. If needed, add a source-tree fallback integration later, but the cleanest path is still BobUI-as-built-provider.

---

### Update: 2026-04-04 (Session 21)

**Author:** GPT

**Scope:** v6.0.6 BobUI Provider Wiring & Go-Port Status Audit

**Delivered:**

- ✅ Added `cmake/BobUIQtSetup.cmake` so GUI / Omni builds prefer `libs/bobui` / `BOBUI_ROOT` as the Qt6 package provider.
- ✅ Updated the root `CMakeLists.txt` option wording from generic Qt to BobUI-oriented GUI / Omni naming.
- ✅ Updated `gui/CMakeLists.txt`, `gui/omni/CMakeLists.txt`, and `README.md` to clarify that BobUI is the preferred Qt fork for native UI builds.
- ✅ Added `docs/ai/implementation/BOBUI_PROVIDER_SETUP.md` documenting the correct BobUI-as-provider integration model.
- ✅ Audited the repo for a maintained Go implementation and confirmed there is no active bobfilez Go port in the current tree.
- ✅ Re-ran the headless path to ensure BobUI discovery changes did not break non-GUI builds.

**Next Steps:**

1. Build/install BobUI itself so its exported Qt6 package configs are available to bobfilez.
2. Re-run a full `FO_BUILD_GUI=ON` / `FO_BUILD_OMNI=ON` configure using `BOBUI_ROOT`.
3. If a Go port still exists, recover it from a separate repo/branch intentionally instead of assuming it remains in this tree.

---

### Update: 2026-04-04 (Session 20)

**Author:** GPT

**Scope:** v6.0.5 Headless Build Stabilization & Verification

**Delivered:**

- ✅ Added `scripts/build_headless.bat` to provide a repeatable Windows/MSVC/Ninja fallback build with `FO_BUILD_GUI=OFF` and `FO_BUILD_OMNI=OFF`.
- ✅ Updated `vcpkg.json` to move `ffmpeg` and `chromaprint` behind the optional `media-analysis` feature instead of forcing them into the default dependency graph.
- ✅ Fixed latent compile errors across the expanded core/CLI implementation surface and removed the final MSVC warning in `cli/fo_cli.cpp`.
- ✅ Added `docs/ai/implementation/HEADLESS_BUILD_STABILIZATION.md` documenting the dependency strategy, build script, compile fixes, and remaining Qt6 blocker.
- ✅ Verified successful build outputs for `fo_core`, `fo_cli`, `fo_tests`, and benchmarks under `build-msvc/`.
- ✅ Ran `build-msvc/tests/fo_tests.exe` successfully: **63 / 63 tests passed**.

**Next Steps:**

1. Re-run a full GUI/Omni build once Qt6 is available on the machine.
2. Decide whether the optional `media-analysis` feature should remain opt-in permanently or be reintroduced into a richer default/dev profile later.
3. Continue backend hardening for the still-scaffolded Omni subsystems now that headless verification is reliable again.

---

### Update: 2026-04-02 (Session 12)

**Author:** Antigravity

**Scope:** Advanced Media Analysis & OmniUI Documentation

**Delivered:**

- ✅ **Video Perceptual Hashing**: Added `fo::core::IVideoHasher` interface and `FFmpegVideoHasher` implementation. Extracts frames and computes dHash.
- ✅ **Audio Fingerprinting**: Added `fo::core::IAudioFingerprinter` interface and `ChromaprintAudioFingerprinter` using FFmpeg + Chromaprint.
- ✅ **CLI Commands**: Added `vhash` and `afingerprint` commands to `fo_cli` for testing media analysis.
- ✅ **Build System**: Updated `vcpkg.json` and `CMakeLists.txt` to pull in and link `ffmpeg` and `chromaprint`.
- ✅ **Version Bump**: Updated to `2.5.0` with corresponding `CHANGELOG.md` entries.
- ✅ **Documentation**: Updated `ROADMAP.md` and `TODO.md` to mark Advanced Media Analysis as complete.

**Next Steps:**

1. Hook up the new `vhash` and `afingerprint` engines into the `RuleEngine` or `duplicates` command to allow discovering duplicated videos/audio.
2. Complete functional implementation of the OmniUI Address Bar and Details View columns.
3. Vector-Semantic Search integration.

---

### Update: 2026-04-01 (Session 11)

**Author:** Antigravity

**Scope:** v2.4.2 (Antigravity - BobUI Integration)

**Delivered:**

- ✅ Integrated custom Qt fork **BobUI** at `libs/bobui` as the main UI library.
- ✅ Renamed web interface to `bobui_web`.
- ✅ Documentation overhaul: VISION, ROADMAP, AGENTS updated for new UI direction.
- ✅ Created MEMORY.md, DEPLOY.md, and TODO.md for better project tracking.
- ✅ Version bump to 2.4.2.

---

### Update: 2026-04-01 (Session 11)

**Author:** Antigravity

**Scope:** BobUI (Qt Fork) Integration & Infrastructure Overhaul

**Delivered:**

- ✅ **BobUI (Qt Fork)**: Integrated the custom Qt fork `bobui` at `libs/bobui` as the primary UI library.
- ✅ **Infrastructure**: Renamed existing Node.js GUI to `bobui_web` to support dual-UI capability (Native vs. Web).
- ✅ **Version Bump**: Updated to `2.4.2` with corresponding `CHANGELOG.md` entries.
- ✅ **Documentation**: Updated `VISION.md`, `ROADMAP.md`, and established `MEMORY.md`, `TODO.md`, and `DEPLOY.md`.
- ✅ **Submodules**: Synchronized 130+ submodules and updated the `SUBMODULES.md` dashboard.

**Next Steps:**

1. Integrate `libs/bobui` into the CMake build system.
2. Refactor `fo_gui` to leverage the BobUI custom framework features.
3. Implement Video Perceptual Hashing and Audio Fingerprinting.
4. Cloud provider pagination stress tests.

---

### Update: 2026-03-10 (Session 10)

**Author:** Antigravity

**Scope:** BobUI v2.4.0 & v2.4.1 (Web GUI for bobfilez)

**Delivered:**

- ✅ v2.4.0: `bobui/server.js` Express backend wrapping `fo_cli.exe` with REST API endpoints (`/api/duplicates`, `/api/scan`, etc.).
- ✅ v2.4.0: Initial BobUI HTML/JS frontend with dark glassmorphism design (dupeGuru style).
- ✅ v2.4.1: Premium UI upgrade - Dashboard home with animated hero and quick stats.
- ✅ v2.4.1: Smart Clean 4-step wizard with animated progress bars and auto-mark strategies.
- ✅ v2.4.1: Drag-and-drop folder support and file type emoji icons.

---

### Update: 2026-03-09 (Session 9)

**Author:** Antigravity

**Scope:** v2.3.5→v2.3.9 (Parallel Hashing, Timing, Verbose, Ignore Management, Count, Prune)

**Delivered:**

- ✅ v2.3.5: `--threads=<N>` parallel hashing for `hash` command with per-thread `IHasher` instances
- ✅ v2.3.6: `--time` elapsed display, universal `apply_filters` across all 8 scan-based commands
- ✅ v2.3.7: `--verbose` progress output, parallel strong hash for `duplicates --mode=safe`
- ✅ v2.3.8: `ignore add/remove/list` CLI, zero MSVC warnings (ctime_s/localtime_s)
- ✅ v2.3.9: `--count` flag for scan/duplicates, `--prune` documented in help

---

### Update: 2026-03-09 (Session 8)

**Author:** Antigravity

**Scope:** Verification Modes, No-Recursive Flag, Threads Scaffolding

**Status:**

- ✅ **`--mode=<fast|safe|paranoid>`**: Three-tier duplicate verification with strong hash and byte-by-byte comparison.
- ✅ **`--no-recursive`**: CLI-level depth filter using canonical path comparison. Works with all scanner backends.
- ✅ **`--threads=<N>`**: Argument parsed and validated, scaffolded for future parallel hashing.
- ✅ **Roadmap**: Updated `docs/ROADMAP.md` from stale v2.2.0 to current v2.3.2.
- ✅ **Version Bump**: Updated to `2.3.4` and documented in `CHANGELOG.md`.

**Next Steps:**

1. Wire `--threads` into parallel hashing implementation.
2. MSI/AppImage packaging.
3. Cloud provider pagination stress tests.

---

### Update: 2026-03-09 (Session 7)

**Author:** Antigravity

**Scope:** CLI Enhancements — Stats, Size Filters, Exclude Patterns

**Status:**

- ✅ **`stats` command**: File count, total size, extension breakdown (top 20), size bucket distribution, oldest/newest file tracking. Supports `--format=json`.
- ✅ **`--min-size`/`--max-size`**: Post-scan file size filters with K/M/G suffix parsing.
- ✅ **`--exclude=<glob>`**: Repeatable glob pattern exclusion filter for filenames.
- ✅ **Helper functions**: `parse_size_string()`, `glob_match()`, `format_human_size()` added to `fo_cli.cpp`.
- ✅ **Roadmap**: Updated `docs/ROADMAP.md` from v2.2.0 to v2.3.2.
- ✅ **Version Bump**: Updated to `2.3.2` and documented in `CHANGELOG.md`.

**Next Steps:**

1. Implement `--mode=<fast|safe|paranoid>` verification modes for duplicate detection.
2. Cloud provider pagination stress tests.
3. MSI/AppImage packaging.

---

### Update: 2026-03-09 (Session 6)

**Author:** Antigravity

**Scope:** Cloud Provider Integration Testing & AWS SDK Fixes

**Status:**

- ✅ **AzureBlobScanner**: Resolved `Azure::DateTime` → `std::chrono::file_clock` conversion via `PosixTimeConverter::DateTimeToPosixTime`.
- ✅ **Cloud Registration**: Replaced anonymous static registrars with explicit `register_scanner_*()` functions to fix MSVC linker stripping.
- ✅ **AWS SDK Lifecycle**: Added `Aws::InitAPI`/`Aws::ShutdownAPI` RAII in `fo_cli` main. Fixed `FO_HAVE_S3` CMake visibility (`PRIVATE` → `PUBLIC`).
- ✅ **S3 Path-Style**: Forced path-style addressing and mock credentials for custom endpoints.
- ✅ **Integration Tests**: `tests/mock_cloud_scanners.py` — all 3 scanners (GDrive, S3, Azure) pass with mocked HTTP server.
- ✅ **Version Bump**: Updated to `2.3.1` and documented in `CHANGELOG.md`.

**Next Steps:**

1. Add pagination stress tests for large (1000+) object sets.
2. MSI/AppImage packaging.
3. Consider Azure Blob Storage authentication via `DefaultAzureCredential`.

---

### Update: 2026-03-07 (Session 5)

**Author:** Antigravity (Claude)

**Scope:** Cloud Storage Providers (AWS S3, Google Drive)

**Status:**

- ✅ **S3Scanner**: Implemented AWS S3 file scanner using `aws-sdk-cpp`. Lists objects from S3 buckets with metadata extraction.
- ✅ **GDriveScanner**: Implemented Google Drive scanner using `cpr` HTTP client and the Drive REST API v3.
- ✅ **CLI Integration**: Added `--s3-bucket=` and `--gdrive-token=` flags. Environment variable injection for provider factories.
- ✅ **Core Refactor**: `FileInfo::uri` (string) replaces `std::filesystem::path` to support cloud URIs.
- ✅ **Dependencies**: Added `aws-sdk-cpp[s3]` and `cpr` to `vcpkg.json`.
- ✅ **Version Bump**: Updated to `2.3.0` and documented in `CHANGELOG.md`.
- ✅ **Tests**: All 63 tests passing.

**Next Steps:**

1. Add pagination for large S3 buckets and Drive file lists.
2. Consider Azure Blob Storage provider.
3. Add integration tests for cloud scanners (mocked endpoints).

---

### Update: 2026-03-07 (Session 4)

**Author:** Sisyphus (Gemini)

**Scope:** Linux Packaging and Fuzz Testing

**Status:**

- ✅ **Linux AppImage**: Created `scripts/package_appimage.sh` for portable deployment on Linux distributions using `appimagetool` and `linuxdeploy`.
- ✅ **macOS DMG**: Created `scripts/package_macos.sh` incorporating CMake compilation, App Bundle construction, and Ad-Hoc Code Signing.
- ✅ **Fuzz Testing**: Authored `scripts/build_fuzzer.sh` for Linux and validated existing rules engines using LibFuzzer locally via `build_fuzzer.bat` under WSL.
- ✅ **Version Bump**: Updated to `2.2.5` and documented in `CHANGELOG.md`.
- ✅ **Java Port Packaging**:
  - Compiled a functional cross-platform standalone executable jar using `./gradlew :cli:fatJar`.
  - Authored a WiX toolchain definition (`wix/filez_java.wxs`) resolving native JNI bindings alongside the flat-jar format.
  - Wrote a batch runner to automate this pipeline (`scripts/package_java_msi.bat`).

**Next Steps:**

1. **Verification**: Confirm the generated AppImage and DMG behave correctly on diverse Linux and macOS environments.
2. **Maintenance**: Evaluate the necessity for code signing certificates.
3. **Execution**: Verify that a host with the WiX Toolset can successfully compile the template to `.msi`.

---

### Update: 2026-02-07 (Session 3)

**Author:** Sisyphus (Gemini)

**Scope:** Submodule Fix and Version Bump

**Status:**

- ✅ **Submodule Fix**: Rolled back `ai-file-sorter` to `f29262a` to resolve cloning issues on proxied/mirrored environments (like Jules's).
- ✅ **Dashboard**: Regenerated `docs/SUBMODULES.md` with the updated submodule state.
- ✅ **Version Bump**: Updated to `2.2.4` and documented in `CHANGELOG.md`.

**Next Steps:**

1. **Verification**: Confirm with Jules if the clone now works.
2. **Maintenance**: Continue with packaging and distribution tasks.

---

### Update: 2026-02-07 (Session 2)

**Author:** Sisyphus (Gemini)

**Scope:** Java Port Feature Completion

**Status:**

- ✅ **Java Features**: Implemented near-full parity with C++ CLI.
  - `undo`, `history`: Operation tracking and rollback.
  - `metadata`: Using `metadata-extractor` (EXIF/IPTC/XMP).
  - `ocr`: Using `tess4j` (Tesseract wrapper).
  - `similar`: Perceptual hashing (dHash/aHash) with pure Java implementation.
  - `export`: JSON/CSV/HTML export.
  - `stats`: File statistics.
  - `rename`, `delete-duplicates`: Batch operations.
- ✅ **Infrastructure**: Added `libs/BLAKE3` submodule and native build script.

**Next Steps:**

1. **Native Build**: Run `filez-java/native/compile_native_win.bat` (requires MSVC).
2. **Packaging**: Build MSI and Java fat JARs.
3. **AI Classification**: Implement `classify` command in Java (deferred, requires ONNX).

**Handoff Note:**
The Java port is now feature-complete for all core file organization tasks (deduplication, metadata, OCR, perceptual hash, organization). Only AI object classification is missing compared to the C++ version.

---

### Update: 2026-01-12

**Author:** Sisyphus (Claude)

**Scope:** Java 21 port - complete migration of filez to Java with JNI support

**Status:**

- ✅ Created `filez-java/` - full Java 21 port with multi-module Gradle structure
- ✅ Core types as Java records: `FileInfo`, `Hashes`, `DuplicateGroup`, `ScanResult`, etc.
- ✅ Interfaces: `FileScanner`, `Hasher`, `MetadataProvider`, `OCRProvider`, `Classifier`
- ✅ Registry pattern for provider management (same as C++ version)
- ✅ Implementations: `NioFileScanner`, `JavaHasher` (SHA-256, MD5, XXH64)
- ✅ Database layer: `DatabaseManager`, `FileRepository`, `DuplicateRepository` (SQLite)
- ✅ CLI with picocli: `scan`, `hash`, `duplicates`, `metadata`, `organize` commands
- ✅ JNI stubs: `Blake3Jni`, `XxHash64Jni`, `NativeHasher` with auto-fallback
- ✅ 30 JUnit 5 tests (all passing): `NioFileScannerTest`, `JavaHasherTest`, `FileRepositoryTest`
- ✅ Run scripts: `filez.bat`, `filez.sh` with memory flags
- ✅ Committed and pushed: `1bfa2831`

**Project Structure:**

```
filez-java/
├── core/           # Types, interfaces, implementations, database
├── cli/            # picocli commands (FilezApp entry point)
├── native/         # JNI wrappers (com.filez.jni package)
├── build/          # Compiled classes
└── *.jar           # Dependencies (picocli, sqlite-jdbc, junit, slf4j)
```

**Next:**

1. Build native library (`filez_native.dll`/`.so`) with BLAKE3/XXHash64 JNI implementations
2. Add Gradle wrapper (`gradlew`) for proper build automation
3. Create fat JAR for single-file distribution
4. Add more tests for CLI commands and DuplicateRepository
5. Consider GraalVM native-image for startup performance

**Handoff Note:**
Java port is functional and tested. CLI works: `filez scan`, `filez duplicates`, etc. JNI stubs ready for native implementation. The C++ version remains the production codebase; Java port is for cross-platform distribution and JVM ecosystem integration.

---

### Update: 2026-01-09

**Author:** Sisyphus (Claude)

**Scope:** Documentation overhaul, VISION.md creation, codebase audit

**Status:**

- ✅ Created comprehensive `docs/VISION.md` (413 lines) documenting project goals, architecture, feature taxonomy, CLI reference, and success metrics
- ✅ Added structured AGENTS.md files for `cli/`, `core/`, `tests/` subdirectories
- ✅ Updated root AGENTS.md with improved structure and current status
- ✅ Deleted stale `feat/filesystem-lint` branch (already merged to main)
- ✅ Full codebase audit: no disabled tests, no FIXME/HACK comments, 2 minor TODOs (non-blocking)
- ✅ All 59 tests remain passing, 76 source files across core/cli/tests

**Code Health:**

- Minor: 6 files have include ordering (internal before std) - cosmetic only
- TODOs: `metadata_exiv2.cpp` (date parsing), `ocr_tesseract.cpp` (bounding boxes) - enhancement areas

**Next:**

1. MSI installer (WiX templates ready in `wix/`)
2. AppImage/DMG for Linux/macOS
3. Run benchmark suite on real datasets
4. Implement fuzz tests (`tests/fuzz/` scaffolding exists)
5. Tag and publish GitHub Release for v2.1.0

**Handoff Note:**
Project is feature-complete at v2.1.0. Documentation is now comprehensive with VISION.md capturing the full product vision. Ready for packaging and release phase.
