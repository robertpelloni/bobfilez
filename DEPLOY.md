# filez Deployment Instructions

## 1. CLI Deployment
To build the feature-complete `fo_cli` for Windows, Linux, or macOS:

```bash
# Using CMake + Ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target fo_cli
```

The resulting `fo_cli` (or `fo_cli.exe`) will be located in the `build/cli/` directory.

### Build-host notes (Windows, verified 2026-12-07)

- **Preferred script**: `scripts/build_headless.bat` (vcvars discovery →
  vcpkg manifest configure → `cmake --build --parallel 2`). It pins
  `VCPKG_VISUAL_STUDIO_PATH` to VS 2019 BuildTools — required on hosts
  that also have VS 18 (Insiders) installed, where this repo's vcpkg
  wedges inside its `detect_compiler` probe.
- **Run exactly ONE vcpkg install at a time.** The toolchain spawns
  `vcpkg install --x-wait-for-lock` at configure AND build time; parallel
  instances deadlock waiting on `vcpkg/.vcpkg-root`. If output repeats
  `waiting to take filesystem lock`, kill all bobfilez `vcpkg`/`cmake`
  instances and start a single install.
- **Do not wrap vcpkg in coreutils `timeout`** — its SIGTERM reads as
  child exit 143 (e.g. a bogus "vcvarsall.bat returned 143").
- **Long builds**: launch via PowerShell `Start-Process` (bash-spawned
  `DETACHED_PROCESS` children get reaped when the tool call ends),
  `RedirectStandardOutput` to a log file. Note vcpkg output is
  block-buffered to files — judge progress by `vcpkg_installed/` growth,
  not log tails.
- **Runtime DLLs**: the tests/CLI targets copy runtime deps via
  `tests/copy_runtime_deps.cmake`; if `fo_tests.exe` fails with
  `0xC0000135`, compare its DLL set against `cli/` and copy the missing
  vcpkg runtime DLLs (the post-build copy only covers imported targets).

---

## 2. Web GUI Deployment (BobUI Web)
The web-based GUI is built with Node.js and Express.js.

```bash
cd bobui_web
npm install --silent
npm start
```
By default, the UI is served at `http://localhost:3131`.

- **Primary page (open this)**: `http://localhost:3131/unified.html` — every
  workflow on one value-ordered page (A Essentials → E Automate), each card
  with label + ⓘ tooltip, one shared activity log. Classic shell demo (`/`)
  and legacy React tabs (`/react/`) are linked from its footer only.
- **One-command start**: `bobui_web\start-server.bat` (defaults `PORT=3131`).
- **System tray**: `bobui_web\tray.bat` (or `python bobui_web\tray.py`) puts
  bobfilez in the Windows notification area — Open unified dashboard, Server
  status, Restart server, Open logs folder, **Quit server + tray** (posts
  `/api/quit`; the dashboard header has the same Quit). Needs `pystray` +
  `Pillow`; without them it falls back to a small tkinter window with the
  same actions.
  - *Verified 2026-12-08*: lifecycle chain (quit → port-free wait → restart)
    tested live against an externally started server; the duplicate-spawn
    guard refuses to start a second server when one is already healthy, so
    the historical `EADDRINUSE` log noise no longer occurs. Launch note:
    `powershell Start-Process` cannot spawn the tray on hosts whose
    environment contains both `Home` and `HOME` (the cmdlet dies on a
    dictionary case-collision); launch from cmd/bash or `tray.bat` instead.
- **Full dev loop**: `scripts\dev_all.bat` — headless build → `fo_tests.exe`
  → CLI smoke → dashboard wiring tests (`node --test test\` in `bobui_web`)
  → server. Run heavy builds BelowNormal on shared machines.
- **Bridge honesty** (current): `/api/vault/*` call the `vault-*`
  CLI commands (AES-256-GCM), `/api/watch/status` reads the watcher
  heartbeat via `watch-status`, `/api/audit` queries the persistent
  hash-chained ledger via `fo_cli audit`, and Provider Directory /
  AutoDev / Sync status bridges expose the corresponding CLI surfaces.
  No endpoint fabricates results; genuine provider/build failures return
  the CLI error and the relevant card is badged from `/api/providers`.

---

## 3. Native GUI (BobUI / Qt6 Framework)
*(In Progress)*
To build the premium native GUI using **BobUI** as the active Omni/UI layer plus a compatible Qt6 QML runtime:

```bash
# Preferred helper
scripts/build_bobui_gui.bat

# Example environment:
#   QT6_ROOT=/path/to/qt-msvc-kit
#   BOBUI_ROOT=/path/to/bobui-source-or-build
cmake -S . -B build -G Ninja -DFO_BUILD_GUI=ON -DFO_BUILD_OMNI=ON
cmake --build build --target fo_gui fo_omni
```

Current honest blocker on this machine:
- the local BobUI build tree still lacks `Qt6Qml`
- the discovered external desktop Qt6 QML kit under `D:\Qt` is currently `mingw_64`, not an MSVC desktop kit
- BobUI in-place MSVC builds now get much farther, but still eventually reach a later MSVC compiler-ICE boundary in snippet-related targets rather than the earlier `qlocale.cpp` stop

---

## 4. MSI Installer (Windows Only)
Requires the **WiX Toolset v3.11** or higher.

```bash
.\scripts\package_msi.bat
```
This generates an `.msi` in the root directory using settings from `wix/`.

---

## 5. AppImage (Linux) & DMG (macOS)
Scripts are provided for Unix-like systems:

```bash
# Linux
./scripts/package_appimage.sh

# macOS
./scripts/package_macos.sh
```
Ensure all dependencies are met before running these scripts.
