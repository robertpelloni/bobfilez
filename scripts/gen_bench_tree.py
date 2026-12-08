#!/usr/bin/env python3
"""Deterministic synthetic tree generator for the bobfilez perf harness.

Why this exists: the benchmark targets (`bench_scanner`, `fo_benchmarks`)
default to tiny in-process fixtures (~200 files). Real throughput numbers
need trees in the 10^5-10^6 file range, and external dataset downloads
(BOSS-style corpora) kept stalling. This generator makes the same class of
tree locally, deterministically, so perf runs are repeatable.

Usage:
    python scripts/gen_bench_tree.py --out scratch/bench-tree --files 100000
    build-msvc/benchmarks/fo_bench_scanner --iters=5 scratch/bench-tree

Design notes:
- Deterministic: a seeded RNG drives size and extension mix, so the same
  arguments always produce the same shape (content is a fixed pattern,
  cheap to write and compressible-safe to delete).
- Idempotent: a manifest.json in the root records the requested shape; a
  re-run with the same out-dir verifies and exits without rewriting unless
  --force is given.
- Nondestructive: never touches a directory that already contains files
  without a manifest and --force.
"""

import argparse
import json
import os
import random
import sys
import time

# Extension mix approximating a real mixed-media home tree. Weights are
# relative; sizes below are bytes written per file (small on purpose —
# the scanner benchmark is metadata-bound, and gigabytes of temp data
# would only slow test setup).
EXT_MIX = [
    (".txt", 30, 200),
    (".log", 10, 2_000),
    (".jpg", 20, 40_000),
    (".png", 10, 80_000),
    (".mp3", 8, 250_000),
    (".pdf", 7, 120_000),
    (".docx", 5, 35_000),
    (".zip", 5, 300_000),
    (".mp4", 5, 500_000),
]

MANIFEST = "manifest.json"


def pick(rng):
    total = sum(w for _, w, _ in EXT_MIX)
    r = rng.uniform(0, total)
    acc = 0.0
    for ext, w, size in EXT_MIX:
        acc += w
        if r <= acc:
            return ext, size
    return EXT_MIX[-1][0], EXT_MIX[-1][2]


def main():
    # Literal description, not __doc__.splitlines(): __doc__ is typed
    # Optional[str], so indexing it is a latent AttributeError if the
    # module is ever -O-stripped or docstring-less.
    ap = argparse.ArgumentParser(
        description="Deterministic synthetic tree generator for the bobfilez perf harness")
    ap.add_argument("--out", required=True, help="output tree root (created if absent)")
    ap.add_argument("--files", type=int, default=100_000, help="total files to create (default 100000)")
    ap.add_argument("--fanout", type=int, default=32, help="directories per level (default 32)")
    ap.add_argument("--depth", type=int, default=3, help="directory depth (default 3)")
    ap.add_argument("--seed", type=int, default=20261208, help="RNG seed for the shape (default 20261208)")
    ap.add_argument("--force", action="store_true", help="rebuild even if a manifest matches")
    args = ap.parse_args()

    if args.files <= 0:
        sys.exit("--files must be positive")

    out = os.path.abspath(args.out)
    manifest_path = os.path.join(out, MANIFEST)
    wanted = {"files": args.files, "fanout": args.fanout, "depth": args.depth, "seed": args.seed}

    # Every filesystem call below is inside this guard: a full disk, a
    # permission change mid-run, or an invalid path must produce one clean
    # message and exit 1 — not a traceback (this runs in perf pipelines).
    try:
        if os.path.exists(manifest_path):
            try:
                with open(manifest_path, "r", encoding="utf-8") as f:
                    have = json.load(f)
            except (OSError, json.JSONDecodeError):
                have = {}
            if have.get("shape") == wanted and not args.force:
                print(f"[gen_bench_tree] tree already matches manifest at {out} ({have.get('created_files')} files)")
                return 0
            if not args.force:
                sys.exit(f"[gen_bench_tree] {out} has a different manifest; pass --force to rebuild")

        if os.path.isdir(out) and not os.path.exists(manifest_path) and os.listdir(out) and not args.force:
            sys.exit(f"[gen_bench_tree] {out} is non-empty and has no manifest; refusing (pass --force to take it over)")

        rng = random.Random(args.seed)
        os.makedirs(out, exist_ok=True)

        # Build the directory lattice first so file placement is uniform-ish:
        # dirs = fanout^0 + ... + fanout^depth, files spread across leaf-ish dirs.
        dirs = [out]
        level = [out]
        for _ in range(args.depth):
            nxt = []
            for parent in level:
                for i in range(args.fanout):
                    d = os.path.join(parent, f"d{i:02d}")
                    os.makedirs(d, exist_ok=True)
                    nxt.append(d)
            dirs.extend(nxt)
            level = nxt
            if len(dirs) > args.files:  # no point in more dirs than files
                break

        t0 = time.time()
        created = 0
        payload = {}
        try:
            for i in range(args.files):
                d = dirs[rng.randrange(len(dirs))]
                ext, size = pick(rng)
                # Cache the payload per (size, ext): writing the same buffer is
                # much faster than generating per file and keeps the seed
                # meaningful for SHAPE without paying RNG cost per byte.
                key = (ext, size)
                buf = payload.get(key)
                if buf is None:
                    buf = (f"[gen-bench-tree seed={args.seed} ext={ext}]\n".encode() * (size // 32 + 1))[:size]
                    payload[key] = buf
                name = os.path.join(d, f"f{i:08d}{ext}")
                with open(name, "wb") as f:
                    f.write(buf)
                created += 1
                if created % 10_000 == 0:
                    rate = created / max(time.time() - t0, 1e-6)
                    print(f"[gen_bench_tree] {created}/{args.files} files ({rate:,.0f}/s)")
        except OSError as e:
            # Keep whatever was created usable: write the manifest so the tree
            # is verifiable, then report honestly.
            print(f"[gen_bench_tree] stopped after {created} files: {e}", file=sys.stderr)

        with open(manifest_path, "w", encoding="utf-8") as f:
            json.dump({"shape": wanted, "created_files": created, "dirs": len(dirs)}, f, indent=1)

        dt = time.time() - t0
        print(f"[gen_bench_tree] done: {created} files in {len(dirs)} dirs, {dt:.1f}s -> {out}")
        return 0

    except OSError as e:
        # One clean message for any filesystem failure outside the
        # per-file loop guard above (full disk, bad path, permissions).
        print(f"[gen_bench_tree] filesystem error: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
