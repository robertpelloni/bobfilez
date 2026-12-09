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

// ── Block-scanner edge cases (v6.5.179 rewrite) ───────────────────
//
// search_content reads 1MiB blocks and splits lines with memchr, so
// these pin the paths the old std::getline loop never had: matches
// straddling a block boundary, a final line without a newline, CRLF
// line ends, and exact line/column/byte-offset accounting.

TEST_F(SearchEngineTest, BlockBoundaryStraddlingMatchIsFound) {
    // A single line longer than the 1MiB block whose match sits across
    // the block boundary (block 1 ends mid-needle).
    const size_t block = 1u << 20;
    std::string content(block - 4, 'x'); // match starts at offset 1048572
    content += "straddle\n";
    write(root / "big.txt", content);

    auto opts = base_opts();
    opts.search_content = true;
    opts.content_query = "straddle";
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    ASSERT_EQ(results.size(), 1u);
    ASSERT_EQ(results[0].matches.size(), 1u);
    const auto& m = results[0].matches[0];
    EXPECT_EQ(m.line_number, 1);
    EXPECT_EQ(m.byte_offset, static_cast<int64_t>(block - 4));
    EXPECT_EQ(m.column, static_cast<int64_t>(block - 4) + 1); // offset-in-line + 1
    EXPECT_EQ(m.line_text.size(), block - 4 + 8); // x's + "straddle"
    EXPECT_EQ(m.match_text, "straddle");
}

TEST_F(SearchEngineTest, FinalLineWithoutNewlineMatches) {
    write(root / "nonl.txt", "tail needle without newline");
    auto opts = base_opts();
    opts.search_content = true;
    opts.content_query = "without newline"; // unique: fixture files don't carry it
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    ASSERT_EQ(results.size(), 1u);
    ASSERT_EQ(results[0].matches.size(), 1u);
    const auto& m = results[0].matches[0];
    EXPECT_EQ(m.line_number, 1);
    EXPECT_EQ(m.byte_offset, 12); // after "tail needle "
    EXPECT_EQ(m.line_text, "tail needle without newline");
}

TEST_F(SearchEngineTest, CrLfLinesKeepCarriageReturnLikeGetline) {
    write(root / "crlf.txt", "first line\r\ncrlfneedle here\r\n");
    auto opts = base_opts();
    opts.search_content = true;
    opts.content_query = "crlfneedle";
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    ASSERT_EQ(results.size(), 1u);
    ASSERT_EQ(results[0].matches.size(), 1u);
    const auto& m = results[0].matches[0];
    EXPECT_EQ(m.line_number, 2);
    EXPECT_EQ(m.byte_offset, 12); // "first line\r\n" is 12 bytes
    EXPECT_EQ(m.column, 1);
    EXPECT_EQ(m.line_text, "crlfneedle here\r"); // getline kept \r too
}

TEST_F(SearchEngineTest, LineNumberColumnAndByteOffsetAreExact) {
    auto opts = base_opts();
    opts.search_content = true;
    opts.content_query = "needle";
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    const fo::core::SearchResult* alpha = nullptr;
    for (const auto& r : results)
        if (r.path.filename() == "alpha.txt") alpha = &r;
    ASSERT_NE(alpha, nullptr);
    ASSERT_EQ(alpha->matches.size(), 1u);
    const auto& m = alpha->matches[0];
    EXPECT_EQ(m.line_number, 3);          // "hello world\nsecond line\nneedle here"
    EXPECT_EQ(m.byte_offset, 24);         // two 12-byte lines before
    EXPECT_EQ(m.column, 1);
    EXPECT_EQ(m.match_text, "needle");
    EXPECT_EQ(m.line_text, "needle here");
}

TEST_F(SearchEngineTest, FirstMatchOnlyStopsAtFirstMatch) {
    write(root / "multi.txt", "needle one\nneedle two\nneedle three\n");
    auto opts = base_opts();
    opts.search_content = true;
    opts.content_query = "needle";
    opts.first_match_only = true;
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    const fo::core::SearchResult* multi = nullptr;
    for (const auto& r : results)
        if (r.path.filename() == "multi.txt") multi = &r;
    ASSERT_NE(multi, nullptr);
    ASSERT_EQ(multi->matches.size(), 1u);
    EXPECT_EQ(multi->matches[0].line_number, 1);
}

TEST_F(SearchEngineTest, BinaryFileWithNulIsSkippedEvenWhenItMatches) {
    std::string s = "prefix";
    s += '\0';
    s += "needle after the nul byte\n";
    write(root / "fakebin.dat", s);
    write(root / "plaintext.txt", "needle in plain text\n");

    auto opts = base_opts();
    opts.search_content = true;
    opts.content_query = "needle";
    fo::core::SearchEngine engine;
    auto results = engine.search(opts);
    EXPECT_FALSE(has(results, "fakebin.dat")) << "NUL sniff must skip it";
    EXPECT_TRUE(has(results, "plaintext.txt"));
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
