// Provider registry: the explicit-registration contract that keeps
// providers from being linker-dropped out of fo_core.lib.
#include <gtest/gtest.h>

#include "fo/core/audio_fingerprint_interface.hpp"
#include "fo/core/classification_interface.hpp"
#include "fo/core/interfaces.hpp"
#include "fo/core/lint_interface.hpp"
#include "fo/core/ocr_interface.hpp"
#include "fo/core/omni_oracle_interface.hpp"
#include "fo/core/omniflow_engine_interface.hpp"
#include "fo/core/autonomous_sync_interface.hpp"

#include <cstdlib>

#include <filesystem>
#include <fstream>
#include "fo/core/perceptual_hash_interface.hpp"
#include "fo/core/provider_registration.hpp"
#include "fo/core/registry.hpp"
#include "fo/core/video_hash_interface.hpp"

#include <algorithm>

namespace {

bool contains(const std::vector<std::string>& names, const std::string& want) {
    return std::find(names.begin(), names.end(), want) != names.end();
}

struct RegistryFixture : ::testing::Test {
    static void SetUpTestSuite() { fo::core::register_all_providers(); }
};

TEST_F(RegistryFixture, CoreProvidersRegistered) {
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::IFileScanner>::instance().names(), "std"));
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::IHasher>::instance().names(), "fast64"));
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::IHasher>::instance().names(), "sha256"));
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::ILinter>::instance().names(), "std"));
    // "dhash" is OpenCV-backed; asserted under FO_HAVE_OPENCV below.
}

#ifdef FO_HAVE_OPENCV
TEST_F(RegistryFixture, PerceptualHashersRegisteredWhenOpenCVPresent) {
    // Pins the explicit register_perceptual_opencv() path: a TU-local static
    // registrar was linker-dropped in the JUCE demo tree (dhash missing).
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::IPerceptualHasher>::instance().names(), "dhash"));
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::IPerceptualHasher>::instance().names(), "phash"));
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::IPerceptualHasher>::instance().names(), "ahash"));
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::IPerceptualHasher>::instance().names(), "opencv"));
}
#endif

#ifdef FO_HAVE_FFMPEG
TEST_F(RegistryFixture, VideoHasherRegisteredWhenFFmpegPresent) {
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::IVideoHasher>::instance().names(), "ffmpeg"));
}
#endif

#if defined(FO_HAVE_CHROMAPRINT) && defined(FO_HAVE_FFMPEG)
TEST_F(RegistryFixture, AudioFingerprinterRegisteredWhenChromaprintPresent) {
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::IAudioFingerprinter>::instance().names(), "chromaprint"));
}
#endif

TEST_F(RegistryFixture, VaultManagerRegistered) {
    // The C API creates the vault through this registry
    // (fo_bobfilez_vault_initialize); registration must be explicit via
    // register_all_providers(), not a TU-local static initializer.
    EXPECT_TRUE(contains(fo::core::Registry<fo::core::IVaultManager>::instance().names(), "aes256_gcm"));
    EXPECT_NE(fo::core::Registry<fo::core::IVaultManager>::instance().create("aes256_gcm"), nullptr);
}

TEST_F(RegistryFixture, OracleDoesNotFabricateAnswers) {
    // OmniOracle Phase-1 RAG answers from a real file scan. Honesty rules:
    //  - empty queries get guidance, never invented citations
    //  - queries that match nothing say so; citations stay empty
    //  - citations that do exist must point at files that really exist
    auto oracle = fo::core::Registry<fo::core::IOmniOracle>::instance().create("default");
    ASSERT_NE(oracle, nullptr);

    // Empty query: guidance only, no citations.
    const auto empty_res = oracle->ask("");
    EXPECT_TRUE(empty_res.citations.empty());

    // Hermetic scan root: isolate the RAG walk in a temp dir so the
    // answer cannot depend on the repo checkout.
    const auto root = std::filesystem::temp_directory_path() /
        ("bobfilez-oracle-test-" + std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()));
    { std::error_code ec0; std::filesystem::remove_all(root, ec0); }
    std::filesystem::create_directories(root);
    const auto planted = root / "zzplant-unique-ledger.txt";
    { std::ofstream out(planted); out << "zzplant unique ledger balance 42"; }

    const auto old_cwd = std::filesystem::current_path();
    std::filesystem::current_path(root);

    // Non-matching query: must say nothing found, and must not invent citations.
    const auto miss = oracle->ask("quuxnomatch-xyzzy-plugh");
    EXPECT_TRUE(miss.citations.empty());
    EXPECT_NE(miss.answer_text.find("couldn't find"), std::string::npos);

    // Matching query: every citation must reference a file that exists,
    // and the planted file must be among the citations.
    const auto hit = oracle->ask("zzplant unique ledger");
    bool planted_cited = false;
    for (const auto& c : hit.citations) {
        std::error_code ec1;
        EXPECT_TRUE(std::filesystem::exists(c.file_path, ec1));
        if (c.file_path == planted) planted_cited = true;
    }
    EXPECT_TRUE(planted_cited);

    std::filesystem::current_path(old_cwd);
    { std::error_code ec2; std::filesystem::remove_all(root, ec2); }
}

