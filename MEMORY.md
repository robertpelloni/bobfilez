# Memory: Observations & Design Preferences

## Decision (2026-12-01, v6.5.146) — Omni GUI Direction

**Decision: Web dashboard is the primary UI. Native GUI is secondary/experimental.**

- The `bobui_web` unified dashboard (32 cards, 7 groups, 44 endpoints) is the most complete, tested (40/40 wiring), and maintained UI surface.
- Native lanes (Qt, BobUI, JUCE, BTK, BobGUI) are **archived** to `archive/gui-lanes-2026-12-01/` (v6.5.147); Qt6 is frozen pending an owner decision.
- OmniShell QML (`gui/omni/`) is parked aspiration per the roadmap scope cut.
- **Rationale**: The web dashboard already covers 100% of CLI functionality with better UX (presets, drag-and-drop, visual grids, undo timeline, SSE). Building native GUIs would duplicate effort for less coverage.
- **Revisit when**: Qt6/BobUI runtime is available and there is a concrete user need for offline native UI.

## Observations (2026-11-27, v6.5.141)

- **Dashboard CLI flag parity is complete**: all 65 CLI flags are now covered — either exposed as form fields/checkboxes in the unified dashboard, covered by a provider directory card, or intentionally CLI-only (azure config, watch daemon params). The gap audit found 3 truly missing flags (follow-symlinks, quality, hash-limit-mb) which were added to both server bridges and UI.
- **Provider queries must be sequential**: `Promise.all` over CLI `--list-*` calls hit the concurrency guard ("Server busy") for the slowest provider. Sequential iteration eliminates the race entirely. This was the only instance of the bug but the pattern is fragile — any future multi-CLI fan-out must go through the serialiser.
- **TESSDATA_PREFIX must be in server.js, not just tray.py**: OCR silently fails when the server is launched from dev_all or manually. The server now detects and sets it from `build-lean-deps` at startup.
- **The 7-group dashboard layout (A·Files through G·Automate)** replaced the older 5-group layout to give duplicates, organize, and protect their own visible groups. The quick-start action bar at top provides one-click jumps to the four most common workflows.
- **pystray install requires `python3 -m pip`**: the `pip` on PATH is Python 3.15 while `python3` is 3.13 — the tray runs under python3 and needs pystray in its own site-packages.

## Observations (2026-11-24, v6.5.69) — the roast-fix train (v6.5.53–v6.5.69)

- **Exit codes are a contract**: every CLI command now either succeeds honestly or exits nonzero with a named error. The recurring defect class was "stderr complaint + exit 0" (classify/OCR without their models, convert failures, blank hashes, ignored `--keep` values). Dashboard `runCli` used to forgive exactly this by resolving on any stdout; it now rejects on any nonzero exit, so bridges surface HTTP 500 with the CLI's own text.
- **Empty string means failure** in the hasher family (`fast64`, `dhash` return `""`), and empty result sets mean failure in AI providers — callers must check `unavailable_reason()` (classifier/OCR) or count empty hashes instead of printing blanks. `bogus --hasher` values segfaulted before `Engine::hasher()` learned to throw like the scanner accessor.
- **Argument grammar**: handlers indexing raw `argv` took `--db=...` as positional values (`flow run` "executed" on the flag). Positional indexing now uses `pargs` (command + non-flag tokens); flag scans run over all args (flags before the query worked only after v6.5.68). `search` is exempt from the generic missing-path guard — its first positional is a query, and it validates its own roots.
- **Ignore patterns are globs, never regex**: `is_ignored` now glob-matches filename + full path (`{a,b,c}` alternation, case-insensitive); the same wildcard semantics are what every UI teaches. Whole-token algorithm identity matters the same way: the similarity index stores only `dhash`, so non-dhash queries are refused rather than compared into nonsense.
- **Undo is per command, not per file**: Migration 8 `batch_id` groups one invocation's journal records; `undo_last_batch()` (id-ordered, stale-batch fall-through) backs CLI + C API undo. New struct fields go LAST (`OperationRecord::batch_id`) — a mid-struct field broke aggregate initializers in v6.5.43.
- **Engines must not start the world**: `Engine`'s constructor built OmniClerk/Oracle/AutoDev/Sync/Swarm eagerly (banners + swarm peer on every scan). Coordination services are lazy behind accessors with identical cross-wiring on first use.
- **Never trust tool output about repos**: `generate_dashboard.py` stamped uninitialized submodules with superproject HEAD (git walks up). Any per-submodule query must first prove the path carries its own `.git`. Likewise 161/173 gitlinks sit drifted from recorded pins and ~15k gitignored files are tracked via Protocol sweeps — owner hygiene decisions, reported not fought.

## Observations (2026-11-24, v6.5.45)

- **Provider matrix is complete in the lean lane**: scanners gdrive/std/win32/dirent/s3/azure, hashers fast64/sha256/xxhash/blake3/dhash, tinyexif, tesseract OCR, onnx classifier, dhash/phash/ahash/opencv perceptual, ffmpeg video, chromaprint audio — all live via `/api/providers`. Provider registration must be explicit `register_*()` calls; TU-local static registrars get linker-dropped (bit us three times: perceptual, vault, classifiers).
- **Destructive ops are now failure-honest**: organize/delete-duplicates/rename/rename-batch report only successes, count failures, exit nonzero on failure, refuse existing destinations (MSVC rename replaces!), skip the live DB files, and scope delete-duplicates to the given folder. Undo skips irreversible/stale records instead of blocking forever.
- **Native lanes that actually work**: Qt MinGW (`build-qt-mingw`) and JUCE VS18 (`build-juce-demo`) demos build + launch; BobUI/BTK lanes remain blocked on their framework provider surfaces; BobGUI's own `meson.build` is corrupt in its repo. The web dashboard is the primary UI.
- **Runtime DLL discipline**: executables that link `fo_core` need the exact loader set beside them (`tests/copy_runtime_deps.cmake`); glob-copying prefix bins shadows good DLLs with debug variants.
- **Docs sell the scope cut**: README/ARCHITECTURE/ROADMAP all carry it — bobfilez is a file organizer; OmniShell material is parked aspiration. `docs/SUBMODULE_INVENTORY.md`: 12 of 173 `libs/` trees are build-referenced.

