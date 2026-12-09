#include <benchmark/benchmark.h>
#include "fo/core/registry.hpp"
#include "fo/core/interfaces.hpp"
#include "fo/core/provider_registration.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

class ScannerFixture : public benchmark::Fixture {
public:
    fs::path test_dir;

    void SetUp(const ::benchmark::State&) override {
        // Ensure providers are registered!
        fo::core::register_all_providers();

        test_dir = fs::temp_directory_path() / "fo_bench_scanner";
        if (fs::exists(test_dir)) fs::remove_all(test_dir);
        fs::create_directories(test_dir);
        
        // Create 100 files in root
        for (int i = 0; i < 100; ++i) {
            std::ofstream(test_dir / ("file_" + std::to_string(i) + ".txt")) << "content";
        }
        // Create 10 subdirs with 10 files each
        for (int d = 0; d < 10; ++d) {
            fs::path sub = test_dir / ("subdir_" + std::to_string(d));
            fs::create_directories(sub);
            for (int i = 0; i < 10; ++i) {
                std::ofstream(sub / ("file_" + std::to_string(i) + ".txt")) << "content";
            }
        }
    }

    void TearDown(const ::benchmark::State&) override {
        fs::remove_all(test_dir);
    }
};

BENCHMARK_DEFINE_F(ScannerFixture, ScanStd)(benchmark::State& state) {
    auto scanner = fo::core::Registry<fo::core::IFileScanner>::instance().create("std");
    if (!scanner) { state.SkipWithError("std scanner not found"); return; }
    
    std::vector<fs::path> roots = {test_dir};
    std::vector<std::string> exts; // all
    
    for (auto _ : state) {
        auto files = scanner->scan(roots, exts, false);
        benchmark::DoNotOptimize(files);
    }
}
BENCHMARK_REGISTER_F(ScannerFixture, ScanStd);

#ifdef _WIN32
BENCHMARK_DEFINE_F(ScannerFixture, ScanWin32)(benchmark::State& state) {
    auto scanner = fo::core::Registry<fo::core::IFileScanner>::instance().create("win32");
    if (!scanner) { state.SkipWithError("win32 scanner not found"); return; }
    
    std::vector<fs::path> roots = {test_dir};
    std::vector<std::string> exts; // all
    
    for (auto _ : state) {
        auto files = scanner->scan(roots, exts, false);
        benchmark::DoNotOptimize(files);
    }
}
BENCHMARK_REGISTER_F(ScannerFixture, ScanWin32);
#endif

static void BM_Hasher_Fast64(benchmark::State& state) {
    fs::path path = fs::temp_directory_path() / "fo_bench_hash.tmp";
    {
        std::ofstream ofs(path, std::ios::binary);
        std::vector<char> data(1024 * 1024, 'a'); // 1MB
        ofs.write(data.data(), data.size());
    }
    
    auto hasher = fo::core::Registry<fo::core::IHasher>::instance().create("fast64");
    if (!hasher) {
        state.SkipWithError("fast64 hasher not found");
        fs::remove(path);
        return;
    }

    for (auto _ : state) {
        std::string h = hasher->fast64(path);
        benchmark::DoNotOptimize(h);
    }
    state.SetBytesProcessed(state.iterations() * 1024 * 1024);
    fs::remove(path);
}
BENCHMARK(BM_Hasher_Fast64);

static void BM_Hasher_Blake3(benchmark::State& state) {
    fs::path path = fs::temp_directory_path() / "fo_bench_hash_b3.tmp";
    {
        std::ofstream ofs(path, std::ios::binary);
        std::vector<char> data(1024 * 1024, 'a'); // 1MB
        ofs.write(data.data(), data.size());
    }
    
    auto hasher = fo::core::Registry<fo::core::IHasher>::instance().create("blake3");
    if (!hasher) {
        state.SkipWithError("blake3 hasher not found");
        fs::remove(path);
        return;
    }

    for (auto _ : state) {
        auto h = hasher->strong(path);
        benchmark::DoNotOptimize(h);
    }
    state.SetBytesProcessed(state.iterations() * 1024 * 1024);
    fs::remove(path);
}
BENCHMARK(BM_Hasher_Blake3);

