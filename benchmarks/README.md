# bobfilez benchmarks

Google Benchmark harnesses for the engine's hot paths.

## Targets

| Binary | What it measures |
|---|---|
| `fo_benchmarks.exe` | Scanner throughput (std/win32), hasher throughput (fast64/BLAKE3), search (literal/wildcard/regex/content) |
| `fo_bench_dhash.exe` | Perceptual-hash (dHash) demo on a synthetic image |

Build them with the headless build (`scripts/build_headless.bat`); they
land in `build-msvc/benchmarks/`.

## Running

```powershell
# List what is registered (must be non-empty — see Gotcha below)
build-msvc\benchmarks\fo_benchmarks.exe --benchmark_list_tests

# Run one family quickly
build-msvc\benchmarks\fo_benchmarks.exe --benchmark_filter=BM_Hasher --benchmark_min_time=0.05s

# Everything (slow)
build-msvc\benchmarks\fo_benchmarks.exe
```

## Synthetic tree generator (for scanner-at-scale runs)

`scripts/gen_bench_tree.py` builds a deterministic mixed-extension tree
locally, so throughput runs do not depend on external dataset downloads:

```powershell
python scripts\gen_bench_tree.py --out scratch\bench-tree --files 100000
```

- Deterministic: same arguments always produce the same shape (seeded).
- Idempotent: re-runs verify against `manifest.json` and skip.
- Nondestructive: refuses a non-empty directory without a manifest
  unless `--force` is given.

The in-process Google Benchmark fixtures are intentionally small (~200
files); for tree-shaped scanner numbers at scale, prefer
`fo_cli scan --time` against a generated tree.

## Gotcha: runtime DLL deployment (learned 2026-12-08)

`fo_benchmarks.exe` links FFmpeg-era provider DLLs. The post-build step
(`tests/copy_runtime_deps.cmake`) resolves the exact runtime dependency
set from the linked executable and copies what it finds in the prefix
search dirs. When the sources are missing (e.g., an interrupted vcpkg
restore), the copies silently do not happen and the binary fails to
load at runtime — `exit 127`, "error while loading shared libraries:
benchmark.dll", and **zero benchmarks listed** (which looks exactly like
a broken registration system but is just the loader failing first).

- The deploy script now warns with the real target name and the runtime
  consequence when a dependency cannot be resolved.
- If `--benchmark_list_tests` prints nothing, check DLL loading FIRST:
  compare `dumpbin /dependents fo_benchmarks.exe` against the files
  beside the exe. The four FFmpeg DLLs (`avcodec-63`, `avformat-63`,
  `avutil-61`, `swscale-10`) live in `build-lean-deps/x64-windows/bin/`.
