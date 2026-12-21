# filez TODO List

## Current Open (2026-12-20) - the live list; everything below is history

- [x] **One-UI migration (Dec 18 FINAL ruling)** - DONE 2026-12-20 (v6.5.188, uncommitted pending gate): blanket Standard/Power switch removed from `bobui_web/public/unified.html` (CSS gate, toggle button, localStorage script); `docs/ai/design/UI_PARITY_SPEC.md` §2 rewritten to the one-UI contract. Still to prove live: wiring tests + Edge CDP route crawl + Muse.ai sweep (shell sandbox unavailable this session).
- [ ] **Environment limits this session (Session 77 update)** - default-sandbox `muse.powershell` fails init, but `require_escalated` works for git/file ops. DONE: stale `index.lock` (12 days old, no writer) removed, `merge --ff-only` landed → HEAD `81800fc25`, 8 dirty files intact; wiring `test/wiring.test.js` 49/49 re-green on merged tree; one-UI file checks stand. Still blocked: submodule sync (auto-review refused third-party fetches — owner approval needed), Edge `:9222` CDP (loopback denied headless), Muse.ai sweep (auth). DONE: build green, `ctest -j8` 607/607 + wiring 49/49, committed + pushed `ea1a6be8b` → `origin/main` (in sync). Still blocked (owner side): submodule sync (approval), Edge `:9222` CDP (headless denial), Muse.ai sweep (auth).
- [ ] **VISION.md stale vs Dec 1 verdict** - still names BTK premium/shell-replacement direction; verdict says web-first, native lanes archived, no shell replacement. Needs honesty rewrite (deferred, owner decision).
- [ ] **Live-verify one-UI ordering** - all groups now visible; confirm frequency/task-critical ordering and responsive/white-label integrity in a real browser pass.
- [x] **Gap extraction 2026-12-21 (file-tools pass, shell blocked)** - server.js ~51 `/api/*` routes; unified.html groups A–G + Log present, no `[data-tier]` CSS hide (annotation only per spec §2). Closed by doc edit this pass: (1) UI_PARITY_SPEC §3 rewritten as closed v6.5.181–186 regression pins; (2) VISION.md group order aligned to unified.html A–G. Remaining: (3) live proof for ordering/responsive/white-label (browser pass blocked) — see one-UI ordering item above.
- [x] **Spec §4–§5 one-UI alignment 2026-12-21** - §§4–5 rewritten to the Dec 18 contract (no parity/power views, no behind-the-switch experiments; group chain A–G named to match unified.html).
- [x] **Spec §1 + §1.8 one-UI alignment 2026-12-21** - intro rules 3–5, §1 Tier legend, and §1.8 heading/sentence rewritten (annotation-only tiers, visible lower sections, Groups E–G). Only remaining switch mentions are the §2 historical note and the §5 prohibition — both intentional.
- [x] **Shell-free verification 2026-12-21 (no commit)** - `http://localhost:3131/unified.html` refused (server not running; shell down so it could not be started). File-based proof instead: groups A–G + Activity Log present in `unified.html` (g-a…g-g, sec-e/f/g), zero `tier-toggle`/`toggleTier`/`mode-power`/CSS-hide matches (annotation-only `data-tier` per spec §2), `server.js` carries the full `/api/*` bridge surface. Live browser proof (ordering/responsive/white-label + wiring/ctest/CDP/Muse.ai) still blocked on shell sandbox fix.

## Current Open (2026-12-09) - previous live list; everything below is history

- [ ] **Unblock the cross-agent/multi-model audit legs** - Muse.ai
  (login wall), Gemini (signed out), ChatGPT (Cloudflare challenge)
  all blocked at auth in the Edge :9222 tabs. Owner sign-in needed;
  dispatch prompts ready (see `docs/ai/testing/E2E_AUDIT_2026-12-08.md`).
- [x] **NexusImpl teardown lost-wakeup + parallel-gate flakiness** -
  CLOSED 2026-12-09 (v6.5.177): the destructor cleared running_ and
  notified without holding queue_mutex_ (classic lost wakeup — join
  hung; saw 120s ctest timeouts and PASSED-but-never-exited stress
  runs). Fixed per the CV rule; plus a fixture-collision sweep (10
  fixed-dir fixtures → per-test unique temp dirs) and bounded
  polling in the two watcher tests. 5 consecutive ctest -j8 gates
  at 591/591. The parallel gate is the default.
