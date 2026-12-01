# Deployment Guide

> Version truth: `VERSION.md`. This guide covers building, running, and
> deploying bobfilez on Windows (primary) and Linux/macOS (packaging).

## Prerequisites

- **Windows**: Visual Studio 2019/2022 BuildTools (MSVC), CMake 3.16+, Ninja, Python 3.13+
- **vcpkg**: Located in `vcpkg/` submodule (auto-configured by build scripts)
- **Node.js 18+**: For the web dashboard (`bobui_web/`)
- **Optional**: OpenSSL (vault), Tesseract (OCR), OpenCV (perceptual hashing), ONNX Runtime (classify), FFmpeg (media analysis)

## Quick Start (Windows)

```powershell
# 1. Build the headless CLI + tests (verified path)
scripts\build_headless.bat

# 2. Run tests
.\build-msvc\tests\fo_tests.exe

# 3. Start the dashboard
scripts\dev_all.bat          # builds + tests + starts dashboard
# OR
cd bobui_web && node server.js

# 4. Open the dashboard
# http://localhost:3131/unified.html
```

## System Tray

The tray icon provides dashboard lifecycle management:

```powershell
python bobui_web\tray.py
```

**Features**: Open dashboard, Server status, Restart server, Open logs, Quit.
**Tray menu**: Falls back to tkinter if pystray is unavailable (`pip install pystray Pillow`).
**TESSDATA_PREFIX**: Auto-set by `server.js` at startup (no manual configuration needed).

## Build Profiles

| Script | Target | Notes |
|--------|--------|-------|
| `scripts/build_headless.bat` | CLI + tests + benchmarks | Primary verified path |
| `scripts/build_headless_mingw.bat` | MinGW variant | Alternative toolchain |
| `scripts/dev_all.bat` | Full dev loop | Build + test + dashboard |
| `scripts/build_qt_gui.bat` | Qt Widgets demo | Needs Qt6 |
| `scripts/build_bobui_gui.bat` | BobUI demo | Needs BobUI Qt fork |
| `scripts/build_juce_gui.bat` | JUCE demo | Needs JUCE |
| `scripts/build_btk_gui.bat` | BTK/CopperSpice demo | Needs BTK |
| `scripts/build_bobgui_gui.bat` | BobGUI demo | Needs BobGUI |

## Environment Variables

| Variable | Purpose | Default |
|----------|---------|---------|
| `TESSDATA_PREFIX` | Tesseract data directory | Auto-detected from `build-lean-deps/` |
| `BOBFILEZ_SYNC_DB` | Sync daemon SQLite path | `sync.db` |
| `BOBFILEZ_CLI` | Override `fo_cli` binary path | Auto-detected (newest build) |
| `BOBFILEZ_NATIVE_UI_PROFILE` | Native UI launch profile | Default profile |
| `PORT` | Dashboard server port | `3131` |

## Dashboard API

The Express bridge (`bobui_web/server.js`) exposes 44 REST endpoints at `http://127.0.0.1:3131/api/`.

- **Security**: Loopback-only bind + Host/Origin validation + argument-injection guards.
- **CLI bridge**: All operations route through `fo_cli` with typed error envelopes (`schema_version: 2`).
- **Provider directory**: `GET /api/providers` lists all compiled-in scanner/hasher/OCR/classifier families.

## Packaging

```powershell
scripts\package.bat              # Windows package
scripts\package_msi.bat          # MSI installer (needs WiX)
bash scripts/package_appimage.sh # Linux AppImage
bash scripts/package_macos.sh    # macOS DMG
```

## Distributed Sync Nodes

When simulating multiple nodes on a single host:

1. Ensure each node has a unique local root path.
2. Provide a unique `BOBFILEZ_SYNC_DB` per instance to avoid lock contention.
3. Start with `fo_cli sync start <path>` in a terminal (blocking daemon).

## Production Checklist

- [ ] `scripts/build_headless.bat` completes with 0 warnings
- [ ] `fo_tests.exe` passes 145/145
- [ ] `bobui_web` wiring tests pass 40/40
- [ ] Dashboard loads at `/unified.html` with 7 groups
- [ ] `/api/health` returns `ok: true` and `cliExists: true`
- [ ] `/api/providers` lists all 9 provider families
- [ ] Tray icon appears and can restart the server
