/// @file test_dupe_finder_imageviewer.cpp
/// @brief Tests for DuplicateFinders (SizeHash + Byte-by-byte) and ImageViewer/ThumbnailCache.

#include <gtest/gtest.h>
#include "fo/core/duplicate_finders.hpp"
#include "fo/core/image_viewer_interface.hpp"
#include "fo/core/provider_registration.hpp"
#include "fo/core/interfaces.hpp"
#include "fo/core/registry.hpp"
#include <filesystem>
#include <fstream>

using namespace fo::core;

// ── DuplicateFinder Tests ───────────────────────────────────────────────

class DupeFinderTest : public ::testing::Test {
protected:
    void SetUp() override {
        register_all_providers();
        auto unique_id = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        test_dir = std::filesystem::temp_directory_path() / ("fo_test_dupe_" + unique_id);
        std::filesystem::create_directories(test_dir);
    }
    void TearDown() override {
        if (std::filesystem::exists(test_dir)) {
            std::filesystem::remove_all(test_dir);
        }
    }

    void create_file(const std::filesystem::path& path, const std::string& content) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream ofs(path, std::ios::binary);
        ofs << content;
    }

    std::filesystem::path test_dir;
};

// Collect FileInfo entries the way callers do (uri + size).
static std::vector<FileInfo> collect(const std::vector<std::filesystem::path>& paths) {
    std::vector<FileInfo> files;
    for (const auto& p : paths) {
        FileInfo fi;
        fi.uri = p.string();
        fi.size = std::filesystem::file_size(p);
        files.push_back(fi);
    }
    return files;
}

TEST_F(DupeFinderTest, SizeHashGroupsIdenticalFiles) {
    create_file(test_dir / "a.txt", "same bytes");
    create_file(test_dir / "b.txt", "same bytes");
    create_file(test_dir / "unique.txt", "different");

    auto files = collect({test_dir / "a.txt", test_dir / "b.txt", test_dir / "unique.txt"});
    auto hasher = Registry<IHasher>::instance().create("fast64");
    ASSERT_TRUE(hasher != nullptr);

    SizeHashDuplicateFinder finder;
    auto groups = finder.group(files, *hasher);

    ASSERT_EQ(groups.size(), 1u);
    EXPECT_EQ(groups[0].files.size(), 2u);
    EXPECT_EQ(groups[0].size, std::string("same bytes").size());
}

TEST_F(DupeFinderTest, SizeHashSeparatesDifferentSizes) {
    create_file(test_dir / "a.txt", "aaa");
    create_file(test_dir / "b.txt", "aaaa");

    auto files = collect({test_dir / "a.txt", test_dir / "b.txt"});
    auto hasher = Registry<IHasher>::instance().create("fast64");
    ASSERT_TRUE(hasher != nullptr);

    SizeHashDuplicateFinder finder;
    EXPECT_TRUE(finder.group(files, *hasher).empty());
}

TEST_F(DupeFinderTest, SizeHashSeparatesDifferentContentSameSize) {
    create_file(test_dir / "a.txt", "aaa");
    create_file(test_dir / "b.txt", "bbb");

    auto files = collect({test_dir / "a.txt", test_dir / "b.txt"});
    auto hasher = Registry<IHasher>::instance().create("fast64");
    ASSERT_TRUE(hasher != nullptr);

    SizeHashDuplicateFinder finder;
    EXPECT_TRUE(finder.group(files, *hasher).empty());
}

TEST_F(DupeFinderTest, SizeHashCollapsesHardlinks) {
    // Alias-boundary class: two names for one inode are one file — the
    // finder must keep one representative, never a "duplicate" group.
    auto target = test_dir / "target.txt";
    create_file(target, "hardlinked content");
    std::error_code ec;
    std::filesystem::create_hard_link(target, test_dir / "link.txt", ec);
    if (ec) GTEST_SKIP() << "hardlinks unsupported here: " << ec.message();

    auto files = collect({target, test_dir / "link.txt"});
    auto hasher = Registry<IHasher>::instance().create("fast64");
    ASSERT_TRUE(hasher != nullptr);

    SizeHashDuplicateFinder finder;
    EXPECT_TRUE(finder.group(files, *hasher).empty());
}

TEST_F(DupeFinderTest, SizeHashSkipsUnknownSize) {
    // UINTMAX_MAX is the "unknown size" sentinel (cloud scanners):
    // unknowns are not groupable, and must not bucket together.
    create_file(test_dir / "a.txt", "aa");
    create_file(test_dir / "b.txt", "bb");

    auto files = collect({test_dir / "a.txt", test_dir / "b.txt"});
    for (auto& f : files) f.size = static_cast<std::uintmax_t>(-1);

    auto hasher = Registry<IHasher>::instance().create("fast64");
    ASSERT_TRUE(hasher != nullptr);

    SizeHashDuplicateFinder finder;
    EXPECT_TRUE(finder.group(files, *hasher).empty());
}

