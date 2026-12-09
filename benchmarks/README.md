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

`BM_Dataset_Scan_{small,medium,large}`, `BM_Dataset_HashDuplicatesFast`
(fast64 bucketing pass) and `BM_Dataset_HashDuplicatesStrong`
(BLAKE3/SHA-256 confirmation pass — the duplicate-detection cost
model; `IHasher::strong()` defaults to `std::nullopt`, so the bench
probes once and skips honestly rather than timing a no-op), and
`BM_Dataset_MetadataExif` (metadata reads over the labeled EXIF tree)
skip with a hint when a scenario is absent. `FO_BENCH_DATASETS`
overrides the dataset root.

### Full-scale dataset baseline (2026-12-08, v6.5.171)

Full generated datasets on this host (`--benchmark_min_time=0.05s`):

| Benchmark | Time (ns) | Throughput |
|---|---|---|
| BM_Dataset_Scan_small (202 files, 437 KiB) | 14,370,167 | — |
| BM_Dataset_Scan_medium (2,004 files, 62 MiB) | 94,035,400 | — |
| BM_Dataset_Scan_large (20,008 files, 160 MiB) | 728,161,800 | — |
| BM_Dataset_HashDuplicatesFast (175 files, 829 KiB) | 76,823,200 | 13.1 MiB/s |
| BM_Dataset_HashDuplicatesStrong (same set, BLAKE3) | 55,301,850 | 17.5 MiB/s |
| BM_Dataset_MetadataExif (20 JPEGs) | 7,038,930 | — |

Honesty notes: these runs take few iterations (single-shot heavy
workloads), so treat as first-capture reference, not tight
measurements. The tiny-file datasets are dominated by per-file open /
stat overhead — hashing throughput (MiB/s) here measures the small-
file regime, not bulk-hash speed (see the toy 1 MiB fixtures above for
that: 3.16 GiB/s fast64, 288 MiB/s BLAKE3). BLAKE3 beating fast64 on
this set is that overhead effect, not an algorithm ranking.

### Parallel std scanner (v6.5.172)

The std scanner's directory walk now runs on a bounded worker pool
(min(8, hw-concurrency) threads pulling from a shared directory queue,
per-worker shards merged and sorted by URI for deterministic output).
Same safety semantics as before: per-level error-code walks
(MAX_PATH-safe), quarantine/link skips, ext filter. Full-suite green
(581 pass / 1 skip). Before → after on the same host:

| Benchmark | Single-threaded | Parallel | Speedup |
|---|---|---|---|
| BM_Dataset_Scan_small (202 files) | 14,370,167 ns | 5,831,567 ns | 2.5x |
| BM_Dataset_Scan_medium (2,004 files) | 94,035,400 ns | 16,826,556 ns | 5.6x |
| BM_Dataset_Scan_large (20,008 files) | 728,161,800 ns | 106,750,033 ns | **6.8x** |

The ~200-file toy fixture gains little (thread-spawn overhead is a
visible fraction of a 1 ms walk) — the pool earns its keep on real
trees, same shape as the parallel-search gains in v6.5.166.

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

## Scale Measurements — 100k-file synthetic tree (2026-12-09, v6.5.178+)

Tree: `python scripts/gen_bench_tree.py --out scratch/bench-tree --files 100000`
→ 100,000 files in 33,825 dirs (generated in 205.6s; small-file mix, txt/jpg/zip).

| Pipeline (fo_cli) | Elapsed | Notes |
|---|---|---|
| `scan` | 17.43 s | ~5.7k files/s, std scanner |
| `duplicates --count` | 25.92 s | scan + fast64 hash + group (consolidated parallel finder); 9 groups |
| `search --content` | **132.18 s** | full-content grep; 0 matches for the probe query |

Interpretation: content search costs **7.6× a full scan** at 100k files and
dominates every other pipeline — it is the confirmed Phase-A hot path, and
the justification for parallelizing the content-grep loop the same way
duplicate grouping was parallelized (bounded pool, deterministic output).
