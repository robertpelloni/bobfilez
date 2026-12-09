#!/usr/bin/env python3
"""Generate labeled benchmark datasets for fo_benchmarks (roadmap Phase A).

The benchmark harness previously timed a self-generated 200-file toy
tree; the roadmap calls for real labeled datasets with ground truth so
numbers mean something. This script produces five deterministic
(scenario-seeded) scenarios under benchmarks/datasets/, each with a
ground_truth.json describing exactly what is inside:

  small/       200 files, 10 dirs            - the old inline baseline
  medium/      2,000 files, mixed depth 1-4
  large/       20,000 files, depth 1-8       - deep-tree stress
  duplicates/  known exact-duplicate groups
               + known near-duplicate groups (1-byte variants)
  exif/        JPEGs with/without EXIF       - needs Pillow (optional)

Datasets are generated on demand and are NOT committed (see
benchmarks/datasets/.gitignore); this generator and the ground-truth
schema are the committed source of truth.

Usage:
  python benchmarks/make_datasets.py [--out benchmarks/datasets] [--quick]

--quick shrinks every scenario (~5%) for smoke runs.
"""

import argparse
import hashlib
import json
import os
import random
import sys

# Deterministic per-scenario seeds: regenerating on any machine yields
# byte-identical trees, so benchmark numbers stay comparable across
# runs and hosts.
SEEDS = {"small": 101, "medium": 202, "large": 303, "duplicates": 404, "exif": 505}

# Extension pool: weighted toward text-ish, plus some binaries.
EXT_POOL = ([".txt"] * 4 + [".log", ".md", ".csv", ".json", ".png", ".jpg", ".bin", ".dat"])


def rnd_content(rng, size):
    """Content with compressible structure (not pure noise) so hashing
    and dedupe behave like real files rather than incompressible fuzz."""
    chunk = ("lorem ipsum dolor sit amet %08d " % rng.randint(0, 10**8)).encode()
    reps = size // len(chunk) + 1
    return (chunk * reps)[:size]


def write_file(path, data):
    try:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
    except OSError as e:
        raise SystemExit("make_datasets: cannot write %s: %s" % (path, e))


def write_json(path, obj):
    try:
        with open(path, "w") as f:
            json.dump(obj, f, indent=2)
    except OSError as e:
        raise SystemExit("make_datasets: cannot write %s: %s" % (path, e))


def make_plain(scenario, root, n_files, n_dirs, depth, size_range):
    rng = random.Random(SEEDS[scenario])
    dirs = [""]
    for d in range(n_dirs):
        parent = rng.choice(dirs)
        dirs.append(os.path.join(parent, "d%03d" % d) if parent else "d%03d" % d)
    files = []
    total = 0
    for i in range(n_files):
        d = rng.choice(dirs)
        name = "f%05d%s" % (i, rng.choice(EXT_POOL))
        size = rng.randint(*size_range)
        data = rnd_content(rng, size)
        rel = os.path.join(d, name) if d else name
        write_file(os.path.join(root, rel), data)
        files.append(rel)
        total += len(data)
    # Ensure the deepest chain actually reaches the requested depth
    # (random placement alone under-fills deep paths).
    chain = ""
    for lvl in range(depth):
        chain = os.path.join(chain, "deep%02d" % lvl)
        rel = os.path.join(chain, "deepfile.txt")
        write_file(os.path.join(root, rel), b"deep " * 64)
        files.append(rel)
        total += 320
    return files, total


def make_duplicates(root):
    rng = random.Random(SEEDS["duplicates"])
    exact_groups, near_groups, files = [], [], []
    total = 0
    # 50 exact-duplicate groups, 2-4 copies each, disjoint contents.
    for g in range(50):
        content = rnd_content(rng, rng.randint(512, 8192))
        h = hashlib.sha256(content).hexdigest()[:16]
        paths = []
        for c in range(rng.randint(2, 4)):
            rel = os.path.join("exact", "g%02d" % g, "copy%d%s" % (c, rng.choice(EXT_POOL)))
            write_file(os.path.join(root, rel), content)
            paths.append(rel)
            files.append(rel)
            total += len(content)
        exact_groups.append({"sha256_16": h, "paths": sorted(paths)})
    # 10 near-duplicate groups: same content, one byte flipped.
    for g in range(10):
        base = bytearray(rnd_content(rng, rng.randint(2048, 16384)))
        paths = []
        for c in range(3):
            variant = bytearray(base)
            variant[c * 100 % len(variant)] ^= 0xFF
            rel = os.path.join("near", "g%02d" % g, "var%d.txt" % c)
            write_file(os.path.join(root, rel), bytes(variant))
            paths.append(rel)
            files.append(rel)
            total += len(variant)
        near_groups.append({"paths": sorted(paths)})
    return files, total, exact_groups, near_groups