TEST_F(DupeFinderTest, SizeHashEmptyInputNoGroups) {
    auto hasher = Registry<IHasher>::instance().create("fast64");
    ASSERT_TRUE(hasher != nullptr);
    SizeHashDuplicateFinder finder;
    EXPECT_TRUE(finder.group({}, *hasher).empty());
}

TEST_F(DupeFinderTest, SizeHashDeterministicAcrossRuns) {
    // The parallel path writes hashes by index and groups in input
    // order; repeated runs must be byte-identical regardless of thread
    // scheduling.
    std::vector<std::filesystem::path> paths;
    for (int i = 0; i < 24; ++i) {
        auto p = test_dir / ("f" + std::to_string(i) + ".bin");
        create_file(p, (i % 2 == 0) ? std::string(4096, 'x') : std::string(4096, 'y'));
        paths.push_back(p);
    }
    auto files = collect(paths);
    auto hasher = Registry<IHasher>::instance().create("fast64");
    ASSERT_TRUE(hasher != nullptr);

    SizeHashDuplicateFinder finder;
    auto first = finder.group(files, *hasher);
    ASSERT_EQ(first.size(), 2u);
    for (int run = 0; run < 5; ++run) {
        auto again = finder.group(files, *hasher);
        ASSERT_EQ(again.size(), first.size());
        for (size_t g = 0; g < first.size(); ++g) {
            ASSERT_EQ(again[g].files.size(), first[g].files.size());
            EXPECT_EQ(again[g].fast64, first[g].fast64);
            EXPECT_EQ(again[g].size, first[g].size);
            for (size_t f = 0; f < first[g].files.size(); ++f) {
                EXPECT_EQ(again[g].files[f].uri, first[g].files[f].uri);
            }
        }
    }
}

TEST_F(DupeFinderTest, ByteFinderRejectsFast64Collision) {
    // fast64 samples only first/middle/last 16KB of files > 48KB, so two
    // 96KB files identical in the sampled windows but different between
    // them collide under fast64. The size+fast64 finder groups them
    // (cheap prefilter by design); the byte-verifying finder must reject.
    const std::size_t len = 96 * 1024;
    std::string a(len, 'a');
    std::string b = a;
    b[20 * 1024] = 'z'; // inside the unsampled window [16K, 40K)

    create_file(test_dir / "collide_a.bin", a);
    create_file(test_dir / "collide_b.bin", b);

    auto files = collect({test_dir / "collide_a.bin", test_dir / "collide_b.bin"});
    auto hasher = Registry<IHasher>::instance().create("fast64");
    ASSERT_TRUE(hasher != nullptr);

    SizeHashDuplicateFinder prefilter;
    auto groups = prefilter.group(files, *hasher);
    ASSERT_EQ(groups.size(), 1u) << "fast64 collision premise: sampled chunks match";

    SizeHashByteDuplicateFinder verifier;
    EXPECT_TRUE(verifier.group(files, *hasher).empty());
}

TEST_F(DupeFinderTest, ByteFinderAcceptsTrueDuplicates) {
    create_file(test_dir / "a.bin", std::string(64 * 1024, 'q'));
    create_file(test_dir / "b.bin", std::string(64 * 1024, 'q'));

    auto files = collect({test_dir / "a.bin", test_dir / "b.bin"});
    auto hasher = Registry<IHasher>::instance().create("fast64");
    ASSERT_TRUE(hasher != nullptr);

    SizeHashByteDuplicateFinder verifier;
    auto groups = verifier.group(files, *hasher);
    ASSERT_EQ(groups.size(), 1u);
    EXPECT_EQ(groups[0].files.size(), 2u);
}

TEST_F(DupeFinderTest, AdsCacheModeMatchesPlainMode) {
    // The ADS hash cache must be transparent: same groups with and
    // without it. (On volumes without ADS support the cache misses and
    // falls back to hashing — result must match either way.)
    create_file(test_dir / "a.txt", "cached bytes");
    create_file(test_dir / "b.txt", "cached bytes");
    create_file(test_dir / "c.txt", "other bytes");

    auto files = collect({test_dir / "a.txt", test_dir / "b.txt", test_dir / "c.txt"});
    auto hasher = Registry<IHasher>::instance().create("fast64");
    ASSERT_TRUE(hasher != nullptr);

    SizeHashDuplicateFinder plain(false);
    SizeHashDuplicateFinder cached(true);
    auto plain_groups = plain.group(files, *hasher);
    auto cached_groups = cached.group(files, *hasher);

    ASSERT_EQ(plain_groups.size(), cached_groups.size());
    for (size_t g = 0; g < plain_groups.size(); ++g) {
        EXPECT_EQ(plain_groups[g].fast64, cached_groups[g].fast64);
        EXPECT_EQ(plain_groups[g].files.size(), cached_groups[g].files.size());
    }
}



// ── ImageViewer / ImageHistogram Tests ───────────────────────────────────

class ImageViewerTest : public ::testing::Test {
protected:
    void SetUp() override {
        register_all_providers();
    }
};

