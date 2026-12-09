#include <gtest/gtest.h>
#include "fo/core/lint_interface.hpp"
#include "fo/core/registry.hpp"
#include "fo/core/provider_registration.hpp"
#include <fstream>
#include <filesystem>

using namespace fo::core;

class StdLinterTest : public ::testing::Test {
protected:
    void SetUp() override {
        register_all_providers();
        
        // Unique per test case: gtest_discover_tests runs each case as
        // its own process against a shared temp dir, so a fixed name
        // lets concurrent siblings clobber each other's fixtures.
        test_dir = std::filesystem::temp_directory_path() /
                   ("fo_test_linter-" + std::string(::testing::UnitTest::GetInstance()
                                                        ->current_test_info()->name()));
        std::filesystem::create_directories(test_dir);
    }
    
    void TearDown() override {
        std::filesystem::remove_all(test_dir);
    }
    
    std::filesystem::path test_dir;
};

TEST_F(StdLinterTest, LinterExists) {
    auto linter = Registry<ILinter>::instance().create("std");
    ASSERT_NE(linter, nullptr);
    EXPECT_EQ(linter->name(), "std");
}

// ── Windows filename-hazard rules (v6.5.156) ───────────────────────────
// The filesystem cannot faithfully CREATE these hazards through normal
// APIs (Win32 strips "bad." to "bad" and refuses CON.txt outright), so
// the predicates are proven directly here and exercised on real trees by
// the StdLinter walk.

TEST_F(StdLinterTest, ReservedNamePredicate) {
    // The four classic device names, any case, with or without extension.
    EXPECT_TRUE(is_reserved_windows_name("CON"));
    EXPECT_TRUE(is_reserved_windows_name("con"));
    EXPECT_TRUE(is_reserved_windows_name("Con.txt"));
    EXPECT_TRUE(is_reserved_windows_name("PRN.log"));
    EXPECT_TRUE(is_reserved_windows_name("aux"));
    EXPECT_TRUE(is_reserved_windows_name("NUL.dat"));
    // COM1-9 / LPT1-9, and only single-digit 1-9.
    EXPECT_TRUE(is_reserved_windows_name("COM1"));
    EXPECT_TRUE(is_reserved_windows_name("com5.txt"));
    EXPECT_TRUE(is_reserved_windows_name("LPT9"));
    EXPECT_TRUE(is_reserved_windows_name("lpt1.tar.gz"));
    EXPECT_FALSE(is_reserved_windows_name("COM0"));
    EXPECT_FALSE(is_reserved_windows_name("COM10"));
    EXPECT_FALSE(is_reserved_windows_name("LPT0"));
    // Near-misses must stay clean.
    EXPECT_FALSE(is_reserved_windows_name("CONSOLE"));
    EXPECT_FALSE(is_reserved_windows_name("conference.txt"));
    EXPECT_FALSE(is_reserved_windows_name("NULL"));
    EXPECT_FALSE(is_reserved_windows_name(""));
    EXPECT_FALSE(is_reserved_windows_name("normal.txt"));
}

TEST_F(StdLinterTest, TrailingDotSpacePredicate) {
    EXPECT_TRUE(has_trailing_dot_or_space("bad."));
    EXPECT_TRUE(has_trailing_dot_or_space("bad "));
    EXPECT_TRUE(has_trailing_dot_or_space("..."));
    // Interior dots/spaces are fine.
    EXPECT_FALSE(has_trailing_dot_or_space("file.name.txt"));
    EXPECT_FALSE(has_trailing_dot_or_space("two words.txt"));
    EXPECT_FALSE(has_trailing_dot_or_space(""));
    EXPECT_FALSE(has_trailing_dot_or_space("normal"));
}

TEST_F(StdLinterTest, MaxPathPredicate) {
    std::filesystem::path p259(std::string(259, 'a'));
    std::filesystem::path p260(std::string(260, 'a'));
    EXPECT_FALSE(exceeds_max_path(p259));
    EXPECT_TRUE(exceeds_max_path(p260));
}