## Observations (2026-11-16, v6.5.7)

- **Newest binary is not automatically the best binary**: the dashboard picks the newest `fo_cli.exe`, so a fresh cloud-only manifest build can shadow the provider-complete lean build. `build_headless.bat` now supplements the manifest with `build-lean-deps` and sidecars its DLLs; verify `--modules`, not timestamps alone.
- **Provider completeness is a configure-time matrix**: cloud scanners come from the vcpkg manifest, while OCR/OpenCV/ONNX can come from the lean prefix in the same binary. Video/audio hash providers remain behind the opt-in `media-analysis` feature and must be badged until enabled.
- **No fake empty results**: `/api/audit` once returned `{history: []}` for an unimplemented ledger query. That is worse than a 501; unavailable backend queries must say so and point to the closest real surface (`/api/history`).
- **`main` and `upstream/master` are unrelated histories**: fetch showed 73/62 divergent commits and `git merge-base` fails. Treat upstream synchronization as an explicit import/replacement decision, not a routine merge.

## Observations (2026-11-14, v6.5.1)

- **One-page dashboard is the web truth**: `bobui_web/public/unified.html` (groups A–E by value, ⓘ tooltips, shared activity log) supersedes fragmented tab/page UIs; classic (`/`) and React (`/react/`) remain linked legacy lanes only.
- **Tray = server lifecycle**: `bobui_web/tray.py` (pystray, tkinter fallback) owns Open/Status/Restart/Logs/Quit; Quit posts `/api/quit`. Health route is `/api/health` (the bare `/health` polling bug shipped until v6.5.1).
- **CLI grammar is the bridge contract**: `clerk` accepts only `start|status` (start blocks forever — never launch from HTTP), `oracle` takes a bare query and prints plain text. Bridges must map to that grammar or answer honest 501 (vault, watch/status).
- **Binary/source drift is real**: checked-out `build-msvc` CLI reports v6.3.0 while source is v6.5.1 — always compare `fo_cli --help`/banner against `VERSION.md` before declaring a card broken.
- **Full `git status` is expensive** (160+ submodules): prefer `scripts/repo_status.py` / `--untracked-files=no` and path-scoped status.

## Observations (2026-04-01)

- **Transition to BTK Native Framework** *(superseded 2026-12-01: BTK probe rounds 1–5 failed on framework-generation mismatch; the whole native-GUI lane is now archived — see the v6.5.147 decision above)*: The native GUI direction was being retargeted to `libs/btk` / `BTK_ROOT` rather than the older BobUI/Qt-fork path.
- **Node.js Web Dashboard**: The existing Node.js-based GUI remains `bobui_web`. It is still a valuable asset for cross-platform, remote management of the deduplication engine.
- **Submodule Scale**: The project has reached a massive scale (130+ submodules). Managing these with a dashboard (`SUBMODULES.md`) is essential for the health of the project.
- **Plugin Architecture Success**: The engine remains robust and modular despite the constant addition of new providers and UI layers.

## Session observations (2026-12-07)

- **Tests land unwired across history lines**: `tests/CMakeLists.txt` lists
  test files explicitly, so cross-line merges that add test files as "pure
  additions" silently leave them unbuilt (2026-12-06 port: 34 of 46 test
  files unwired). This repo has lost tests in merge conflicts repeatedly
  (see the restored-2026-11-17/27 comments in tests/CMakeLists.txt). After
  ANY cross-line merge: diff test-file count on disk vs the CMakeLists
  source list before trusting the suite's coverage claims.
- **Detached checkouts regress uncommitted work invisibly**: a checkout of
  an older commit restores its file contents with that era's mtimes — work
  looks "reverted" though nothing errored. `git reflog` + `git checkout`
  recovers; never re-do vanished edits before checking it.
- **Build-host behavior under load**: vcpkg manifest probes are
  spawn-heavy (0.7–5s per package) and read as "stuck" at "Detecting
  compiler hash" — check child processes / CPU delta before killing.
  Long builds must be launched via PowerShell `Start-Process`
  (bash-spawned DETACHED_PROCESS children get reaped at call end).
  GNU `timeout` SIGTERM reads as exit 143 in child processes — a
  "vcvarsall returned 143" is often a timeout artifact, not VS breakage.

## Preferences

- **Local-First AI**: Always prefer local models (ONNX Runtime) over cloud APIs to ensure user privacy and offline operation.
- **Strong Verification by Default**: "Safe" mode (Size + xxHash + BLAKE3) is preferred for most user workflows to avoid any data loss.
- **CLI-First**: All engine functionality must be accessible via `fo_cli` before being exposed to any GUI.
- **Conventional Commits**: Maintain high-quality commit messages to ensure the `CHANGELOG.md` remains readable.
- **Single Source of Versioning**: `VERSION.md` is the only truth. All other files (Java build scripts, WiX installers) must read from it.