TEST_F(ImageViewerTest, ImageInfoDefaults) {
    ImageInfo info;
    EXPECT_EQ(info.width, 0);
    EXPECT_EQ(info.height, 0);
    EXPECT_EQ(info.channels, 0);
    EXPECT_EQ(info.frame_count, 1);
    EXPECT_FALSE(info.has_alpha);
    EXPECT_FALSE(info.is_animated);
}

TEST_F(ImageViewerTest, ImageHistogramComputeEmpty) {
    std::vector<uint8_t> empty;
    // Static compute may not be implemented yet; just verify struct is usable
    ImageHistogram hist;
    EXPECT_TRUE(hist.red.bins.empty());
}

TEST_F(ImageViewerTest, ImageHistogramStructFields) {
    ImageHistogram hist;
    // Verify all channel fields exist
    (void)hist.red;
    (void)hist.green;
    (void)hist.blue;
    (void)hist.alpha;
    (void)hist.luminance;
}

TEST_F(ImageViewerTest, ChannelHistogramDefaults) {
    ChannelHistogram ch;
    EXPECT_TRUE(ch.bins.empty());
    EXPECT_EQ(ch.max_count, 0u);
    EXPECT_DOUBLE_EQ(ch.mean, 0.0);
}

TEST_F(ImageViewerTest, ImageFormatSupportDefaults) {
    ImageFormatSupport fmt;
    EXPECT_TRUE(fmt.ext.empty());
    EXPECT_TRUE(fmt.can_read);
    EXPECT_FALSE(fmt.can_write);
    EXPECT_FALSE(fmt.raw);
}

TEST_F(ImageViewerTest, SlideshowOptionsDefaults) {
    SlideshowOptions opts;
    EXPECT_DOUBLE_EQ(opts.interval_sec, 5.0);
    EXPECT_TRUE(opts.loop);
    EXPECT_FALSE(opts.random_order);
}

TEST_F(ImageViewerTest, ColorAdjustmentsDefaults) {
    ColorAdjustments adj;
    EXPECT_DOUBLE_EQ(adj.brightness, 0.0);
    EXPECT_DOUBLE_EQ(adj.contrast, 0.0);
    EXPECT_DOUBLE_EQ(adj.saturation, 0.0);
    EXPECT_DOUBLE_EQ(adj.gamma, 1.0);
    EXPECT_DOUBLE_EQ(adj.input_black, 0.0);
    EXPECT_DOUBLE_EQ(adj.input_white, 255.0);
}

// ─── ImageHistogram::compute ─────────────────────────────────────────────
// Declared with the interface but never implemented (callers died at
// link time). Pins the full stats contract: bins, max_count, mean,
// std_dev, black/white points, median — plus the defensive edges.

TEST(ImageHistogramTest, TwoToneImageProducesExactStats) {
    // 2x2 RGBA: two pixels pure black, two pure white.
    std::vector<uint8_t> rgba = {
        0, 0, 0, 255,   0, 0, 0, 255,
        255, 255, 255, 255, 255, 255, 255, 255,
    };
    auto h = fo::core::ImageHistogram::compute(rgba, 2, 2);

    // Luminance: black pixels -> bin 0, white -> bin 255.
    EXPECT_EQ(h.luminance.bins[0], 2u);
    EXPECT_EQ(h.luminance.bins[255], 2u);
    EXPECT_EQ(h.luminance.max_count, 2u);
    EXPECT_DOUBLE_EQ(h.luminance.mean, 127.5);
    EXPECT_EQ(h.luminance.black_point, 0);
    EXPECT_EQ(h.luminance.white_point, 255);
    // Median (lower-median convention): cumulative reaches 2 at bin 0.
    EXPECT_EQ(h.luminance.median, 0);

    EXPECT_EQ(h.red.bins[0], 2u);
    EXPECT_EQ(h.red.bins[255], 2u);
    EXPECT_EQ(h.alpha.max_count, 4u);  // all four alpha=255
    EXPECT_EQ(h.alpha.bins[255], 4u);
}

TEST(ImageHistogramTest, ShortBufferNeverReadsPastEnd) {
    // Claims 4x4 (64 bytes) but supplies 2 pixels: must clamp, not crash.
    std::vector<uint8_t> rgba(8, 128);
    fo::core::ImageHistogram h;
    EXPECT_NO_THROW(h = fo::core::ImageHistogram::compute(rgba, 4, 4));
    uint32_t total = 0;
    for (auto c : h.red.bins) total += c;
    EXPECT_EQ(total, 2u);
}

TEST(ImageHistogramTest, EmptyInputYieldsDefaultHistogram) {
    auto h = fo::core::ImageHistogram::compute({}, 10, 10);
    EXPECT_EQ(h.luminance.max_count, 0u);
    EXPECT_EQ(h.luminance.black_point, 0);
    EXPECT_EQ(h.luminance.white_point, 255);
    EXPECT_TRUE(h.luminance.bins.empty());

    auto zero = fo::core::ImageHistogram::compute({}, 0, 0);
    EXPECT_TRUE(zero.red.bins.empty());
}
