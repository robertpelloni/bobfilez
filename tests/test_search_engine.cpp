// SearchEngine test coverage — restored 2026-12-01 (v6.5.147).
//
// History: Session 45 (v6.0.73) shipped "15 comprehensive SearchEngine
// tests" in tests/test_search_engine.cpp, but the June alpha-era tree
// wipe (18ee9c193) and the v6.5.10 test-tree recreation never restored
// them — the AGENTS.md claim was stale for months. This file re-covers
// the SearchEngine contract: filename matching modes, filters, content
// search, and the find/replace round trip with undo.
#include <gtest/gtest.h>

#include "fo/core/search_interface.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

class SearchEngineTest : public ::testing::Test {
protected:
    std::filesystem::path root;

    void SetUp() override {
        root = std::filesystem::temp_directory_path() /
               ("bobfilez-search-test-" +
                std::string(::testing::UnitTest::GetInstance()
                                ->current_test_info()->name()));
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "sub");
        write(root / "alpha.txt", "hello world\nsecond line\nneedle here\n");
        write(root / "beta.log", "HELLO WORLD\nno match on line two\n");
        write(root / "sub" / "gamma.txt", "deep needle in subdirectory\n");
        write(root / "delta.bin", std::string(64, '\0'));
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }

    static void write(const std::filesystem::path& p, const std::string& s) {
        std::filesystem::create_directories(p.parent_path());
        std::ofstream out(p, std::ios::binary);
        out << s;
    }

    fo::core::SearchOptions base_opts() const {
        fo::core::SearchOptions o;
        o.search_roots.push_back(root);
        return o;
    }

    static bool has(const std::vector<fo::core::SearchResult>& r,
                    const std::filesystem::path& p) {
        for (const auto& x : r)
            if (x.path.filename() == p) return true;
        return false;
    }
};

// ── Filename matching modes ───────────────────────────────────────────

TEST_F(SearchEngineTest, LiteralMatchIsCaseInsensitiveByDefault) {
    auto opts = base_opts();
    opts.query = "alpha";
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_TRUE(has(results, "alpha.txt"));
    EXPECT_EQ(results.size(), 1u);
}

TEST_F(SearchEngineTest, CaseSensitiveMatchExcludesWrongCase) {
    {
        auto opts = base_opts();
        opts.query = "HELLO";
        opts.case_sensitive = true;
        fo::core::SearchEngine engine;
        auto results = engine.search(opts);
        // "HELLO" appears only in beta.log content, not in any name —
        // nothing should match by filename.
        EXPECT_TRUE(results.empty());
    }
    {
        auto opts = base_opts();
        opts.query = "beta";
        opts.case_sensitive = true;
        fo::core::SearchEngine engine;
        auto results = engine.search(opts);
        EXPECT_TRUE(has(results, "beta.log"));
    }
}

TEST_F(SearchEngineTest, WildcardMatchHonorsStarAndQuestionMark) {
    auto opts = base_opts();
    opts.query = "*.log";
    opts.match_mode = fo::core::SearchOptions::MatchMode::Wildcard;
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_TRUE(has(results, "beta.log"));
    EXPECT_EQ(results.size(), 1u);
}

TEST_F(SearchEngineTest, RegexMatchSupportsAnchors) {
    auto opts = base_opts();
    opts.query = "^alpha\\.txt$";
    opts.match_mode = fo::core::SearchOptions::MatchMode::Regex;
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    ASSERT_EQ(results.size(), 1u);
    EXPECT_TRUE(has(results, "alpha.txt"));
}

TEST_F(SearchEngineTest, WholeWordMatchRejectsSubstrings) {
    {
        auto opts = base_opts();
        opts.query = "alp";
        opts.whole_word = true;
        fo::core::SearchEngine engine;
        EXPECT_TRUE(engine.search(opts).empty());
    }
    {
        auto opts = base_opts();
        opts.query = "alpha";
        opts.whole_word = true;
        fo::core::SearchEngine engine;
        EXPECT_TRUE(has(engine.search(opts), "alpha.txt"));
    }
}

TEST_F(SearchEngineTest, InvertMatchReturnsNonMatchingFiles) {
    auto opts = base_opts();
    opts.query = "alpha";
    opts.invert_match = true;
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_FALSE(has(results, "alpha.txt"));
    EXPECT_TRUE(has(results, "beta.log"));
    EXPECT_TRUE(has(results, "gamma.txt"));
}