// ── SearchEngine Benchmarks ──────────────────────────────────────────

#include "fo/core/search_interface.hpp"

class SearchFixture : public benchmark::Fixture {
public:
    fs::path test_dir;

    void SetUp(const ::benchmark::State&) override {
        fo::core::register_all_providers();

        test_dir = fs::temp_directory_path() / "fo_bench_search";
        if (fs::exists(test_dir)) fs::remove_all(test_dir);
        fs::create_directories(test_dir);

        // Create 200 files across 10 subdirs
        for (int d = 0; d < 10; ++d) {
            fs::path sub = test_dir / ("dir_" + std::to_string(d));
            fs::create_directories(sub);
            for (int i = 0; i < 20; ++i) {
                std::ofstream(sub / ("file_" + std::to_string(i) + ".txt"))
                    << "benchmark content line " << i << "\nneedle in haystack\nmore data";
            }
        }
    }

    void TearDown(const ::benchmark::State&) override {
        fs::remove_all(test_dir);
    }
};

BENCHMARK_DEFINE_F(SearchFixture, LiteralFilename)(benchmark::State& state) {
    fo::core::SearchEngine engine;
    fo::core::SearchOptions opts;
    opts.search_roots = {test_dir};
    opts.query = "file_5";
    opts.match_mode = fo::core::SearchOptions::MatchMode::Literal;

    for (auto _ : state) {
        auto results = engine.search(opts);
        benchmark::DoNotOptimize(results);
    }
}
BENCHMARK_REGISTER_F(SearchFixture, LiteralFilename);

BENCHMARK_DEFINE_F(SearchFixture, WildcardFilename)(benchmark::State& state) {
    fo::core::SearchEngine engine;
    fo::core::SearchOptions opts;
    opts.search_roots = {test_dir};
    opts.query = "file_*.txt";
    opts.match_mode = fo::core::SearchOptions::MatchMode::Wildcard;

    for (auto _ : state) {
        auto results = engine.search(opts);
        benchmark::DoNotOptimize(results);
    }
}
BENCHMARK_REGISTER_F(SearchFixture, WildcardFilename);

BENCHMARK_DEFINE_F(SearchFixture, RegexFilename)(benchmark::State& state) {
    fo::core::SearchEngine engine;
    fo::core::SearchOptions opts;
    opts.search_roots = {test_dir};
    opts.query = R"(file_\d+\.txt)";
    opts.match_mode = fo::core::SearchOptions::MatchMode::Regex;

    for (auto _ : state) {
        auto results = engine.search(opts);
        benchmark::DoNotOptimize(results);
    }
}
BENCHMARK_REGISTER_F(SearchFixture, RegexFilename);

BENCHMARK_DEFINE_F(SearchFixture, ContentLiteral)(benchmark::State& state) {
    fo::core::SearchEngine engine;
    fo::core::SearchOptions opts;
    opts.search_roots = {test_dir};
    opts.query = ""; // match all filenames
    opts.search_content = true;
    opts.content_query = "needle";
    opts.content_match_mode = fo::core::SearchOptions::MatchMode::Literal;

    for (auto _ : state) {
        auto results = engine.search(opts);
        benchmark::DoNotOptimize(results);
    }
}
BENCHMARK_REGISTER_F(SearchFixture, ContentLiteral);

// ── Linter Benchmark ──────────────────────────────────────────────────

#include "fo/core/lint_interface.hpp"
#include "fo/core/duplicate_finders.hpp"

static void BM_Linter_Std(benchmark::State& state) {
    fo::core::register_all_providers();

    fs::path test_dir = fs::temp_directory_path() / "fo_bench_linter";
    if (fs::exists(test_dir)) fs::remove_all(test_dir);
    fs::create_directories(test_dir);

    // Create a mix of files
    for (int i = 0; i < 100; ++i) {
        std::ofstream(test_dir / ("file_" + std::to_string(i) + ".txt")) << "data";
    }
    for (int i = 0; i < 10; ++i) {
        std::ofstream(test_dir / ("temp_" + std::to_string(i) + ".bak")) << "temp";
    }
    for (int i = 0; i < 5; ++i) {
        std::ofstream(test_dir / ("empty_" + std::to_string(i) + ".txt")); // empty
    }
    auto empty_dir = test_dir / "empty_sub";
    fs::create_directories(empty_dir);

    auto linter = fo::core::Registry<fo::core::ILinter>::instance().create("std");
    if (!linter) { state.SkipWithError("std linter not found"); return; }

    for (auto _ : state) {
        auto results = linter->lint({test_dir});
        benchmark::DoNotOptimize(results);
    }

    fs::remove_all(test_dir);
}
BENCHMARK(BM_Linter_Std);

