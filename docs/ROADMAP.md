# filez Roadmap

> **Honesty note (2026-12-01, v6.5.147):** This roadmap was rewritten after a
> three-model consensus review ("the engine is real, the empire is not — make
> the engine undeniable, make the docs honest"). The previous roadmap claimed
> v2.4.2 status, a completed Qt6 GUI, a "current" BTK direction, a complete
> Java port (removed from the tree), and a shipped Windows-shell replacement —
> none of which matched reality. The subsystem maturity matrix in
> [`AGENTS.md`](../AGENTS.md) is the authoritative SHIPPED / PARTIAL /
> SCAFFOLD / ARCHIVED classification; this roadmap plans forward from it.

---

## North Star

A portable, CLI-first C++20 file-organization and deduplication **engine** with
a plugin architecture, a trustworthy journal/undo safety model, and an honest
web dashboard. Not an OS shell replacement. Not a desktop-environment project.

## Current Status (v6.5.147)

### Real and verified (the "engine undeniable" surface)

- ✅ **Core engine** (`fo_core`): scanners, hashers, metadata, duplicates,
  search, organize/rename, journal + undo, audit ledger, quarantine deletes.
- ✅ **CLI** (`fo_cli`): full command surface with one safety contract —
  every mutating command (organize / rename / rename-batch /
  delete-duplicates) is **preview by default**; `--apply` acts; `--dry-run`
  always wins. Deletes quarantine into `to-delete/`; nothing hard-deletes.
- ✅ **Database**: SQLite with migrations, repositories, incremental scanning,
  crash-window reconciliation (intent-before-move journaling).
- ✅ **Providers** (feature-guarded): scanners (std, Win32, dirent, S3,
  GDrive, Azure), hashers (fast64, xxHash, SHA256, BLAKE3), metadata
  (TinyEXIF, Exiv2, MediaInfoLib), OCR (Tesseract), perceptual hashes
  (dHash/pHash/aHash/OpenCV), media analysis (FFmpeg vHash, Chromaprint).
- ✅ **Web dashboard** (`bobui_web`): the primary UI — Express bridge over
  the real CLI, dry-run-first bridges, typed error envelope, SSE scan
  streaming, wiring-test coverage (`node --test`).
- ✅ **C API** (`fo_c_api`): JSON/summary seams for scan, duplicates, count,
  hash, metadata, lint, history, ignore, search, organize dry-run, export
  (json/csv/html) — all with missing-root rejection and string-lifetime
  helpers; exercised by GTest + a real C consumer smoke test.
- ✅ **Validation**: 165/165 ctest + 41/41 wiring tests, 0 warnings `/W4`
  MSVC, fault-injection crash-window harness, fuzzed RuleEngine templates.

### Frozen or archived (stop planning against these)

- ❄️ **Qt6 / native GUI**: frozen on paper (runtime/toolchain mismatch was
  never resolved; ~10k lines of QML remain as demo assets). The BobUI,
  JUCE, BTK, and BobGUI demo lanes are archived under
  `archive/gui-lanes-2026-12-01/`. No new native-UI work without an owner
  decision.
- 📦 **Omni-shell / shell-replacement surfaces** (taskbar, start menu,
  desktop, Explorer clone): SCAFFOLD demos, not product targets. Parked by
  scope cut.
- 📦 **Java port**: removed from the tree (v6.0.7). Not maintained.
- 📦 **Go port / BobTK**: parked (Nov 2026 scope cut). Not maintained.
- 📦 **Ultimate++ toolkit migration**: parked. Core stays C++20
  `std::filesystem` + vcpkg.

---

## Phase A: Engine Hardening (Active)

**Goal**: Make the undeniable surface even more undeniable.

### Tasks

- [x] Run the benchmark suite on real labeled datasets (small/medium/
      large/duplicates/EXIF) — DONE 2026-12-08 (v6.5.170):
      `benchmarks/make_datasets.py` generates five seeded scenarios
      with `ground_truth.json` (`fo-bench-dataset/1` schema), and
      `fo_benchmarks` gained `BM_Dataset_*` families that skip cleanly
      when a scenario is absent. Harness exists and now has datasets
      and ground truth to run against.
- [ ] Profile hot paths (`perf`/VTune) and parallelize I/O-bound work.
- [x] Cloud provider pagination stress tests (1000+ object sets) — DONE
  2026-12-08 (v6.5.155): 1,250-object pagination exercised against all
  three providers (GDrive pages+continuation, S3 pages+continuation,
  Azure flat segments).
      existing mocked-HTTP integration framework.
- [x] Extend the fault-injection crash harness to the remaining journaled
  mutation families — DONE 2026-12-08 (v6.5.164): Move/Rename/Delete/
  Vault/Replace all have crash-window tests (Replace via
  replace.after-backup/after-write + ReplaceCrashWindowsKeepBackups).
  The journal's OperationType::Copy has no producer, so its crash gap
  is moot until Copy records exist. Original item text:
      commands (rename-batch windows).
- [ ] Deeper C API surface where real C consumers need it (per-command
      options parity; today the C seam covers the common shapes).

## Phase B: Trust & Safety (Active)

**Goal**: The safety model is the product's reputation.

### Tasks

- [x] Preview-by-default for every mutating command (v6.5.147).
- [x] Quarantine instead of hard-delete; trash invisible to scanners
      (v6.5.147).
- [x] Missing-root rejection across all C API call sites (v6.5.147).
- [x] Undo coverage review: verify every journaled mutation family has a
      matching tested undo path — DONE 2026-12-08 (v6.5.173): full
      matrix in `docs/ai/testing/UNDO_COVERAGE_2026-12-08.md`. All
      journaled families (organize/rename/rename-batch/copy) have
      tested undo paths; Delete is journal-only for audit and recovers
      via the tested quarantine-restore path; replace is backup-based
      with a tested `undo_replace`; vault journals no file moves.
- [x] Document the safety contract as a user-facing page in the dashboard. DONE v6.5.153 (`/safety.html` — every claim pinned to its test by name).

## Phase C: Release Engineering (Owner-dependent)

**Goal**: Repeatable artifacts from a clean checkout.

### Tasks

- [ ] MSI: WiX script exists and is parameterized on VERSION.md; producing
      an actual `.msi` needs WiX v3.11 on a build host (owner
      infrastructure).
- [ ] AppImage / DMG: scripts exist; need Linux/macOS hosts (owner
      infrastructure).
- [ ] Lean production checkout (owner decision) and `upstream/master`
      divergence resolution (73/62 commits, no merge base — do not merge
      blindly).

## Phase D: Deepening (Deliberately deferred)

Consensus called these lower-value than the work above; revisit only with
owner direction.

- [ ] Local-LLM Oracle deepening (Phase 1 RAG exists: search-based
      retrieval, scoring, citations).
- [ ] Vector-semantic search beyond the current CLIP/BPE lane.
- [ ] Web dashboard polish and additional REST endpoints.

---

## How to use this roadmap

1. `AGENTS.md` subsystem maturity matrix decides **what is real**.
2. This file decides **what is next**.
3. If a task here contradicts the maturity matrix, the matrix wins — update
   this file, not the other way around.
