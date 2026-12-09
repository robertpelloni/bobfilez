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

## Labeled datasets (roadmap Phase A)

`benchmarks/make_datasets.py` generates five seeded, reproducible
scenarios under `benchmarks/datasets/` (not committed — regenerate on
demand), each with a `ground_truth.json` (`fo-bench-dataset/1` schema):

| Scenario | Contents |
|---|---|
| `small/` | 200 files, 10 dirs — the old inline fixture baseline |
| `medium/` | 2,000 files, mixed depth 1–4 |
| `large/` | 20,000 files, depth up to 8 (deep-tree stress) |
| `duplicates/` | 50 exact-duplicate groups + 10 near-duplicate (1-byte variant) groups, all listed in ground truth |
| `exif/` | 20 JPEGs, half with EXIF (Make/Model/DateTime) — needs Pillow, skips cleanly without it |

```powershell
python benchmarks\make_datasets.py            # full datasets
python benchmarks\make_datasets.py --quick    # ~5% smoke mode
build-msvc\benchmarks\fo_benchmarks.exe --benchmark_filter=BM_Dataset --benchmark_min_time=0.05s
```

`BM_Dataset_Scan_{small,medium,large}`, `BM_Dataset_HashDuplicates`
(strong-hash of every file — the duplicate-detection cost model) and
`BM_Dataset_MetadataExif` (metadata reads over the labeled EXIF tree)
skip with a hint when a scenario is absent. `FO_BENCH_DATASETS`
overrides the dataset root.

## Baseline (2026-12-08, v6.5.165)

First captured full-suite baseline on this host (16-core, VS18 clang-cl
Ninja build, small synthetic fixtures ~200 files, `-benchmark_min_time=0.05s`):

| Benchmark | Time (ns) | Throughput |
|---|---|---|
| ScannerFixture/ScanStd | 8,051,200 | — |
| ScannerFixture/ScanWin32 | 3,445,918 | — |
| BM_Hasher_Fast64 | 404,283 | 3.16 GiB/s |
| BM_Hasher_Blake3 | 3,175,656 | 288 MiB/s |
| SearchFixture/LiteralFilename | 3,254,691 | — |
| SearchFixture/WildcardFilename | 2,970,304 | — |
| SearchFixture/RegexFilename | 4,902,982 | — |
| SearchFixture/ContentLiteral | 57,619,050 | — |
| BM_Linter_Std | 5,520,836 | — |

Reading the numbers:

- **Win32 scanner is ~2.3× the std::filesystem walk** on this fixture —
  the Win32 backend earns its keep on directory enumeration.
- **Fast64 hashes ~11× faster than BLAKE3** (3.16 GiB/s vs 288 MiB/s) —
  the fast-then-strong verify strategy is the right default.
- **Content grep is ~15× a filename search** (57.6ms vs 3.3ms) — content
  mode is the first place parallel I/O would pay (Phase A: "profile hot
  paths and parallelize I/O-bound work").
- Fixtures are small; re-run against `scripts/gen_bench_tree.py` trees
  for scale numbers before optimizing anything.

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