// ── Labeled-dataset benchmarks (benchmarks/make_datasets.py) ───────
//
// The fixtures above time self-generated toy trees. These run against
// the seeded, labeled datasets produced by make_datasets.py
// (small/medium/large/duplicates/exif, each with ground_truth.json)
// so numbers describe real, comparable workloads across hosts. A
// missing dataset skips with a hint instead of failing; regenerate
// deterministically with: python benchmarks/make_datasets.py
//
// FO_BENCH_DATASETS overrides the dataset root (default:
// benchmarks/datasets relative to the working directory).

static fs::path bench_dataset_root() {
    if (const char* env = std::getenv("FO_BENCH_DATASETS")) return env;
    return fs::path("benchmarks") / "datasets";
}

// Stack-based walk: recursive_directory_iterator is banned in
// shipped sources (it crashed on deep trees), benchmarks included.
static std::vector<fs::path> collect_files(const fs::path& root) {
    std::vector<fs::path> out;
    std::vector<fs::path> stack = {root};
    while (!stack.empty()) {
        fs::path cur = stack.back();
        stack.pop_back();
        std::error_code ec;
        fs::directory_iterator it(cur, ec);
        if (ec) continue;
        for (const auto& entry : it) {
            if (entry.is_directory()) stack.push_back(entry.path());
            else if (entry.is_regular_file()) out.push_back(entry.path());
        }
    }
    return out;
}

static void bench_dataset_scan(benchmark::State& state, const char* scenario) {
    fs::path root = bench_dataset_root() / scenario;
    if (!fs::exists(root)) {
        state.SkipWithError("dataset missing; run: python benchmarks/make_datasets.py");
        return;
    }
    auto scanner = fo::core::Registry<fo::core::IFileScanner>::instance().create("std");
    if (!scanner) { state.SkipWithError("std scanner not found"); return; }
    std::vector<fs::path> roots = {root};
    std::vector<std::string> exts;  // all
    for (auto _ : state) {
        auto files = scanner->scan(roots, exts, false);
        benchmark::DoNotOptimize(files);
    }
}