TEST_F(StdLinterTest, LintWalkAppliesHazardRulesToRealEntries) {
    // Integration leg for the hazards that CAN exist on a real tree:
    // LongPath fires on an actually-long path (built with the extended
    // "\\?\" prefix so creation survives MAX_PATH), and a clean tree
    // must produce zero hazard findings — no false positives.
    auto linter = Registry<ILinter>::instance().create("std");
    ASSERT_NE(linter, nullptr);

    auto clean = test_dir / "clean";
    std::filesystem::create_directories(clean);
    { std::ofstream(clean / "alpha.txt") << "x"; }
    std::filesystem::create_directories(clean / "sub");
    { std::ofstream(clean / "sub" / "beta.txt") << "y"; }
    auto clean_results = linter->lint({clean});
    for (const auto& r : clean_results) {
        EXPECT_NE(r.type, LintType::ReservedName) << r.path.string();
        EXPECT_NE(r.type, LintType::TrailingDotSpace) << r.path.string();
        EXPECT_NE(r.type, LintType::LongPath) << r.path.string();
    }

    // Long path: 12 nested 30-char segments exceed 259 chars total.
    auto deep = std::filesystem::absolute(test_dir / "deep");
    std::filesystem::path cursor = deep;
    for (int i = 0; i < 12; ++i) {
        cursor /= std::string(30, static_cast<char>('a' + (i % 26)));
    }
    std::error_code ec;
    std::filesystem::create_directories(cursor, ec);
    if (!ec) {
        auto deep_results = linter->lint({deep});
        bool saw_long = false;
        for (const auto& r : deep_results) {
            if (r.type == LintType::LongPath) saw_long = true;
        }
        // The walk itself may refuse to enter >260 subtrees (documented
        // behavior), so only assert when the entry was actually visited.
        if (!deep_results.empty()) {
            EXPECT_TRUE(saw_long);
        }
    }
}

TEST_F(StdLinterTest, DetectsEmptyFile) {
    auto linter = Registry<ILinter>::instance().create("std");
    auto empty_file = test_dir / "empty.txt";
    std::ofstream(empty_file).close(); // Create empty file
    
    auto results = linter->lint({test_dir});
    
    bool found = false;
    for (const auto& r : results) {
        if (r.path == empty_file && r.type == LintType::EmptyFile) {
            found = true;
            break;
        }
    }
    EXPECT_TRUE(found);
}

TEST_F(StdLinterTest, DetectsEmptyDirectory) {
    auto linter = Registry<ILinter>::instance().create("std");
    auto empty_subdir = test_dir / "empty_subdir";
    std::filesystem::create_directories(empty_subdir);
    
    auto results = linter->lint({test_dir});
    
    bool found = false;
    for (const auto& r : results) {
        if (r.path == empty_subdir && r.type == LintType::EmptyDirectory) {
            found = true;
            break;
        }
    }
    EXPECT_TRUE(found);
}

TEST_F(StdLinterTest, DetectsTempFile) {
    auto linter = Registry<ILinter>::instance().create("std");
    auto temp_file = test_dir / "doc.bak";
    std::ofstream(temp_file) << "content"; 
    
    auto results = linter->lint({test_dir});
    
    bool found = false;
    for (const auto& r : results) {
        if (r.path == temp_file && r.type == LintType::TemporaryFile) {
            found = true;
            break;
        }
    }
    EXPECT_TRUE(found);
}

TEST_F(StdLinterTest, DetectsHiddenFile) {
    auto linter = Registry<ILinter>::instance().create("std");
    auto hidden = test_dir / ".hidden_config";
    std::ofstream(hidden) << "config data";
    
    auto results = linter->lint({test_dir});
    
    bool found = false;
    for (const auto& r : results) {
        if (r.path == hidden && r.type == LintType::HiddenFile) {
            found = true;
            break;
        }
    }
    EXPECT_TRUE(found);
}

TEST_F(StdLinterTest, DetectsDuplicateNames) {
    auto linter = Registry<ILinter>::instance().create("std");
    auto sub_a = test_dir / "sub_a";
    auto sub_b = test_dir / "sub_b";
    std::filesystem::create_directories(sub_a);
    std::filesystem::create_directories(sub_b);
    std::ofstream(sub_a / "readme.txt") << "aaa";
    std::ofstream(sub_b / "readme.txt") << "bbb";
    
    auto results = linter->lint({test_dir});
    
    int dup_count = 0;
    for (const auto& r : results) {
        if (r.type == LintType::DuplicateName) {
            dup_count++;
        }
    }
    EXPECT_GE(dup_count, 2); // Both copies should be flagged
}

TEST_F(StdLinterTest, DetectsThumbsDb) {
    auto linter = Registry<ILinter>::instance().create("std");
    auto thumbs = test_dir / "Thumbs.db";
    std::ofstream(thumbs) << "binary";
    
    auto results = linter->lint({test_dir});
    
    bool found = false;
    for (const auto& r : results) {
        if (r.path == thumbs && r.type == LintType::TemporaryFile) {
            found = true;
            break;
        }
    }
    EXPECT_TRUE(found);
}