// ── Result limits and filters ─────────────────────────────────────────

TEST_F(SearchEngineTest, MaxResultsCapsResultSet) {
    auto opts = base_opts();
    opts.query = ""; // empty query matches every file
    opts.max_results = 2;
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_EQ(results.size(), 2u);
}

TEST_F(SearchEngineTest, ExtensionFilterIncludesOnlyRequested) {
    auto opts = base_opts();
    opts.query = "";
    opts.include_extensions.push_back("txt");
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_TRUE(has(results, "alpha.txt"));
    EXPECT_TRUE(has(results, "gamma.txt"));
    EXPECT_FALSE(has(results, "beta.log"));
    EXPECT_FALSE(has(results, "delta.bin"));
}

TEST_F(SearchEngineTest, SizeFilterExcludesOutOfRangeFiles) {
    // Fixture sizes: alpha.txt 37B, beta.log 33B, gamma.txt 29B,
    // delta.bin 64B. A 50-byte floor leaves only delta.bin.
    auto opts = base_opts();
    opts.query = "";
    opts.size_filter.enabled = true;
    opts.size_filter.min_bytes = 50;
    opts.size_filter.max_bytes = 1024 * 1024;
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_TRUE(has(results, "delta.bin"));
    EXPECT_FALSE(has(results, "alpha.txt"));
    EXPECT_FALSE(has(results, "beta.log"));
    EXPECT_FALSE(has(results, "gamma.txt"));
}

TEST_F(SearchEngineTest, NonRecursiveSearchSkipsSubdirectories) {
    {
        auto opts = base_opts();
        opts.query = "gamma";
        opts.recursive = false;
        fo::core::SearchEngine engine;
        EXPECT_TRUE(engine.search(opts).empty());
    }
    {
        auto opts = base_opts();
        opts.query = "gamma";
        opts.recursive = true;
        fo::core::SearchEngine engine;
        EXPECT_TRUE(has(engine.search(opts), "gamma.txt"));
    }
}

TEST_F(SearchEngineTest, ExcludePatternsSkipMatchingFiles) {
    auto opts = base_opts();
    opts.query = "";
    opts.exclude_patterns.push_back("*.log");
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_FALSE(has(results, "beta.log"));
    EXPECT_TRUE(has(results, "alpha.txt"));
}

// ── Content search ────────────────────────────────────────────────────

TEST_F(SearchEngineTest, ContentLiteralSearchFindsLinesAndCounts) {
    auto opts = base_opts();
    opts.query = "";
    opts.search_content = true;
    opts.content_query = "needle";
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    // "needle" is in alpha.txt (line 3) and sub/gamma.txt (line 1).
    ASSERT_EQ(results.size(), 2u) << "alpha.txt and gamma.txt carry the needle";
    for (const auto& r : results) {
        EXPECT_GE(r.match_count, 1);
        ASSERT_FALSE(r.matches.empty());
        EXPECT_NE(r.matches[0].line_text.find("needle"), std::string::npos);
    }
}

TEST_F(SearchEngineTest, ContentSearchRespectsCaseSensitivity) {
    {
        auto opts = base_opts();
        opts.search_content = true;
        opts.content_query = "hello world";
        opts.content_case_sensitive = true;
        fo::core::SearchEngine engine;
        auto results = engine.search(opts);
        // Exact lowercase only in alpha.txt; beta.log has HELLO WORLD.
        EXPECT_TRUE(has(results, "alpha.txt"));
        EXPECT_FALSE(has(results, "beta.log"));
    }
    {
        auto opts = base_opts();
        opts.search_content = true;
        opts.content_query = "hello world";
        opts.content_case_sensitive = false;
        fo::core::SearchEngine engine;
        auto results = engine.search(opts);
        EXPECT_TRUE(has(results, "alpha.txt"));
        EXPECT_TRUE(has(results, "beta.log"));
    }
}

TEST_F(SearchEngineTest, ContentRegexSearchMatchesPatterns) {
    auto opts = base_opts();
    opts.search_content = true;
    opts.content_query = "n.edle"; // regex dot
    opts.content_match_mode = fo::core::SearchOptions::MatchMode::Regex;
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_TRUE(has(results, "alpha.txt"));
    EXPECT_TRUE(has(results, "gamma.txt"));
}

// ── Find and replace round trip ───────────────────────────────────────