#define FO_BENCH_DATASET(SCENARIO)                                           \
    static void BM_Dataset_Scan_##SCENARIO(benchmark::State& state) {        \
        bench_dataset_scan(state, #SCENARIO);                                 \
    }                                                                        \
    BENCHMARK(BM_Dataset_Scan_##SCENARIO)
FO_BENCH_DATASET(small);
FO_BENCH_DATASET(medium);
FO_BENCH_DATASET(large);

// Duplicate detection runs two passes: fast64 bucketing over every
// file, then a strong hash to confirm each candidate group. Bench both.
// Never bench a no-op: a hasher without the needed primitive must
// SkipWithError (IHasher::strong() defaults to std::nullopt, which
// once made this loop report a fictitious 856 GiB/s).
static void BM_Dataset_HashDuplicatesFast(benchmark::State& state) {
    fs::path root = bench_dataset_root() / "duplicates";
    if (!fs::exists(root)) {
        state.SkipWithError("dataset missing; run: python benchmarks/make_datasets.py");
        return;
    }
    auto hasher = fo::core::Registry<fo::core::IHasher>::instance().create("fast64");
    if (!hasher) { state.SkipWithError("fast64 hasher not found"); return; }
    std::vector<fs::path> files = collect_files(root);
    long long total_bytes = 0;
    for (const auto& f : files) total_bytes += fs::file_size(f);
    for (auto _ : state) {
        for (const auto& f : files) {
            std::string h = hasher->fast64(f);
            benchmark::DoNotOptimize(h);
        }
    }
    state.SetBytesProcessed(state.iterations() * total_bytes);
}
BENCHMARK(BM_Dataset_HashDuplicatesFast);

static void BM_Dataset_HashDuplicatesStrong(benchmark::State& state) {
    fs::path root = bench_dataset_root() / "duplicates";
    if (!fs::exists(root)) {
        state.SkipWithError("dataset missing; run: python benchmarks/make_datasets.py");
        return;
    }
    // Prefer BLAKE3 (the engine's fast strong hasher), fall back to
    // SHA-256; either way confirm the strong primitive really exists.
    auto hasher = fo::core::Registry<fo::core::IHasher>::instance().create("blake3");
    if (!hasher) hasher = fo::core::Registry<fo::core::IHasher>::instance().create("sha256");
    if (!hasher) { state.SkipWithError("no strong hasher (blake3/sha256) built"); return; }
    std::vector<fs::path> files = collect_files(root);
    {
        if (files.empty()) { state.SkipWithError("dataset has no files"); return; }
        auto probe = hasher->strong(files.front());
        if (!probe) {
            state.SkipWithError((hasher->name() + " has no strong() implementation").c_str());
            return;
        }
    }
    long long total_bytes = 0;
    for (const auto& f : files) total_bytes += fs::file_size(f);
    for (auto _ : state) {
        for (const auto& f : files) {
            auto h = hasher->strong(f);
            benchmark::DoNotOptimize(h);
        }
    }
    state.SetBytesProcessed(state.iterations() * total_bytes);
}
BENCHMARK(BM_Dataset_HashDuplicatesStrong);

// Metadata reads over the labeled EXIF dataset (files written with
// and without EXIF by the generator; ground_truth.json lists which).
static void BM_Dataset_MetadataExif(benchmark::State& state) {
    fs::path root = bench_dataset_root() / "exif";
    if (!fs::exists(root)) {
        state.SkipWithError("dataset missing; run: python benchmarks/make_datasets.py");
        return;
    }
    auto provider = fo::core::Registry<fo::core::IMetadataProvider>::instance().create("tinyexif");
    if (!provider) {
        // Optional dependency: honest skip, never a fake number.
        state.SkipWithError("tinyexif provider not built (optional dependency)");
        return;
    }
    std::vector<fs::path> files = collect_files(root);
    for (auto _ : state) {
        for (const auto& f : files) {
            fo::core::ImageMetadata meta;
            bool ok = provider->read(f, meta);
            benchmark::DoNotOptimize(ok);
        }
    }
}
BENCHMARK(BM_Dataset_MetadataExif);

// End-to-end duplicate grouping (size-first bucketing + fast64 over
// same-size candidates) — the Engine::find_duplicates hot path.
// Kept separate from BM_Dataset_HashDuplicatesFast (raw hasher
// throughput) so grouping/bucketing overhead is visible too.
static void BM_Dataset_DupeGroup(benchmark::State& state) {
    fs::path root = bench_dataset_root() / "duplicates";
    if (!fs::exists(root)) {
        state.SkipWithError("dataset missing; run: python benchmarks/make_datasets.py");
        return;
    }
    auto hasher = fo::core::Registry<fo::core::IHasher>::instance().create("fast64");
    if (!hasher) { state.SkipWithError("fast64 hasher not found"); return; }
    std::vector<fs::path> paths = collect_files(root);
    if (paths.empty()) { state.SkipWithError("dataset has no files"); return; }
    std::vector<fo::core::FileInfo> files;
    files.reserve(paths.size());
    for (const auto& p : paths) {
        std::error_code ec;
        auto sz = fs::file_size(p, ec);
        if (ec) continue;
        fo::core::FileInfo fi;
        fi.uri = p.string();
        fi.size = sz;
        files.push_back(fi);
    }
    for (auto _ : state) {
        auto groups = fo::core::SizeHashDuplicateFinder().group(files, *hasher);
        benchmark::DoNotOptimize(groups);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<long long>(files.size()));
}
BENCHMARK(BM_Dataset_DupeGroup);

BENCHMARK_MAIN();