- [x] **Parallel-test interference caveat** - CLOSED 2026-12-09
  (v6.5.176, hardened in v6.5.177): re-verified the full gate at
  `ctest -j4` and `-j8` — 590/590 both ways, then 591/591 × 5 after
  the v6.5.177 Nexus/fixture/watcher fixes. `-j1` is no longer
  required; the parallel gate is the fast default.
- [x] **False-negative CLI injection probe** - CLOSED 2026-12-09
  (v6.5.176): `ConvertRefusesExistingOutputAndQuoteInjection` sent
  its payload through `run_cli` (cmd.exe via `std::system`), so the
  harness shell executed `echo pwned > pwned.txt` itself and the
  marker assertion checked the wrong directory — the test could not
  catch a quoting regression. Probe now travels shell-free
  (`run_cli_wide`/CreateProcessW, the Node bridge's exact delivery),
  pins the refusal message, and checks the marker in both the child
  and process CWDs. CLI itself verified safe: quote-bearing
  `--output` refused (exit 2) before any shell command is built.
- [x] **Watch: transient `/api/history` 500 under parallel bridge
  load** - CLOSED 2026-12-08 (v6.5.168): root cause was concurrent
  `fo_cli` instances racing on `fo.db`. All bridge CLI calls
  (including the SSE scan stream) now pass a FIFO gate in
  `bobui_web/server.js`; 16-way parallel hammer shows 11× 200 +
  5× 429 (by-design overload cap), 0× 500.
- [x] **React dashboard option parity + E2E audit** - DONE
- [x] **UI parity program (2026-12-09)** - DONE. UI_PARITY_SPEC.md driven:
  Standard/Power tier switch (best-of-all-worlds behind uncluttered default);
  dupeGuru tables + match-%/color-group results; Everything filter chips +
  keyboard-first chrome (/, Ctrl+K, Esc); WinDirStat treemap + extension
  legend; CCleaner scan/review/clean wizard. All spec §3 parity gaps closed;
  whitelabel default inherits competitor layout in Standard tier.
  2026-12-08 (v6.5.167): Export-path P1 fix, Similar tab,
  ADS-cache/keep/thumbnails wiring; 5/5 routes + 17/17 tabs +
  27/27 API contract-clean; sweep tool contract drift fixed.

- [x] **Wire the 34 recovered test files** - DONE 2026-12-08
  (v6.5.151): all 34 wired — 33 into `fo_tests`, and
  test_autonomous_dev_protocol.cpp as standalone
  `fo_autonomous_dev_protocol_test` (its "int main" is a string
  literal in test data, so it links gtest_main). Compiler triage
  PASSED clean: every file compiles against current main APIs.
  Runtime triage fixed 2 real core deadlocks (AutoDev
  stop_autodev_loop join-under-lock; ~EnhancedCopyEngine same
  class) and 2 stale-test drifts (regex-era ignore patterns;
  DistributedSync test broadcasting before its peer existed).
  Suite 95 → 566 GTest cases.
  (2026-12-09: the `-j4` parallel-interference caveat below is
  closed — 590/590 at `-j4` and `-j8`, see the live list.)
- [x] **vcpkg tree repair + fresh build validation** - DONE
  2026-12-08 (verified across v6.5.156-157 cycle): `aws-cpp-sdk-*`
  complete again (libs + DLLs); `build-lean-deps` staged store
  restored — leptonica/abseil/tesseract/onnxruntime present,
  `opencv_world4100.dll` + the four FFmpeg DLLs restored from applocal
  copies (release variants only — debug `*d.dll` variants are the
  0xc0000005 shadow hazard and stay out of the store). `flatc.exe`
  confirmed tool-only (no build reference). Full build + 572/572
  tests pass repeatedly. Deploy-miss class fixed at the source:
  `copy_runtime_deps.cmake` now warns with target name + consequence.
  NOTE: vcpkg is not stuck at "Detecting compiler hash" - it probes
  per-package at 0.7-5s under load. Do not wrap vcpkg in coreutils
  `timeout` (SIGTERM reads as vcvarsall "exit 143").
  2026-12-08: same class of damage found in `build-lean-deps` —
  leptonica/abseil/tesseract/onnxruntime/opencv_world DLLs deleted
  from the staged store (configure hard-fails on the CMake export
  files). Restored from the applocal copies in `build-msvc/cli` and
  `build-msvc/tests`; `flatc.exe` still missing (tool only).
- [x] **`fo undo --restore` (Phase B quarantine reversibility)** -
  DONE 2026-12-08 (v6.5.152): delete batches are reversible now —
  `undo --restore` moves quarantined files from `to-delete/` back to
  their original paths (identity-verified, no-replace, recreated
  sources skipped by name). Plain-`undo` refusal contract unchanged;
  `--dismiss` remains the acknowledge path. Wired through `/api/undo`
  and the unified dashboard and React History tab (no new state hooks
  in react/app.js). Roadmap Phase B "undo coverage review": every
  journaled mutation family now has a tested reversal path except
  hard Copy-delete semantics (by design) and find-replace (has its
  own `undo_replace`).
- [x] **Stash@{1} apply decision** - RESOLVED 2026-12-08 (v6.5.152
  cycle): stash@{1} ("auto-stash") is a broken merge artifact — its
  .gitignore delta contains unresolved `<<<<<<< HEAD` conflict
  markers. The only salvageable content (test-build-tree ignore
  rules) is already on main (`.gitignore` lines 364-366). Full patch
  exported to `scripts/archive/stash1-auto-20261208.patch` for
  reference; the stash itself left in place (safe to drop whenever
  the owner wants). stash@{0} deletion-marker / stash@{2} dep-only /
  stash@{3} pointer-churn triage stands as recorded 2026-12-07.
- [ ] **Muse.ai consensus dispatch (2026-12-07)** - the bobfilez
  multi-model consensus request could not be delivered: one send
  hit `muse.ai/api/falco` 503 and rolled back from its optimistic
  render; the thread composer later had a collapsed action row
  (panel open). The 2k-char request was staged in the composer, but
  the user's tab reload cleared the client-side text. Full request text:
  scripts/archive/qa-audit-2026-12-07/muse_consensus_request.txt.
- [x] **bobui_web favicon 404** - only defect found in the CDP route
  sweep of /, /unified.html, /react/; fixed with a generated
  `public/favicon.ico` (200 confirmed).
- [x] **Silent-regression recovery (2026-12-07)** - a Dec-6 detached
  checkout of `58ee92068` left HEAD detached and silently reverted
  uncommitted work (mtimes backdated); full recovery via reflog +
  `git checkout main` + `git pull --ff-only`. Lesson: check
  `git reflog` before re-doing vanished edits.

## Current Open (2026-11-24) - previous live list; items still open below

- [ ] **Owner: lean production checkout authorization** - ChatGPT/Gemini
  recommend authorizing prep of a lean checkout (12 build-referenced +
  5 framework `libs/` trees per `docs/SUBMODULE_INVENTORY.md`); no
  pruning or deletion without that call.
- [ ] **Owner: `upstream/master` decision** - unrelated histories
  (73/62, no merge base): keep separate / import selected / replace.
- [ ] **Owner/upstream: BobGUI build** - `libs/bobgui/meson.build` has
  a duplicate unclosed `project()` in the bobgui repo itself; fix
  there, then retry `scripts/build_bobgui_gui.bat` (GTK wrap chain next).
- [x] **Reviewer roast program closed** - rounds through 12+
  triaged and fixed (see CHANGELOG v6.5.53-v6.5.136 and
  `docs/RELEASE_QUALIFICATION.md`): created-dir journaling,
  identity ladder (size/file-id/mtime/content hash), typed
  bridge envelope, schema v2, per-step crash-injection
  harness (fault checkpoints, v6.5.94), worker-thread
  containment (v6.5.127), dashboard apply modes
  (v6.5.128-132), heartbeat locale fix (v6.5.135), flow
  JSON escaping (v6.5.136). ChatGPT + Gemini verdict:
  FREEZE STANDS; Claude's conditional closure discharged
  (thread `06cd7d42`). Development continues only on
  reproduced defects or owner direction.
- [x] Fuzz campaigns: lane fixed (v6.5.42); 14.5M-run RuleEngine
  campaign clean. Longer/multi-target campaigns remain open-ended.
- [x] Packaging: MSI parameterized on VERSION.md (v6.5.44); producing
  an actual .msi still needs WiX v3.11 installed.
- [x] **Legacy `/api/delete`** - raw unlink endpoint used only by the
  legacy React UI (no journal/audit). RETIRED v6.5.47: removed from
  `server.js`; deletion only via dry-run-first
  `/api/delete-duplicates`, pinned by `wiring.test.js`.

## Immediate (Short Term)

- [x] **Autonomous Sync**: Implement real-time file synchronization across nodes.
- [x] **Distributed Coordination**: Integrate version tracking into the core Engine.
- [x] **Robust Error Handling**: retry mechanism implemented for file operations.
- [ ] **BobTK Go Port**: PARKED (Nov 2026 scope cut — no Go port is
  maintained in-tree; see ROADMAP scope-cut banner).
- [x] **OmniUI Transition**: Transition the native GUI (`fo_gui`) to the **OmniUI** framework (Qt + JUCE + WASM).
- [x] **Windows 11 Explorer Clone**: Implement a high-fidelity Windows 11 Explorer UI in QML/TypeScript.
- [x] **`FileModel` Integration**: Bridge `fo_core` deduplication engine into the new Explorer UI.
- [x] **Mica/Acrylic Effect**: Implement authentic Windows 11 translucency and background blur in BobUI.
- [x] **Context Menus**: Implement pixel-perfect right-click menus for file operations.
- [x] **Taskbar Scaffolding**: Begin implementing the `bob_shell` taskbar with app pinning.
- [x] **Start Menu**: Design and implement the AI-powered Start Menu.
- [x] **Desktop Environment**: Implement Desktop Icons and a System Dashboard.
- [x] **Nexus Integration**: Implement the C++ master clock unification across all modules.
- [ ] **Ultimate++ Refactoring**: PARKED (scope cut; core stays
  C++20 std/vcpkg, no toolkit migration planned).
- [x] **BobUI Web**: Update web UI to reflect the native functionality. — Done: single-page unified dashboard (A–E by value, ⓘ tooltips, activity log) + tray with Quit; wiring bugs fixed in v6.5.1 (history-undo-on-load, dead tray routes, clerk/oracle grammar, swallowed HTTP errors) with `node --test` coverage.
- [x] **rebuild-cli**: rebuilt `fo_cli` from current source — DONE 2026-11-14: MinGW lane (`build-mingw/`, w64devkit gcc 15.2, BelowNormal) after restoring `libs/hash-library` + `libs/xxHash` pins; fresh binary reports **v6.5.1**, `clerk status` exit 0, dashboard health/scan/clerk/oracle/modules/history all HTTP 200. Server now prefers the newest-built CLI (`pickCli` mtime) so stale `build-msvc` (v6.3.0) no longer shadows it. C++ `fo_tests` could not be rebuilt (no `tests/` tree in this checkout); stale MSVC binary still passes 436/437 (1 skipped, no models).
- [x] **Vector-Semantic Search**: Integrate local Clip/BERT for AI-driven file discovery in Explorer.

## In Progress

- [x] **Advanced Media Analysis**: Video Perceptual Hashing and Audio Fingerprinting implemented.
- [x] **Real-time File Watcher (Shadow Sorter)**: Kernel-level directory monitoring with debounce.
- [ ] **Shell Replacement (`bob_shell`)**: PARKED (scope cut —
  OmniShell QML stays a demo surface, not a product target).
- [ ] **Java 21 Port Refinement**: PARKED (scope cut — the Java
  port was removed from the tree in v6.0.7).
- [x] **Fuzz Testing Campaigns**: DONE 2026-12-08 (v6.5.159) — first
  real campaign + target expansion (4 surfaces: validator, expansion,
  multi-rule matching, YAML loader). 288k+ parser execs, zero crashes;
  corpus persisted in `fuzz/corpus_rule_engine/` (84 units) for
  ongoing growth. Build via `scripts/build_fuzzer.bat` (VS18 clang-cl
  `/fsanitize=fuzzer`).
- [ ] **Packaging**: AppImage and DMG generation for each build.
  (Windows MSI is the live lane; AppImage/DMG need Linux/macOS
  hosts — owner infrastructure, not scheduled here.)

## Bug Fixes

- [ ] Resolve any remaining linker issues with `vcpkg` and cloud SDKs in non-standard environments.
- [ ] ~~Compile and configure `btk`, `bobui`, and `ultimatepp` for frontend targets~~ PARKED (scope cut 2026-12-01): native GUI lanes archived to `archive/gui-lanes-2026-12-01/`; Qt6 frozen. No toolkit work without an owner decision.

## Low Priority

- [ ] Web GUI (`bobui_web`) polish and additional REST API endpoints.
- [x] Example `rules.yaml` files for various user personas (Photographer, SysAdmin).

- [x] Expanded VaultManager tests to 14 total ensuring 200+ testing milestone completeness.
- [x] **build-host**: DONE 2026-11-16 (v6.5.7): `scripts/build_headless.bat` completes here and dashboard bridges were re-verified over HTTP; the surviving `fo_tests.exe` passes 436/437 but predates this source (no tracked `tests/` tree). Original request was to re-run scripts/dev_all.bat on a host with MSVC+cmake+Qt to rebuild o_cli, run o_tests.exe, and re-verify all 13 new dashboard bridges end-to-end (2026-11-03: blocked here — no toolchain).

- [x] **vault-cli**: implement ault-init|vault-lock|vault-unlock|vault-list DONE 2026-11-14 (v6.5.2): dispatch + Express bridge wired in cli/fo_cli.cpp to VaultManager; /api/vault/* call the real CLI (blanket 501 removed). AES-256-GCM round-trip PROVEN end-to-end: lean MSVC build (build-lean/, standalone OpenSSL 3.6.1 in build-lean-deps/, no manifest toolchain) — CLI vault-init/lock/list/unlock restored byte-identical content, and the HTTP smoke (init→lock→list→unlock) returned 200s with restored-match true. Note: lock_file consumes the source file. The full manifest build-msvc lane remains unbuilt (vcpkg aws-sdk-cpp extraction failed on disk-full/long-path); do NOT start a second build against that tree.

- [x] **build-host**: MinGW portable toolchain (cmake 4.4.5 + ninja 1.13.2 + gcc 16.2) installed at C:/tools; uild-mingw configure PASSED 2026-11-03 after OpenSSL/blake3 QUIET + vault stub + tests-dir guard. COMPILE+LINK OK 2026-11-03 (fo_c_api includes, gdiplus link); all CLI smokes exit 0; dashboard bridges verified end-to-end over HTTP (see CHANGELOG 6.5.0). MinGW runtime DLLs sidecarred next to fo_cli.exe.

- [x] **watch-status**: DONE 2026-11-14 (v6.5.3) — `fo_cli watch` publishes a heartbeat JSON (`%TEMP%/bobfilez_watch_status.json`, events + last event, refreshed per poll); new non-blocking `watch-status` query reports `watching:false` when the heartbeat is absent or >15s stale. `/api/watch/status` bridges to it (200, no more 501); verified live: file creation moved events 0→1 over CLI and HTTP. The last honest-501 bridge is closed.

- [x] **submodule-blake3**: DONE 2026-11-14 — index actually pins `8aa5145` (present locally); the worktree had a stray `3f6dd93` checkout. `git submodule update -- libs/BLAKE3` restored the recorded gitlink; status clean.
- [x] **providers-ocr-classify**: CLASSIFY DONE 2026-11-14 (v6.5.4) — staged official prebuilt ONNX Runtime 1.20.1 + OpenCV 4.10.0 into `build-lean-deps` (minimal hand-written `onnxruntimeConfig.cmake`; OpenCV ships its own), reconfigured `build-lean` (all three: OpenCV/ONNX/OpenSSL found). Root bug fixed: `classifier_onnx.cpp` used a static registrar in an unreferenced TU (linker dropped it from `fo_core.lib`); now explicit `register_classifier_onnx()` called from `register_all_providers()`. `--modules`: **Classifiers: onnx, Perceptual Hash: … opencv**. Classify verified CLI + HTTP 200 with MobileNetV2 (`model.onnx` must sit in the server CWD `bobui_web/`; labels.txt optional, indices shown otherwise; confidences are raw logits). OCR DONE 2026-11-14 (v6.5.5): Tesseract 5.5.2 vcpkg chain (15 pkgs, 40 min, concurrency 8) into `build-lean-deps` + `eng.traineddata`; implemented the real `recognize` in the providers/ Tesseract class (was a placeholder returning nullopt) with explicit `register_ocr_tesseract()`, and fixed its latent namespace-shadowing compile break (`::tesseract::`). `--modules`: **OCR: tesseract** — every provider row is now populated. OCR verified CLI + HTTP 200 ("Hello bobfilez OCR 2028" from a rendered image; set `TESSDATA_PREFIX` to the staged tessdata when starting the server).
- [x] **audit-query**: DONE 2026-11-16 (v6.5.8) — `make_audit_logger(DatabaseManager&)` factory, `fo_cli audit [--limit=N] [--format=json]` with chain verification, audit writes at applied move/delete/rename sites, `/api/audit` wired for real. Verified on an isolated DB from both MSVC lanes (identical hash, `verified: true`); wiring tests 14/14.
- [x] **media-analysis**: DONE 2026-11-17 (v6.5.9) — prebuilt FFmpeg shared release + source-built Chromaprint/FFTW staged in `build-lean-deps` (vcpkg FFmpeg source build failed twice: fork exhaustion, `sanm.c` optimizer spin); explicit registration calls added, `FFmpeg::swresample` linked, target-name alias for Chromaprint. Both lanes verified: frame hashes on MP4, 59 chunks on 10s WAV, HTTP 200s, tests 15/15.
- [x] **tests-tree**: DONE 2026-11-17 (v6.5.10) — recreated tracked `tests/` GTest tree (audit ledger, operation journal, provider registry; 11 tests, `ctest` 11/11 in the lean lane) with automatic runtime-DLL copying for gtest discovery. GTest comes from the vcpkg manifest prefix; lean configures need it on `CMAKE_PREFIX_PATH`.
- [ ] **upstream-history**: `main` and `upstream/master` have no merge base (73/62 divergent commits after fetch on 2026-11-16). Do not merge blindly; choose explicitly between keeping them separate, importing selected files, or replacing history with owner approval.
- [x] **qt-demo-alignment**: DONE 2026-11-17 (v6.5.14) — aligned `frontends/qt/src/main.cpp` with current core APIs (QLineEdit include, `QObject::connect`, `search_roots`/`SearchResult::path`, `get_all`, `IgnoreRepository::add`); builds with the MinGW Qt 6.11 kit in `build-qt-mingw/` and launch-verified offscreen. The web dashboard remains the primary UI.
- [x] **juce-demo-lane**: DONE 2026-11-17 (v6.5.15) - VS18 vcvars discovery + vcpkg applocal PowerShell pin in `scripts/build_juce_gui.bat`; `libs/JUCE` restored to recorded gitlink `762a87fc30`; `fo_juce_demo` links and launch-verified (`build-juce-demo/`). Fixed alongside: perceptual hashers (`dhash`/`phash`/`ahash`/`opencv`) now use explicit registration (static registrar was linker-dropped; JUCE-tree registry test caught it), `FO_HAVE_OPENCV` is PUBLIC, guarded registry test added. Lean ctest 22/22, JUCE-tree ctest 19/19, wiring 17/17.
- [ ] **bobgui-lane**: BLOCKED upstream - `libs/bobgui/meson.build` has a duplicate unclosed `project('bobgui', ...)` before `project('gtk', ...)` at its pinned commit, so `meson setup` fails parsing. Fix upstream in bobgui (do not edit submodule), then retry `scripts/build_bobgui_gui.bat`; GTK4 wrap chain (glib/pango/cairo) is the next hurdle.
