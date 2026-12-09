// DatabaseManager contention: two connections on one file must
// serialize briefly instead of hard-failing "database is locked"
// (concurrent CLI invocations on one --db did exactly that,
// including a migration race at startup).
#include <gtest/gtest.h>

#include "fo/core/database.hpp"

#include <filesystem>
#include <fstream>
#include <thread>

namespace {

struct DatabaseFixture : ::testing::Test {
    std::filesystem::path dir;

    void SetUp() override {
        dir = std::filesystem::temp_directory_path() /
              ("bobfilez-db-test-" + std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()));
        { std::error_code ec0; std::filesystem::remove_all(dir, ec0); }
        std::filesystem::create_directories(dir);
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

TEST_F(DatabaseFixture, ConcurrentWriterWaitsInsteadOfFailing) {
    auto path = dir / "shared.db";
    fo::core::DatabaseManager a;
    a.open(path);
    a.execute("CREATE TABLE t (v INTEGER);");

    fo::core::DatabaseManager b;
    b.open(path);

    // Hold a write transaction on A; B's insert must wait for the
    // busy timeout and then succeed, not fail instantly.
    a.execute("BEGIN IMMEDIATE;");
    a.execute("INSERT INTO t VALUES (1);");

    std::string error;
    std::thread writer([&]() {
        try {
            b.execute("INSERT INTO t VALUES (2);");
        } catch (const std::exception& e) {
            error = e.what();
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    a.execute("COMMIT;");
    writer.join();

    EXPECT_TRUE(error.empty()) << error;
    a.close();
    b.close();
}

// SQLite failures must surface as one actionable line with a short
// trailing hint -- not a raw crash-dump carrying internal SQL text
// (the old "SQL error: ... in statement: SELECT ..." form).
TEST_F(DatabaseFixture, NonDatabaseFileThrowsActionableMessage) {
    auto path = dir / "not-a-db.txt";
    {
        std::ofstream f(path);
        f << "just some text, not a sqlite file";
    }
    fo::core::DatabaseManager db;
    std::string error;
    try {
        db.open(path);
    } catch (const std::exception& e) {
        error = e.what();
    }
    EXPECT_FALSE(error.empty()) << "opening a non-database must throw";
    EXPECT_NE(error.find("not a bobfilez database"), std::string::npos)
        << error;
    EXPECT_EQ(error.find("in statement:"), std::string::npos)
        << "raw SQL must not leak: " << error;
}

TEST_F(DatabaseFixture, BadStatementDoesNotLeakSqlText) {
    auto path = dir / "clean.db";
    fo::core::DatabaseManager db;
    db.open(path);
    std::string error;
    try {
        db.execute("SELECT * FROM no_such_table_xyz;");
    } catch (const std::exception& e) {
        error = e.what();
    }
    EXPECT_FALSE(error.empty()) << "bad SQL must throw";
    EXPECT_NE(error.find("internal operation"), std::string::npos) << error;
    // The SQLite hint may name the missing object (that is the useful
    // specificity), but the raw statement text and the old
    // "in statement:" dump format must never surface.
    EXPECT_EQ(error.find("in statement:"), std::string::npos)
        << "raw SQL must not leak: " << error;
    EXPECT_EQ(error.find("SELECT *"), std::string::npos)
        << "raw statement must not leak: " << error;
    db.close();
}

} // namespace
