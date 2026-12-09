#include <gtest/gtest.h>
#include "fo/core/omniclerk_interface.hpp"
#include "fo/core/registry.hpp"
#include "fo/core/file_watcher_interface.hpp"
#include <filesystem>
#include <fstream>
#include <thread>
#include <chrono>

using namespace fo::core;

class OmniClerkWatcherTest : public ::testing::Test {
protected:
    std::filesystem::path inbox;
    std::filesystem::path archive;

    void SetUp() override {
        // Unique per test case: gtest_discover_tests runs each case as
        // its own process in a shared CWD, so fixed dir names let a
        // concurrent sibling's TearDown remove_all() this test's
        // fixtures mid-run (the old parallel-gate interference class).
        auto base = std::filesystem::temp_directory_path() /
                    ("bobfilez-clerk-" + std::string(::testing::UnitTest::GetInstance()
                                                         ->current_test_info()->name()));
        inbox = base / "test_inbox";
        archive = base / "test_archive";
        std::filesystem::create_directories(inbox);
        std::filesystem::create_directories(archive);
    }

    void TearDown() override {
        std::filesystem::remove_all(inbox);
        std::filesystem::remove_all(archive);
    }
};

TEST_F(OmniClerkWatcherTest, RealTimeTrigger) {
    auto clerk = Registry<IOmniClerkEngine>::instance().create("default");
    ASSERT_NE(clerk, nullptr);

    clerk->start_listener(inbox, archive);

    // Give watcher time to start
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // Create a new file in the inbox
    std::filesystem::path test_file = inbox / "new_document.pdf";
    {
        std::ofstream ofs(test_file);
        ofs << "Test document content for OCR simulation.";
        ofs.flush();
    }

    // Poll instead of one fixed sleep: debounce is 1s and processing
    // ~1.2s on an idle box, but under parallel test load the watcher
    // startup and debounce slip well past any fixed deadline - a
    // single-shot check turned that scheduling noise into a false
    // failure. Bounded polling keeps the same assertion while
    // tolerating load; the bound is generous but finite.
    bool found = false;
    for (int i = 0; i < 150 && !found; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        for (auto& rec : clerk->get_processing_history()) {
            if (rec.original_path.filename() == "new_document.pdf") {
                found = true;
                break;
            }
        }
    }

    auto history = clerk->get_processing_history();
    EXPECT_GE(history.size(), 1);
    EXPECT_TRUE(found);

    clerk->stop_listener();
}