def make_exif(root):
    """JPEGs with and without EXIF. Pillow is optional; without it the
    scenario is skipped with a clear note instead of failing."""
    try:
        from PIL import Image
    except ImportError:
        return None
    rng = random.Random(SEEDS["exif"])
    files, with_exif, without_exif = [], [], []
    total = 0
    try:
        os.makedirs(root, exist_ok=True)
        for i in range(20):
            img = Image.new("RGB", (64, 64),
                            (rng.randint(0, 255), rng.randint(0, 255), rng.randint(0, 255)))
            rel = "img%02d.jpg" % i
            path = os.path.join(root, rel)
            if i % 2 == 0:
                ex = Image.Exif()
                ex[271] = "Make%02d" % i          # Make
                ex[272] = "Model%02d" % i         # Model
                ex[306] = "2026:%02d:%02d 12:00:00" % (1 + i % 12, 1 + i % 28)  # DateTime
                img.save(path, "JPEG", exif=ex)
                with_exif.append(rel)
            else:
                img.save(path, "JPEG")
                without_exif.append(rel)
            files.append(rel)
            total += os.path.getsize(path)
    except (OSError, ValueError, KeyError) as e:
        # A broken Pillow build or unwritable tree must not sink the
        # whole dataset run; skip this scenario with the reason.
        print("exif scenario failed (%s); skipping" % e)
        return None
    return files, total, with_exif, without_exif


def ground_truth(scenario, files, total, **extra):
    gt = {
        "schema": "fo-bench-dataset/1",
        "scenario": scenario,
        "files": len(files),
        "total_bytes": total,
    }
    gt.update(extra)
    return gt


def main():
    ap = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "datasets"))
    ap.add_argument("--quick", action="store_true", help="tiny scenarios for smoke runs")
    args = ap.parse_args()
    scale = 0.05 if args.quick else 1.0

    def n(x):
        return max(4, int(x * scale))

    out = os.path.abspath(args.out)
    try:
        os.makedirs(out, exist_ok=True)
    except OSError as e:
        raise SystemExit("make_datasets: cannot create %s: %s" % (out, e))

    # small / medium / large
    for scenario, nf, nd, depth, sr in [
        ("small", 200, 10, 2, (256, 4096)),
        ("medium", 2000, 80, 4, (256, 65536)),
        ("large", 20000, 600, 8, (256, 16384)),
    ]:
        root = os.path.join(out, scenario)
        files, total = make_plain(scenario, root, n(nf), n(nd), depth if not args.quick else 2, sr)
        gt = ground_truth(scenario, files, total, max_depth=depth)
        write_json(os.path.join(root, "ground_truth.json"), gt)
        print("%-12s %6d files %10d bytes" % (scenario, len(files), total))

    # duplicates
    root = os.path.join(out, "duplicates")
    files, total, exact, near = make_duplicates(root)
    gt = ground_truth("duplicates", files, total,
                      exact_duplicate_groups=exact,
                      near_duplicate_groups=near)
    write_json(os.path.join(root, "ground_truth.json"), gt)
    print("%-12s %6d files %10d bytes (%d exact groups, %d near groups)"
          % ("duplicates", len(files), total, len(exact), len(near)))

    # exif (optional)
    root = os.path.join(out, "exif")
    res = make_exif(root)
    if res is None:
        print("exif          SKIPPED (Pillow not installed; pip install Pillow)")
    else:
        files, total, with_exif, without_exif = res
        gt = ground_truth("exif", files, total,
                          files_with_exif=with_exif, files_without_exif=without_exif)
        write_json(os.path.join(root, "ground_truth.json"), gt)
        print("%-12s %6d files %10d bytes (%d with EXIF)"
              % ("exif", len(files), total, len(with_exif)))

    print("datasets written to", out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