TEST_F(RegistryFixture, FlowFailurePropagates) {
    // A workflow whose action fails (here: target_dir is under a regular
    // file, so it can never be created) must report failure, not success.
    auto flow = fo::core::Registry<fo::core::IOmniFlowEngine>::instance().create("default");
    ASSERT_NE(flow, nullptr);
    const auto dir = std::filesystem::temp_directory_path() /
                     ("bobfilez-flow-test-" + std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()));
    { std::error_code ec0; std::filesystem::remove_all(dir, ec0); }
    std::filesystem::create_directories(dir);
    const auto payload = dir / "payload.txt";
    { std::ofstream(payload) << "x"; }
    const auto blocker = dir / "blocker";
    { std::ofstream(blocker) << "not a directory"; }

    fo::core::Workflow wf;
    wf.id = "test-flow-fail";
    wf.name = "Failing move";
    wf.is_active = true;
    wf.nodes.push_back({"t1", "Trigger.Manual", fo::core::FlowNodeType::Trigger, {}});
    wf.nodes.push_back({"a1", "Action.MoveTo", fo::core::FlowNodeType::Action,
                        {{"target_dir", (blocker / "sub").string()}}});
    wf.connections.push_back({"t1", "out", "a1", "in"});
    flow->register_workflow(wf);

    EXPECT_FALSE(flow->execute_workflow("test-flow-fail", payload));
    // The payload must not have been moved by the failed action.
    EXPECT_TRUE(std::filesystem::exists(payload));
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

TEST_F(RegistryFixture, FlowMoveToRefusesExistingDestination) {
    // Action.MoveTo must not silently overwrite an existing file at
    // the destination (MSVC rename replaces). The run fails and both
    // files keep their bytes.
    auto flow = fo::core::Registry<fo::core::IOmniFlowEngine>::instance().create("default");
    ASSERT_NE(flow, nullptr);
    const auto dir = std::filesystem::temp_directory_path() /
                     ("bobfilez-flow-guard-" + std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()));
    { std::error_code ec0; std::filesystem::remove_all(dir, ec0); }
    std::filesystem::create_directories(dir / "dest");
    const auto payload = dir / "report.txt";
    { std::ofstream(payload) << "new-bytes"; }
    { std::ofstream(dir / "dest" / "report.txt") << "old-bytes"; }

    fo::core::Workflow wf;
    wf.id = "test-flow-guard";
    wf.name = "Guarded move";
    wf.is_active = true;
    wf.nodes.push_back({"t1", "Trigger.Manual", fo::core::FlowNodeType::Trigger, {}});
    wf.nodes.push_back({"a1", "Action.MoveTo", fo::core::FlowNodeType::Action,
                        {{"target_dir", (dir / "dest").string()}}});
    wf.connections.push_back({"t1", "out", "a1", "in"});
    flow->register_workflow(wf);

    EXPECT_FALSE(flow->execute_workflow("test-flow-guard", payload));
    EXPECT_TRUE(std::filesystem::exists(payload));
    std::ifstream in(dir / "dest" / "report.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    EXPECT_EQ(ss.str(), "old-bytes");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

TEST_F(RegistryFixture, SyncStatusUnknownWithoutActivity) {
    // A fresh sync service used to unconditionally report
    // "In Sync: Yes". With nothing tracked it must say unknown.
#ifdef _WIN32
    _putenv_s("BOBFILEZ_SYNC_DB", "bobfilez-sync-test-nonexistent.db");
#else
    setenv("BOBFILEZ_SYNC_DB", "bobfilez-sync-test-nonexistent.db", 1);
#endif
    auto sync = fo::core::Registry<fo::core::IAutonomousSyncService>::instance().create("default");
    ASSERT_NE(sync, nullptr);
    const auto status = sync->check_sync_status();
    EXPECT_FALSE(status.is_in_sync);
    EXPECT_FALSE(status.last_error.empty());
#ifdef _WIN32
    _putenv_s("BOBFILEZ_SYNC_DB", "");
#else
    unsetenv("BOBFILEZ_SYNC_DB");
#endif
}

TEST_F(RegistryFixture, UnknownProviderCreatesNull) {
    EXPECT_EQ(fo::core::Registry<fo::core::IFileScanner>::instance().create("does-not-exist"), nullptr);
}

} // namespace