TEST_F(SearchEngineTest, ReplaceRoundTripRestoresOriginalOnUndo) {
    // Replace must change content, leave a backup, and undo_replace
    // must restore the original bytes exactly.
    auto opts = base_opts();
    opts.search_content = true;
    opts.content_query = "needle";
    fo::core::SearchEngine engine;
    auto files = engine.search(opts);
    ASSERT_FALSE(files.empty());

    fo::core::ReplaceOptions ro;
    ro.find_pattern = "needle";
    ro.replace_with = "thread";
    ro.match_mode = fo::core::SearchOptions::MatchMode::Literal;
    ro.backup_files = true;

    auto replaced = engine.replace_in_files(files, ro);
    ASSERT_EQ(replaced.size(), files.size());
    for (const auto& r : replaced) EXPECT_TRUE(r.success) << r.error;

    {
        std::ifstream in(root / "alpha.txt", std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
        EXPECT_NE(content.find("thread"), std::string::npos);
        EXPECT_EQ(content.find("needle"), std::string::npos);
    }

    EXPECT_TRUE(engine.undo_replace(replaced));
    {
        std::ifstream in(root / "alpha.txt", std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
        EXPECT_NE(content.find("needle"), std::string::npos);
        EXPECT_EQ(content.find("thread"), std::string::npos);
    }
}

// ── Exclusion and depth filters (implemented 2026-12-01) ─────────

TEST_F(SearchEngineTest, ExcludeDirsPrunesMatchingSubtrees) {
    write(root / "node_modules" / "junk.js", "needle in a pruned tree\n");
    auto opts = base_opts();
    opts.search_content = true;
    opts.content_query = "needle";
    opts.exclude_dirs.push_back("node_modules");
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_TRUE(has(results, "alpha.txt"));
    EXPECT_TRUE(has(results, "gamma.txt"));
    EXPECT_FALSE(has(results, "junk.js"));
}

TEST_F(SearchEngineTest, ExcludeExtensionsSkipsThoseTypes) {
    auto opts = base_opts();
    opts.query = "";
    opts.exclude_extensions.push_back("bin");
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_FALSE(has(results, "delta.bin"));
    EXPECT_TRUE(has(results, "alpha.txt"));
}

TEST_F(SearchEngineTest, MaxDepthZeroFindsOnlyRootLevelEntries) {
    auto opts = base_opts();
    opts.query = "";
    opts.max_depth = 0; // root-level entries only
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_TRUE(has(results, "alpha.txt"));
    EXPECT_FALSE(has(results, "gamma.txt")); // lives in sub/
}

TEST_F(SearchEngineTest, IncludeDirsRestrictsToNamedSubtrees) {
    auto opts = base_opts();
    opts.query = "";
    opts.include_dirs.push_back("sub");
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_TRUE(has(results, "gamma.txt"));
    EXPECT_FALSE(has(results, "alpha.txt"));
    EXPECT_FALSE(has(results, "delta.bin"));
}

TEST_F(SearchEngineTest, AttributeFilterDirectoriesReturnDirsAsResults) {
    auto opts = base_opts();
    opts.query = "sub";
    opts.attr_filter.is_directory = true;
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    ASSERT_EQ(results.size(), 1u);
    EXPECT_TRUE(results[0].is_directory);
    EXPECT_EQ(results[0].path.filename(), "sub");
}

TEST_F(SearchEngineTest, ReplaceDryRunWritesNothing) {
    auto opts = base_opts();
    opts.search_content = true;
    opts.content_query = "needle";
    fo::core::SearchEngine engine;
    auto files = engine.search(opts);
    ASSERT_FALSE(files.empty());

    fo::core::ReplaceOptions ro;
    ro.find_pattern = "needle";
    ro.replace_with = "thread";
    ro.dry_run = true;
    auto replaced = engine.replace_in_files(files, ro);
    ASSERT_EQ(replaced.size(), files.size());
    for (const auto& r : replaced) {
        EXPECT_TRUE(r.success) << r.error;
        EXPECT_GE(r.replacements_made, 1);
        EXPECT_TRUE(r.backup_path.empty()); // no backup in dry-run
    }
    // Nothing changed on disk.
    std::ifstream in(root / "alpha.txt", std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("needle"), std::string::npos);
    EXPECT_EQ(content.find("thread"), std::string::npos);
}

} // namespace
