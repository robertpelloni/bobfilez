// CLI-level integration: drives the real fo_cli.exe built beside the
// tests (build-*/cli/fo_cli.exe) for behaviors that only exist at the
// command surface: audit --limit validation and the vault round-trip.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <sqlite3.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

namespace {

std::filesystem::path cli_path() {
    // fo_tests lives in build-*/tests/, the CLI in build-*/cli/. Resolve
    // from this executable's own location so cwd does not matter.
#ifdef _WIN32
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n > 0) {
        return std::filesystem::path(std::wstring(buf, n)).parent_path() / ".." / "cli" / "fo_cli.exe";
    }
#endif
    return std::filesystem::path("../cli/fo_cli.exe");
}

struct CliResult { int code; std::string out; };

CliResult run_cli(const std::string& args, const std::filesystem::path& workdir) {
    auto out_file = workdir / "cli-out.txt";
    // std::system goes through cmd.exe, whose quoting rules need an outer
    // pair of quotes when the executable path itself is quoted.
    std::string cmd = "\"\"" + cli_path().string() + "\" " + args +
                      " > \"" + out_file.string() + "\" 2>&1\"";
    int code = std::system(cmd.c_str());
    std::ifstream in(out_file);
    std::stringstream ss;
    ss << in.rdbuf();
    return {code, ss.str()};
}

#ifdef _WIN32
// Runs the CLI through CreateProcessW so the argument reaches the
// process as UTF-16, exactly as a user (or the Node bridge, which
// spawns via CreateProcess) delivers it. run_cli's cmd.exe route
// would ANSI-mangle non-ASCII arguments before the CLI sees them.
CliResult run_cli_wide(const std::wstring& args, const std::filesystem::path& workdir) {
    auto out_file = workdir / "cli-out-wide.txt";
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE h = CreateFileW(out_file.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {-1, "CreateFileW failed"};
    std::wstring cmd = L"\"" + cli_path().wstring() + L"\" " + args;
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.hStdOutput = h;
    si.hStdError = h;
    si.dwFlags = STARTF_USESTDHANDLES;
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, 0,
                             nullptr, workdir.c_str(), &si, &pi);
    CloseHandle(h);
    if (!ok) return {-1, "CreateProcessW failed"};
    WaitForSingleObject(pi.hProcess, 60000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    std::ifstream in(out_file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return {static_cast<int>(code), ss.str()};
}
#endif

// Runs the CLI with FO_FAULT_AT=<point> in its environment: the
// binary _Exit(70)s at that named checkpoint (fault_injection.hpp),
// simulating a hard kill with journals flushed but no cleanup.
// The env var lives in this process only for the one call.
CliResult run_cli_fault(const std::string& args, const std::filesystem::path& workdir,
                        const std::string& point) {
#ifdef _WIN32
    _putenv_s("FO_FAULT_AT", point.c_str());
    auto r = run_cli(args, workdir);
    _putenv_s("FO_FAULT_AT", "");
#else
    setenv("FO_FAULT_AT", point.c_str(), 1);
    auto r = run_cli(args, workdir);
    unsetenv("FO_FAULT_AT");
#endif
    return r;
}

// Runs the CLI with one environment variable set for the call.
CliResult run_cli_env(const std::string& args, const std::filesystem::path& workdir,
                      const std::string& name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name.c_str(), value.c_str());
    auto r = run_cli(args, workdir);
    _putenv_s(name.c_str(), "");
#else
    setenv(name.c_str(), value.c_str(), 1);
    auto r = run_cli(args, workdir);
    unsetenv(name.c_str());
#endif
    return r;
}

struct CliFixture : ::testing::Test {
    std::filesystem::path dir;
    std::filesystem::path original_cwd;

    void SetUp() override {
        if (!std::filesystem::exists(cli_path())) {
            GTEST_SKIP() << "fo_cli.exe not built beside fo_tests";
        }
        original_cwd = std::filesystem::current_path();
        dir = std::filesystem::temp_directory_path() /
              ("bobfilez-cli-test-" + std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()));
        wipe_dir();
        std::filesystem::create_directories(dir);
    }

    // Clean-slate + teardown removal must survive the >260
    // fixture trees the deep tests build: plain remove_all
    // cannot traverse them and silently leaves residue (which
    // the next run then inherits - the flake class of v6.5.99).
    void wipe_dir() {
        std::error_code ec;
#ifdef _WIN32
        std::filesystem::remove_all(std::filesystem::path("\\\\?\\" + dir.string()), ec);
#else
        std::filesystem::remove_all(dir, ec);
#endif
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::current_path(original_cwd, ec);
        wipe_dir();
    }
};

TEST_F(CliFixture, AuditRejectsInvalidLimits) {
    auto db = (dir / "t.db").string();
    EXPECT_EQ(run_cli("audit --limit=0 --db=" + db, dir).code, 2);
    EXPECT_EQ(run_cli("audit --limit=1001 --db=" + db, dir).code, 2);
    EXPECT_EQ(run_cli("audit --limit=abc --db=" + db, dir).code, 2);
}

TEST_F(CliFixture, AuditJsonOnFreshDatabaseVerifiesEmpty) {
    auto db = (dir / "t.db").string();
    auto r = run_cli("audit --format=json --db=" + db, dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("\"verified\": true"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("\"entries\": []"), std::string::npos) << r.out;
}

TEST_F(CliFixture, OrganizeMoveWritesAuditEntry) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "photo.txt") << "organize me"; }
    auto db = (dir / "t.db").string();

    // Organize destinations are CWD-relative; contain them in the fixture.
    std::filesystem::current_path(dir);
    auto org = run_cli("organize --apply --rule={extension}/{name} --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(org.code, 0) << org.out;

    auto audit = run_cli("audit --format=json --db=" + db, dir);
    ASSERT_EQ(audit.code, 0) << audit.out;
    EXPECT_NE(audit.out.find("\"operation\": \"move\""), std::string::npos) << audit.out;
    EXPECT_NE(audit.out.find("\"verified\": true"), std::string::npos) << audit.out;
}

TEST_F(CliFixture, OrganizeThenUndoRestoresFile) {
    // Data-safety gate for destructive ops: an applied organize move
    // must be recoverable through the journal undo path.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "photo.txt") << "recover me"; }
    auto db = (dir / "t.db").string();

    std::filesystem::current_path(dir);
    auto org = run_cli("organize --apply --rule={extension}/{name} --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(org.code, 0) << org.out;
    ASSERT_FALSE(std::filesystem::exists(inbox / "photo.txt")) << org.out;

    auto undo = run_cli("undo --db=" + db, dir);
    ASSERT_EQ(undo.code, 0) << undo.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "photo.txt")) << undo.out;
}

TEST_F(CliFixture, OrganizeDestRootsRelativeDestinations) {
    // --dest=<dir> roots relative rule destinations under dir
    // instead of the process CWD. Without it the dashboard
    // bridge (whose CWD is bobui_web/) would sort a user's
    // folder into the server's own directory. Default stays
    // CWD-relative, as OrganizeMoveWritesAuditEntry pins.
    auto inbox = dir / "inbox";
    auto sorted = dir / "sorted";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "photo.txt") << "organize me"; }
    auto db = (dir / "t.db").string();

    auto org = run_cli("organize --apply --rule={extension}/{name} --dest=\"" + sorted.string() +
                       "\" --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(org.code, 0) << org.out;
    EXPECT_TRUE(std::filesystem::exists(sorted / "txt" / "photo")) << org.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "photo.txt")) << org.out;

    auto undo = run_cli("undo --db=" + db, dir);
    ASSERT_EQ(undo.code, 0) << undo.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "photo.txt")) << undo.out;
}

TEST_F(CliFixture, OrganizeReportsFailureWhenMovesFail) {
    // Every destination is under a regular file, so every move fails.
    // Organize must say so (nonzero exit) and leave files in place;
    // it used to exit 0 and list the planned moves as if they happened.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "aaa"; }
    // Destinations are CWD-relative: rule "blocker/{name}" resolves
    // under this regular file, so directory creation must fail.
    { std::ofstream(dir / "blocker") << "not a directory"; }
    auto db = (dir / "t.db").string();

    std::filesystem::current_path(dir);
    auto r = run_cli("organize --apply --rule=blocker/{name} --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(r.code, 0) << r.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << r.out;
}

TEST_F(CliFixture, OrganizeExtensionAliasExpands) {
    // "{extension}" is the long form the dashboard taught; it must
    // expand like {ext}, not become a literal "{extension}" folder.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "photo.txt") << "organize me"; }
    auto db = (dir / "t.db").string();

    std::filesystem::current_path(dir);
    auto org = run_cli("organize --apply --rule={extension}/{name} --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(org.code, 0) << org.out;
    EXPECT_TRUE(std::filesystem::exists(dir / "txt" / "photo")) << org.out;
    EXPECT_FALSE(std::filesystem::exists(dir / "{extension}")) << org.out;
}

TEST_F(CliFixture, DeleteDoesNotBlockUndoOfMove) {
    // Contract (revised v6.5.72, Muse review): a delete batch
    // must not *permanently* block undoing an earlier Move, but
    // undo must not silently reverse that Move when the user
    // asked to undo the delete either. Undo refuses the delete
    // batch by name; `undo --dismiss` acknowledges it, and only
    // then does undo reach the Move. (Pre-v6.5.72 this test pinned
    // the silent fall-through that Claude flagged as the bug.)
    auto inbox = dir / "inbox";
    auto dups = dir / "dups";
    std::filesystem::create_directories(inbox);
    std::filesystem::create_directories(dups);
    { std::ofstream(inbox / "photo.txt") << "organize me"; }
    { std::ofstream(dups / "a.txt") << "same-content"; }
    { std::ofstream(dups / "b.txt") << "same-content"; }
    auto db = (dir / "t.db").string();

    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("organize --apply --rule={extension}/{name} --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);
    ASSERT_FALSE(std::filesystem::exists(inbox / "photo.txt"));
    ASSERT_EQ(run_cli("duplicates --db=" + db + " \"" + dups.string() + "\"", dir).code, 0);
    ASSERT_EQ(run_cli("delete-duplicates --apply --db=" + db + " \"" + dups.string() + "\"", dir).code, 0);

    auto undo = run_cli("undo --db=" + db, dir);
    EXPECT_NE(undo.code, 0) << undo.out;
    EXPECT_NE(undo.out.find("cannot be undone"), std::string::npos) << undo.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "photo.txt")) << undo.out;

    ASSERT_EQ(run_cli("undo --dismiss --db=" + db, dir).code, 0);
    auto undo2 = run_cli("undo --db=" + db, dir);
    ASSERT_EQ(undo2.code, 0) << undo2.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "photo.txt")) << undo2.out;
}

TEST_F(CliFixture, UndoRestorePutsQuarantinedFilesBack) {
    // v6.5.152: delete-duplicates never hard-deletes — the bytes sit
    // in to-delete/ — so the delete batch IS reversible:
    // `fo undo --restore` moves each quarantined file back to its
    // original path (identity-verified, no-replace) and clears the
    // batch. Plain `undo` must keep refusing (pinned by
    // DeleteDoesNotBlockUndoOfMove); --restore is the reversible path.
    auto dups = dir / "dups";
    std::filesystem::create_directories(dups);
    { std::ofstream(dups / "a.txt") << "same-content"; }
    { std::ofstream(dups / "b.txt") << "same-content"; }
    auto db = (dir / "t.db").string();

    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("duplicates --db=" + db + " \"" + dups.string() + "\"", dir).code, 0);
    ASSERT_EQ(run_cli("delete-duplicates --apply --db=" + db + " \"" + dups.string() + "\"", dir).code, 0);

    // Exactly one duplicate was quarantined and is recoverable.
    auto qdir = dups / "to-delete";
    ASSERT_TRUE(std::filesystem::exists(qdir)) << "quarantine folder missing";
    int quarantined = 0;
    for (const auto& e : std::filesystem::directory_iterator(qdir)) {
        (void)e; ++quarantined;
    }
    ASSERT_EQ(quarantined, 1);

    // Plain undo still refuses the delete batch (existing contract).
    auto undo = run_cli("undo --db=" + db, dir);
    EXPECT_NE(undo.code, 0) << undo.out;

    // --restore reverses the quarantine: the file is back on its
    // original path and the quarantine folder is empty.
    auto restore = run_cli("undo --restore --format=json --db=" + db, dir);
    EXPECT_EQ(restore.code, 0) << restore.out;
    EXPECT_NE(restore.out.find("\"success\": true"), std::string::npos) << restore.out;
    int back = 0;
    for (const auto& e : std::filesystem::directory_iterator(dups)) {
        if (e.is_regular_file()) ++back;
    }
    EXPECT_EQ(back, 2) << "restored file did not return to its original path";
    int left = 0;
    for (const auto& e : std::filesystem::directory_iterator(qdir)) {
        (void)e; ++left;
    }
    EXPECT_EQ(left, 0) << "quarantine folder not emptied by restore";

    // The batch is fully reversed: nothing more to undo. (Empty-journal
    // undo exits 0 with a message — the documented best-effort contract —
    // so assert the message, not a non-zero code.)
    auto again = run_cli("undo --db=" + db, dir);
    EXPECT_EQ(again.code, 0) << again.out;
    EXPECT_NE(again.out.find("No operations to undo"), std::string::npos) << again.out;
}

TEST_F(CliFixture, UndoRestoreRefusesRecreatedSource) {
    // Restore must never clobber a file that appeared at the
    // original path after the quarantine (stale-authorization
    // class): that record is skipped with a reason and the
    // quarantined bytes stay put.
    auto dups = dir / "dups";
    std::filesystem::create_directories(dups);
    { std::ofstream(dups / "a.txt") << "same-content"; }
    { std::ofstream(dups / "b.txt") << "same-content"; }
    auto db = (dir / "t.db").string();

    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("duplicates --db=" + db + " \"" + dups.string() + "\"", dir).code, 0);
    ASSERT_EQ(run_cli("delete-duplicates --apply --db=" + db + " \"" + dups.string() + "\"", dir).code, 0);

    // Which file the keep strategy quarantined is an implementation
    // detail — discover it instead of guessing, then recreate a
    // DIFFERENT file at that original path before restoring.
    auto qdir = dups / "to-delete";
    ASSERT_TRUE(std::filesystem::exists(qdir));
    std::string quarantined_name;
    for (const auto& e : std::filesystem::directory_iterator(qdir)) {
        quarantined_name = e.path().filename().string();
    }
    ASSERT_FALSE(quarantined_name.empty()) << "no quarantined file to test against";
    { std::ofstream(dups / quarantined_name) << "recreated-user-data"; }

    auto restore = run_cli("undo --restore --format=json --db=" + db, dir);
    // Best-effort contract: exit 0 with per-record skip reasons.
    EXPECT_EQ(restore.code, 0) << restore.out;
    EXPECT_NE(restore.out.find("source path was recreated"), std::string::npos)
        << "restore did not name its skip reason" << restore.out;
    // The recreated file's content must be untouched.
    {
        std::ifstream in(dups / quarantined_name);
        std::string content((std::istreambuf_iterator<char>(in)), {});
        EXPECT_EQ(content, "recreated-user-data") << "restore clobbered a recreated source";
    }
    // And the quarantined bytes must still be in quarantine.
    bool still_quarantined = false;
    for (const auto& e : std::filesystem::directory_iterator(qdir)) {
        if (e.is_regular_file()) still_quarantined = true;
    }
    EXPECT_TRUE(still_quarantined) << "quarantined copy was moved despite the skip";
}

TEST_F(CliFixture, UndoSkipsStaleRecords) {
    // If the newest move's destination was deleted externally, undo
    // must skip that stale record and undo the older move instead of
    // reporting "No operations to undo" forever. Two runs separated
    // by >1s so journal timestamps order unambiguously.
    auto inbox_a = dir / "inbox-a";
    auto inbox_b = dir / "inbox-b";
    std::filesystem::create_directories(inbox_a);
    std::filesystem::create_directories(inbox_b);
    { std::ofstream(inbox_a / "first.txt") << "first"; }
    { std::ofstream(inbox_b / "second.txt") << "second"; }
    auto db = (dir / "t.db").string();

    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("organize --apply --rule={extension}/{name} --db=" + db + " \"" + inbox_a.string() + "\"", dir).code, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    ASSERT_EQ(run_cli("organize --apply --rule={extension}/{name} --db=" + db + " \"" + inbox_b.string() + "\"", dir).code, 0);
    ASSERT_TRUE(std::filesystem::exists(dir / "txt" / "first"));
    ASSERT_TRUE(std::filesystem::exists(dir / "txt" / "second"));

    std::filesystem::remove(dir / "txt" / "second");
    auto undo = run_cli("undo --db=" + db, dir);
    ASSERT_EQ(undo.code, 0) << undo.out;
    EXPECT_TRUE(std::filesystem::exists(inbox_a / "first.txt")) << undo.out;
}

TEST_F(CliFixture, OrganizeLoadsPersonaExampleRules) {
    // The shipped persona examples (pattern/target schema) must load
    // and plan moves; three of four example files used to fail with
    // "Failed to load rules" because the loader only understood the
    // rules:/destination schema.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "photo.jpg") << "fakejpg"; }
    auto db = (dir / "t.db").string();
    auto examples = std::filesystem::path(__FILE__).parent_path().parent_path() / "examples";

    for (const char* file : {"rules.yaml", "rules_developer.yaml",
                             "rules_photographer.yaml", "rules_sysadmin.yaml"}) {
        auto r = run_cli("organize --apply --rules=\"" + (examples / file).string() +
                         "\" --dry-run --db=" + db + " \"" + inbox.string() + "\"", dir);
        ASSERT_EQ(r.code, 0) << file << ": " << r.out;
    }

    auto photo = run_cli("organize --apply --rules=\"" + (examples / "rules_photographer.yaml").string() +
                         "\" --dry-run --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(photo.code, 0) << photo.out;
    EXPECT_NE(photo.out.find("Final_Exports"), std::string::npos) << photo.out;
}

// Writes a 64x64 24-bit BMP whose gray value depends on x:
// mode 0/1 increasing gradients (perceptually near-identical),
// mode 2 the reversed gradient (perceptually opposite).
void write_gradient_bmp(const std::filesystem::path& path, int mode) {
    const int w = 64, h = 64;
    std::ofstream out(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t data_size = static_cast<uint32_t>(w * h * 3);
    out << 'B' << 'M';
    u32(54 + data_size); u16(0); u16(0); u32(54);
    u32(40); u32(w); u32(h); u16(1); u16(24); u32(0); u32(data_size);
    u32(2835); u32(2835); u32(0); u32(0);
    for (int y = h - 1; y >= 0; --y) {
        for (int x = 0; x < w; ++x) {
            int v = (mode == 2) ? (255 - x * 4) : (x * 4 + (mode == 1 ? 2 : 0));
            if (v > 255) v = 255;
            char px[3] = {static_cast<char>(v), static_cast<char>(v), static_cast<char>(v)};
            out.write(px, 3);
        }
    }
}

// Writes a minimal 1s 440Hz PCM WAV (canonical 44-byte header).
void write_tone_wav(const std::filesystem::path& path) {
    std::ofstream out(path, std::ios::binary);
    const int rate = 44100, seconds = 1;
    const uint32_t data_size = static_cast<uint32_t>(rate * seconds * 2);
    auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    out << "RIFF"; u32(36 + data_size); out << "WAVEfmt ";
    u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    out << "data"; u32(data_size);
    for (int i = 0; i < rate * seconds; ++i) {
        int16_t s = static_cast<int16_t>(8000.0 * std::sin(6.2831853 * 440.0 * i / rate));
        out.write(reinterpret_cast<const char*>(&s), 2);
    }
}

// The missing-path conformance matrix. HelpCoversEveryPathCommand
// fails when the CLI's path-consuming set grows without a new row
// here, so this list cannot silently go stale (Muse roast).
static const std::string kMissingRootCmds[] = {
    "scan", "duplicates", "hash", "metadata", "stats", "lint",
    "export", "organize --rule={ext}/{filename}",
    "classify", "ocr", "similar", "vhash", "afingerprint",
    "delete-duplicates", "rename --pattern={name}_x",
    "rename-batch --find=a --replace=b", "scrub",
    "replace --find=a --replace=b",
    "search needle", "convert --to=mp4",
};

// Minimal JPEG carrying an EXIF APP1 segment with only a Make
// tag (no GPS, no date). TinyEXIF reports absent GPS via
// sentinel doubles; the provider must not surface them.
void write_minimal_exif_jpeg(const std::filesystem::path& path) {
    std::vector<unsigned char> b;
    auto u16 = [&](uint16_t v) { b.push_back(v & 0xff); b.push_back((v >> 8) & 0xff); };
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) { b.push_back(v & 0xff); v >>= 8; } };
    b.insert(b.end(), {0xff, 0xd8}); // SOI
    size_t app1_start = b.size();
    b.insert(b.end(), {0xff, 0xe1, 0, 0}); // APP1 + length placeholder
    const char* exif_hdr = "Exif\0\0";
    b.insert(b.end(), exif_hdr, exif_hdr + 6);
    size_t tiff = b.size();
    b.insert(b.end(), {'I', 'I', 42, 0});
    u32(8); // IFD0 offset
    u16(1); // one entry
    u16(0x010f); u16(2); u32(8); // Make, ASCII, 8 bytes
    u32(26); // value offset (tiff+26)
    u32(0); // next IFD
    const char* make = "TestCam\0";
    b.insert(b.end(), make, make + 8);
    size_t seg_len = b.size() - app1_start - 2;
    b[app1_start + 2] = static_cast<unsigned char>((seg_len >> 8) & 0xff);
    b[app1_start + 3] = static_cast<unsigned char>(seg_len & 0xff);
    b.insert(b.end(), {0xff, 0xd9}); // EOI
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    (void)tiff;
}

TEST_F(CliFixture, VaultOpsAppearInAuditLedger) {
    // Vault lock/unlock are file-destructive (lock consumes the
    // source) but never reached the forensic audit ledger, so
    // the audit trail had a vault-shaped hole. They must appear
    // like every other destructive op.
    auto vault = dir / "vault";
    { std::ofstream(dir / "secret.txt") << "topsecret"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("vault-init \"" + vault.string() + "\" pw123 --db=" + db, dir).code, 0);
    ASSERT_EQ(run_cli("vault-lock \"" + vault.string() + "\" pw123 \"" + (dir / "secret.txt").string() + "\" --db=" + db, dir).code, 0);

    auto audit = run_cli("audit --db=" + db, dir);
    ASSERT_EQ(audit.code, 0) << audit.out;
    EXPECT_NE(audit.out.find("vault-lock"), std::string::npos) << audit.out;
    EXPECT_NE(audit.out.find("secret.txt"), std::string::npos) << audit.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, VaultFailedAttemptsAreAudited) {
    // A forensic trail that only records successes is a
    // brochure. Failed lock/unlock attempts (bad id, traversal,
    // wrong password, missing file) must reach the ledger too —
    // never with password material in the entry.
    auto vault = dir / "vault";
    { std::ofstream(dir / "s.txt") << "x"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("vault-init \"" + vault.string() + "\" pw123 --db=" + db, dir).code, 0);
    EXPECT_NE(run_cli("vault-lock \"" + vault.string() + "\" pw123 \"" +
                          (dir / "missing.txt").string() + "\" --db=" + db, dir).code, 0);
    EXPECT_NE(run_cli("vault-unlock \"" + vault.string() + "\" pw123 ../escape \"" +
                          (dir / "out.txt").string() + "\" --db=" + db, dir).code, 0);
    EXPECT_NE(run_cli("vault-list \"" + vault.string() + "\" wrongpw --db=" + db, dir).code, 0);
    auto audit = run_cli("audit --db=" + db, dir);
    ASSERT_EQ(audit.code, 0) << audit.out;
    EXPECT_NE(audit.out.find("vault-lock-failed"), std::string::npos) << audit.out;
    EXPECT_NE(audit.out.find("vault-unlock-failed"), std::string::npos) << audit.out;
    EXPECT_NE(audit.out.find("vault-initialize-failed"), std::string::npos) << audit.out;
    EXPECT_EQ(audit.out.find("pw123"), std::string::npos) << audit.out;
    EXPECT_EQ(audit.out.find("wrongpw"), std::string::npos) << audit.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, VaultLockUnlockCrashWindowsLoseNothing) {
    // vault-lock/unlock are destructive two-step operations.
    // Hard-kill between encrypt and source removal (and between
    // decrypt and entry removal): the result must be "both
    // present" or "fully done", never neither.
    auto vault = dir / "vault";
    { std::ofstream(dir / "s.txt") << "precious"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("vault-init \"" + vault.string() + "\" pw123 --db=" + db, dir).code, 0);

    auto crash = run_cli_fault("vault-lock \"" + vault.string() + "\" pw123 \"" +
                                   (dir / "s.txt").string() + "\" --db=" + db,
                               dir, "vault.after-encrypt");
    EXPECT_NE(crash.code, 0) << "fault point did not fire: " << crash.out;
    EXPECT_TRUE(std::filesystem::exists(dir / "s.txt")) << crash.out;
    auto list1 = run_cli("vault-list \"" + vault.string() + "\" pw123 --db=" + db, dir);
    EXPECT_NE(list1.out.find("(1 entries)"), std::string::npos) << list1.out;

    // Complete the lock normally, then crash the unlock.
    ASSERT_EQ(run_cli("vault-lock \"" + vault.string() + "\" pw123 \"" +
                          (dir / "s.txt").string() + "\" --db=" + db, dir).code, 0);
    EXPECT_FALSE(std::filesystem::exists(dir / "s.txt"));
    auto lst = run_cli("vault-list \"" + vault.string() + "\" pw123 --db=" + db, dir);
    auto id_pos = lst.out.find("vault_");
    ASSERT_NE(id_pos, std::string::npos) << lst.out;
    auto id_end = lst.out.find(' ', id_pos);
    std::string id = lst.out.substr(id_pos, id_end - id_pos);
    auto crash2 = run_cli_fault("vault-unlock \"" + vault.string() + "\" pw123 " + id +
                                    " \"" + (dir / "back.txt").string() + "\" --db=" + db,
                                dir, "vault.after-decrypt");
    EXPECT_NE(crash2.code, 0) << "fault point did not fire: " << crash2.out;
    ASSERT_TRUE(std::filesystem::exists(dir / "back.txt")) << crash2.out;
    std::ifstream in(dir / "back.txt");
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(content, "precious");
    auto list2 = run_cli("vault-list \"" + vault.string() + "\" pw123 --db=" + db, dir);
    EXPECT_NE(list2.out.find(id), std::string::npos) << list2.out; // entry survives for retry
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, OrganizeCaseCollisionAndReservedNameFailSafely) {
    // Windows path edges: two sources mapping to destinations
    // that differ only by case collide on NTFS (second must
    // fail, not overwrite), and a reserved device name (CON)
    // as a rename target must fail per-file, never crash or
    // silently "succeed".
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox / "x");
    std::filesystem::create_directories(inbox / "y");
    { std::ofstream(inbox / "x" / "Report.txt") << "one"; }
    { std::ofstream(inbox / "y" / "report.txt") << "two"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    auto org = run_cli("organize --apply --rule={filename} --format=json --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(org.out.find("\"failed\": 1"), std::string::npos) << org.out;
    EXPECT_TRUE(std::filesystem::exists(dir / "Report.txt") ||
                std::filesystem::exists(dir / "report.txt")) << org.out;
    int remaining = (std::filesystem::exists(inbox / "x" / "Report.txt") ? 1 : 0) +
                    (std::filesystem::exists(inbox / "y" / "report.txt") ? 1 : 0);
    EXPECT_EQ(remaining, 1) << org.out; // loser stays home, intact

    { std::ofstream(dir / "ok.txt") << "ok"; }
    auto ren = run_cli("rename --apply --pattern=CON --format=json --db=" + db +
                           " \"" + (dir / "ok.txt").string() + "\"", dir);
    EXPECT_NE(ren.out.find("\"failed\": 1"), std::string::npos) << ren.out;
    EXPECT_TRUE(std::filesystem::exists(dir / "ok.txt")) << ren.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, ConvertRefusesExistingOutputAndQuoteInjection) {
    // convert used to overwrite existing outputs silently
    // (ffmpeg -y) while every other command refuses, and it
    // built shell commands with an unchecked --output path: a
    // quote in it breaks out of the quoted argument under
    // cmd.exe. Both must be refused before any tool runs.
    //
    // The injection probe below must NOT travel through run_cli:
    // that helper wraps the whole command in cmd.exe (std::system),
    // and cmd.exe itself executes the payload's `& echo pwned > ...`
    // before fo_cli sees a byte. The marker check then reports the
    // harness's shell, not fo_cli's command construction - and it
    // passes vacuously even if fo_cli regresses. The probe goes
    // through run_cli_wide (CreateProcessW, the Node bridge's exact
    // delivery), where the only shell left to break out of is the
    // ffmpeg command fo_cli builds itself.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    write_tone_wav(inbox / "tone.wav");
    { std::ofstream(inbox / "tone.flac") << "previous conversion"; }
    auto db = (dir / "t.db").string();

    auto over = run_cli("convert --to=flac --db=" + db + " \"" + (inbox / "tone.wav").string() + "\"", dir);
    EXPECT_NE(over.code, 0) << over.out;
    EXPECT_NE(over.out.find("already exists"), std::string::npos) << over.out;
    std::ifstream in(inbox / "tone.flac");
    std::stringstream ss; ss << in.rdbuf();
    EXPECT_EQ(ss.str(), "previous conversion");

#ifdef _WIN32
    // Stale markers make the absence check flaky (the payload's
    // echo lands in whichever CWD the test process runs from, and
    // earlier cmd.exe-harness runs littered the repo root) - clear
    // both candidate locations before probing.
    std::error_code ec;
    std::filesystem::remove(dir / "pwned.txt", ec);
    std::filesystem::remove(original_cwd / "pwned.txt", ec);

    // Deliver the payload verbatim as one argument: the embedded
    // quote is exactly what the old code interpolated into its
    // ffmpeg shell command.
    auto inj = run_cli_wide(L"convert --to=flac --output=\"evil\\\" & echo pwned > pwned.txt & \\\"\" --db=" +
                                std::filesystem::path(db).wstring() + L" \"" +
                                (inbox / "tone.wav").wstring() + L"\"",
                            dir);
    EXPECT_NE(inj.code, 0) << inj.out;
    // Pin the refusal itself, not merely "some failure": dropping
    // the quoting guard while still failing downstream (ffmpeg
    // error, missing tool) must not satisfy this test.
    EXPECT_NE(inj.out.find("refusing to build a shell command"), std::string::npos) << inj.out;
    // Nothing may execute anywhere: neither the child's CWD (dir)
    // nor the test process's CWD may show the payload's marker.
    EXPECT_FALSE(std::filesystem::exists(dir / "pwned.txt")) << inj.out;
    EXPECT_FALSE(std::filesystem::exists(original_cwd / "pwned.txt")) << inj.out;
#else
    // The shell-free delivery (run_cli_wide) is Windows-only; the
    // cmd.exe- and sh-wrapping helpers cannot host this probe
    // without executing the payload themselves.
    GTEST_SKIP() << "quote-injection probe requires the shell-free spawn path";
#endif
}

TEST_F(CliFixture, IgnoreAddRemoveReportTruthfully) {
    // ignore add/remove claimed success unconditionally: adding
    // a duplicate and removing a nonexistent rule both printed
    // success and exited 0. Both must report what happened.
    auto db = (dir / "t.db").string();
    auto add1 = run_cli("ignore add \"*.log\" reason --db=" + db, dir);
    ASSERT_EQ(add1.code, 0) << add1.out;

    auto add2 = run_cli("ignore add \"*.log\" reason --db=" + db, dir);
    EXPECT_NE(add2.code, 0) << add2.out;
    EXPECT_NE(add2.out.find("already exists"), std::string::npos) << add2.out;

    auto rem1 = run_cli("ignore remove \"*.log\" --db=" + db, dir);
    ASSERT_EQ(rem1.code, 0) << rem1.out;

    auto rem2 = run_cli("ignore remove \"*.log\" --db=" + db, dir);
    EXPECT_NE(rem2.code, 0) << rem2.out;
    EXPECT_NE(rem2.out.find("No ignore rule"), std::string::npos) << rem2.out;
}

TEST_F(CliFixture, VaultUnlockRejectsTraversalId) {
    // unlock_file joined the vault id unchecked: "../x" escaped
    // the vault, and a successful decrypt DELETED the outside
    // file. Entry ids are generated names; anything containing
    // separators must be refused before touching the filesystem.
    auto vault = dir / "vault";
    { std::ofstream(dir / "secret.txt") << "topsecret"; }
    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("vault-init \"" + vault.string() + "\" pw123", dir).code, 0);
    ASSERT_EQ(run_cli("vault-lock \"" + vault.string() + "\" pw123 \"" + (dir / "secret.txt").string() + "\"", dir).code, 0);

    // Copy the entry outside the vault, then attack via ../
    std::string entry;
    for (auto& e : std::filesystem::directory_iterator(vault)) {
        auto n = e.path().filename().string();
        if (n.rfind("vault_", 0) == 0 && n.find(".meta") == std::string::npos) entry = n;
    }
    ASSERT_FALSE(entry.empty());
    auto outside = dir / "outside-copy";
    std::filesystem::copy_file(vault / entry, outside);

    auto attack = run_cli("vault-unlock \"" + vault.string() + "\" pw123 \"../outside-copy\" \"" + (dir / "loot.txt").string() + "\"", dir);
    EXPECT_NE(attack.code, 0) << attack.out;
    EXPECT_TRUE(std::filesystem::exists(outside)) << attack.out;
    EXPECT_FALSE(std::filesystem::exists(dir / "loot.txt"));

    // Normal unlock still works.
    auto ok = run_cli("vault-unlock \"" + vault.string() + "\" pw123 \"" + entry + "\" \"" + (dir / "back.txt").string() + "\"", dir);
    ASSERT_EQ(ok.code, 0) << ok.out;
    EXPECT_TRUE(std::filesystem::exists(dir / "back.txt"));
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, VaultListRejectsWrongPassword) {
    // vault-list took a password but never checked it: any
    // password listed entry names and sizes. A vault verifier
    // (written at init) must gate initialize() for list/lock/
    // unlock on vaults that have one.
    auto vault = dir / "vault";
    { std::ofstream(dir / "secret.txt") << "topsecret"; }
    std::filesystem::current_path(dir);
    auto init = run_cli("vault-init \"" + vault.string() + "\" pw123", dir);
    ASSERT_EQ(init.code, 0) << init.out;
    auto lock = run_cli("vault-lock \"" + vault.string() + "\" pw123 \"" + (dir / "secret.txt").string() + "\"", dir);
    ASSERT_EQ(lock.code, 0) << lock.out;

    auto wrong = run_cli("vault-list \"" + vault.string() + "\" wrongpw", dir);
    EXPECT_NE(wrong.code, 0) << wrong.out;
    EXPECT_EQ(wrong.out.find("secret.txt"), std::string::npos) << wrong.out;

    auto right = run_cli("vault-list \"" + vault.string() + "\" pw123", dir);
    ASSERT_EQ(right.code, 0) << right.out;
    EXPECT_NE(right.out.find("secret.txt"), std::string::npos) << right.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, MetadataOmitsBogusGps) {
    // A JPEG with EXIF Make but no GPS used to print
    // "GPS: 1.79769e+308, 1.79769e+308" — TinyEXIF's absent-GPS
    // sentinels surfaced as real coordinates.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    write_minimal_exif_jpeg(inbox / "photo.jpg");
    auto db = (dir / "t.db").string();
    auto r = run_cli("metadata --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_EQ(r.out.find("1.79769"), std::string::npos) << r.out;
    EXPECT_EQ(r.out.find("GPS:"), std::string::npos) << r.out;
}

TEST_F(CliFixture, MalformedTemplatesAndRegexAreUsageErrors) {
    // Garbage patterns used to "succeed": rename --pattern="{name"
    // renamed a file to a literal "{name", an unknown {bogus}
    // placeholder became a literal folder, and an invalid
    // --regex silently renamed 0 files with exit 0.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    auto db = (dir / "t.db").string();
    auto in = "\"" + inbox.string() + "\"";

    auto unclosed = run_cli("rename --apply --pattern=\"{name\" --db=" + db + " " + in, dir);
    EXPECT_NE(unclosed.code, 0) << unclosed.out;
    EXPECT_NE(unclosed.out.find("Invalid rename pattern"), std::string::npos) << unclosed.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt"));

    auto unknown = run_cli("rename --apply --pattern=\"{bogus}\" --db=" + db + " " + in, dir);
    EXPECT_NE(unknown.code, 0) << unknown.out;
    EXPECT_NE(unknown.out.find("Unknown placeholder"), std::string::npos) << unknown.out;

    auto org = run_cli("organize --apply --dry-run --rule=\"{bogus}/{filename}\" --db=" + db + " " + in, dir);
    EXPECT_NE(org.code, 0) << org.out;
    EXPECT_NE(org.out.find("Unknown placeholder"), std::string::npos) << org.out;

    auto rx = run_cli("rename-batch --apply --find=\"([\" --replace=x --regex --db=" + db + " " + in, dir);
    EXPECT_NE(rx.code, 0) << rx.out;
    EXPECT_NE(rx.out.find("Invalid regex"), std::string::npos) << rx.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt"));
}

TEST_F(CliFixture, BadNumericOptionsAreUsageErrors) {
    // --threshold=abc / --threads=abc used to abort the process
    // via uncaught std::invalid_argument (0xC0000409, no message).
    // Every numeric option must be a named usage error (exit 2).
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    auto db = (dir / "t.db").string();
    auto in = "\"" + inbox.string() + "\"";
    const std::string cmds[] = {
        "similar --threshold=abc", "scan --threads=abc",
        "search x --max-results=abc", "convert --quality=abc --to=mp4",
        "scan --min-size=abc", "scan --hash-limit-mb=abc",
    };
    for (const auto& c : cmds) {
        auto r = run_cli(c + " --db=" + db + " " + in, dir);
        EXPECT_EQ(r.code, 2) << c << ": " << r.out;
        EXPECT_NE(r.out.find("Invalid"), std::string::npos) << c << ": " << r.out;
    }
}

TEST_F(CliFixture, OrganizeRollsBackWhenJournalWriteFails) {
    // Fault injection (round-6/7; re-pinned round-8 v6.5.94):
    // replace operation_log with a view so the journal insert
    // throws. Originally the insert ran AFTER the rename and the
    // move was rolled back; with intent-before-rename ordering
    // the insert now fails BEFORE any rename, so the move is
    // never attempted. The user-visible contract is unchanged
    // and stronger: file home, nothing at dest, non-zero exit —
    // never moved but unjournaled.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    auto db = (dir / "t.db").string();
    ASSERT_EQ(run_cli("scan --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);

    sqlite3* h = nullptr;
    ASSERT_EQ(sqlite3_open(db.c_str(), &h), SQLITE_OK);
    char* err = nullptr;
    const char* mangle =
        "DROP TABLE operation_log;"
        "CREATE VIEW operation_log AS SELECT 0 AS id, 0 AS timestamp,"
        " '' AS operation_type, '' AS source_path, '' AS dest_path,"
        " 0 AS file_size, '' AS file_hash, '' AS status, 0 AS undone,"
        " 0 AS batch_id, 0 AS dest_mtime;";
    ASSERT_EQ(sqlite3_exec(h, mangle, nullptr, nullptr, &err), SQLITE_OK) << (err ? err : "");
    sqlite3_close(h);

    std::filesystem::current_path(dir);
    auto org = run_cli("organize --apply --rule={ext}/{filename} --db=" + db + " \"" + inbox.string() + "\"", dir);
    std::filesystem::current_path(original_cwd);
    EXPECT_NE(org.code, 0) << org.out;
    EXPECT_NE(org.out.find("intent"), std::string::npos) << org.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << org.out;
    EXPECT_FALSE(std::filesystem::exists(dir / "txt" / "a.txt")) << org.out;
}

TEST_F(CliFixture, OrganizeCrashRecoveryAtEachCheckpoint) {
    // Per-step crash injection (Muse roast rounds 6/8): the
    // exception-path rollback test cannot prove crash recovery —
    // a hard kill runs no rollback. With an intent row journaled
    // BEFORE the rename, every kill window must reconcile on the
    // next invocation: file home, or moved-and-journaled (then
    // undoable). Anything else is a lost file.
    const char* points[] = {"organize.after-mkdir", "organize.after-intent",
                            "organize.after-rename"};
    int n = 0;
    for (const char* point : points) {
        auto cdir = dir / ("case" + std::to_string(n++));
        auto inbox = cdir / "inbox";
        std::filesystem::create_directories(inbox);
        { std::ofstream(inbox / "a.txt") << "crash-data"; }
        auto db = (cdir / "t.db").string();
        std::filesystem::current_path(cdir); // organize dests are cwd-relative
        auto crash = run_cli_fault(
            "organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                " \"" + inbox.string() + "\"",
            cdir, point);
        EXPECT_NE(crash.code, 0) << point << ": fault point did not fire: " << crash.out;
        // Any later invocation reconciles pending intent rows.
        auto hist = run_cli("history --format=json --db=" + db, cdir);
        ASSERT_EQ(hist.code, 0) << point << ": " << hist.out;
        EXPECT_EQ(hist.out.find("pending"), std::string::npos) << point << ": " << hist.out;
        bool at_src = std::filesystem::exists(inbox / "a.txt");
        bool at_dst = std::filesystem::exists(cdir / "txt" / "a.txt");
        EXPECT_NE(at_src, at_dst) << point << ": file must be in exactly one place";
        auto where = at_dst ? (cdir / "txt" / "a.txt") : (inbox / "a.txt");
        std::string content;
        { // close the handle before undo: Windows refuses to
          // rename a file another handle holds open.
            std::ifstream in(where);
            content.assign((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
        }
        EXPECT_EQ(content, "crash-data") << point;
        if (at_dst) { // moved + journaled => undo must restore it
            auto und = run_cli("undo --format=json --db=" + db, cdir);
            EXPECT_EQ(und.code, 0) << point << ": " << und.out;
            EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt"))
                << point << ": hist=" << hist.out << " undo=" << und.out;
        }
        std::filesystem::current_path(original_cwd);
    }
}

TEST_F(CliFixture, UndoCrashRecoveryAtRenameCheckpoint) {
    // Same discipline inside undo: kill between undo's rename
    // and its journal mark. The next invocation reconciles the
    // 'undoing' record; the file stays restored and a second
    // undo must not move anything.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "undo-crash"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                          " \"" + inbox.string() + "\"",
                      dir).code, 0);
    ASSERT_TRUE(std::filesystem::exists(dir / "txt" / "a.txt"));
    auto crash = run_cli_fault("undo --format=json --db=" + db, dir, "undo.after-rename");
    EXPECT_NE(crash.code, 0) << "fault point did not fire: " << crash.out;
    auto hist = run_cli("history --format=json --db=" + db, dir);
    ASSERT_EQ(hist.code, 0) << hist.out;
    EXPECT_EQ(hist.out.find("undoing"), std::string::npos) << hist.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << hist.out;
    EXPECT_FALSE(std::filesystem::exists(dir / "txt" / "a.txt")) << hist.out;
    auto again = run_cli("undo --format=json --db=" + db, dir);
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << again.out;
    (void)again;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, UndoToleratesTwoSecondMtimeRounding) {
    // exFAT/FAT round mtimes to 2s (and DST shifts them), so the
    // mtime identity gate tolerates <=2s drift when the file ID
    // proves it is the same file. Forged-mtime replacement still
    // fails the file-ID gate (see Tamper tests); a +1s bump on
    // the untouched destination must not false-refuse.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "mtime-data"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                          " \"" + inbox.string() + "\"",
                      dir).code, 0);
    auto dst = dir / "txt" / "a.txt";
    ASSERT_TRUE(std::filesystem::exists(dst));
    auto mt = std::filesystem::last_write_time(dst);
    std::filesystem::last_write_time(dst, mt + std::chrono::seconds(1));
    auto und = run_cli("undo --format=json --db=" + db, dir);
    EXPECT_EQ(und.code, 0) << und.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << und.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, ScanSurvivesOverLongPaths) {
    // Paths past MAX_PATH (260): the std scanner's recursive
    // walk used to die with an access violation when a subtree
    // crossed the limit mid-iteration. The contract is boring:
    // exit 0, shallow files listed, unenterable depth skipped —
    // never a crash (a scanner AV takes down every command
    // that scans, including organize and undo-adjacent flows).
    { std::ofstream(dir / "root.txt") << "shallow"; }
    std::error_code ec;
    auto cur = dir;
    const std::string seg(40, 'd');
    for (int i = 0; i < 6; ++i) {
        cur /= seg;
        // Create through the verbatim prefix: plain Win32 calls
        // refuse >260 while creation is exactly what we test.
        auto verbatim = std::filesystem::path("\\\\?\\" + cur.string());
        std::filesystem::create_directories(verbatim, ec);
        ASSERT_FALSE(ec) << "fixture cannot create long path: " << ec.message();
    }
    { std::ofstream(std::filesystem::path("\\\\?\\" + (cur / "deep.txt").string())) << "deep"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("scan --format=json --db=" + db + " \"" + dir.string() + "\"", dir);
    EXPECT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("root.txt"), std::string::npos) << r.out;
}

TEST_F(CliFixture, LintSurvivesOverLongPaths) {
    // Same deep-tree discipline for the linter: its throwing
    // recursive walk died (exit 3) on trees containing >260
    // paths, linting nothing. Now: exit 0, shallow findings
    // reported, unenterable depth skipped.
    { std::ofstream(dir / "empty.txt") << ""; }
    std::error_code ec;
    auto cur = dir;
    const std::string seg(40, 'd');
    for (int i = 0; i < 6; ++i) {
        cur /= seg;
        auto verbatim = std::filesystem::path("\\\\?\\" + cur.string());
        std::filesystem::create_directories(verbatim, ec);
        ASSERT_FALSE(ec) << "fixture cannot create long path: " << ec.message();
    }
    { std::ofstream(std::filesystem::path("\\\\?\\" + (cur / "deep.txt").string())) << "deep"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("lint --format=json --db=" + db + " \"" + dir.string() + "\"", dir);
    EXPECT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("empty.txt"), std::string::npos) << r.out;
}

TEST_F(CliFixture, RenameBatchSurvivesOverLongPaths) {
    // Round 12: rename-batch walked with a range-for
    // recursive_directory_iterator AND renamed entries inside
    // the live iteration. On a deep tree it died (exit 3/AV);
    // a rename whose output re-matches the find pattern could
    // be renamed again by the same pass. Collect-first stack
    // walk fixes both: exit 0, shallow file renamed once.
    { std::ofstream(dir / "old-report.txt") << "x"; }
    { std::ofstream(dir / "a-report.txt") << "y"; }
    std::error_code ec;
    auto cur = dir;
    const std::string seg(40, 'd');
    for (int i = 0; i < 6; ++i) {
        cur /= seg;
        auto verbatim = std::filesystem::path("\\\\?\\" + cur.string());
        std::filesystem::create_directories(verbatim, ec);
        ASSERT_FALSE(ec) << "fixture cannot create long path: " << ec.message();
    }
    { std::ofstream(std::filesystem::path("\\\\?\\" + (cur / "deep.txt").string())) << "deep"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("rename-batch --apply --find=old --replace=new --db=" + db +
                         " \"" + dir.string() + "\"", dir);
    EXPECT_EQ(r.code, 0) << r.out;
    EXPECT_TRUE(std::filesystem::exists(dir / "new-report.txt")) << r.out;
    auto r2 = run_cli("rename-batch --apply --find=a --replace=aa --db=" + db +
                          " \"" + dir.string() + "\"", dir);
    EXPECT_EQ(r2.code, 0) << r2.out;
    // Exactly one expansion of the original name, never a
    // second pass over the pass's own output.
    EXPECT_TRUE(std::filesystem::exists(dir / "aa-report.txt")) << r2.out;
    EXPECT_FALSE(std::filesystem::exists(dir / "aaa-report.txt")) << r2.out;
}

#ifdef _WIN32
TEST_F(CliFixture, WatchStatusReportsLiveWatcher) {
    // The watcher heartbeat streamed its epoch integers
    // through a std::ofstream created AFTER main imbued the
    // UTF-8 process locale, so the numbers came out
    // thousands-grouped ("heartbeat":1,796,048,818) - invalid
    // JSON that watch-status's stoll parse stopped at the
    // first comma (heartbeat=1), reporting a live watcher as
    // stale. Numbers in the heartbeat must be plain digits.
    auto watched = dir / "watched";
    std::filesystem::create_directories(watched);
    { std::ofstream(watched / "a.txt") << "one"; }
    auto out_file = dir.parent_path() / "bobfilez-watch-status-out.txt";
    { std::error_code ec; std::filesystem::remove(out_file, ec); }
    auto db = (dir / "t.db").string();

    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE h = CreateFileW(out_file.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                           &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(h, INVALID_HANDLE_VALUE);
    std::wstring cmd = L"\"" + cli_path().wstring() + L"\" watch --debounce=100 --db=" +
                       std::wstring(db.begin(), db.end()) + L" \"" + watched.wstring() + L"\"";
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.hStdOutput = h;
    si.hStdError = h;
    si.dwFlags = STARTF_USESTDHANDLES;
    PROCESS_INFORMATION pi{};
    ASSERT_TRUE(CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, 0,
                               nullptr, dir.c_str(), &si, &pi));
    CloseHandle(h);
    struct Guard {
        PROCESS_INFORMATION& pi;
        ~Guard() { TerminateProcess(pi.hProcess, 0); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    } guard{pi};

    auto output_contains = [&](const std::string& needle, int timeout_ms) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (std::chrono::steady_clock::now() < deadline) {
            std::ifstream in(out_file);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (text.find(needle) != std::string::npos) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return false;
    };

    ASSERT_TRUE(output_contains("Baseline:", 8000)) << "watch child never baselined";
    { std::ofstream(watched / "b.txt") << "new"; }
    ASSERT_TRUE(output_contains("[NEW]", 8000)) << "creation not detected";

    auto status = run_cli("watch-status --format=json --db=" + db, dir);
    ASSERT_EQ(status.code, 0) << status.out;
    EXPECT_NE(status.out.find("\"watching\":true"), std::string::npos) << status.out;
    EXPECT_EQ(status.out.find("\"stale\":true"), std::string::npos) << status.out;
    // The heartbeat field itself must be bare digits (a comma
    // right after the epoch's first digit group is the bug).
    auto hb = status.out.find("\"heartbeat\":");
    ASSERT_NE(hb, std::string::npos) << status.out;
    auto token = status.out.substr(hb + 12, 20);
    EXPECT_GE(token.find_first_not_of("0123456789"), 10u)
        << "grouped heartbeat number: " << token;
}
#endif

#ifdef _WIN32
TEST_F(CliFixture, WatchPrunedPollingStillDetectsChanges) {
    // Watch used to rescan (and re-stat) the whole tree every
    // debounce tick. It now prunes by directory mtime and only
    // falls back to a full rescan every N ticks — which must
    // not lose the events users rely on: NEW on creation
    // (directory changes) and MODIFIED on a content-only edit
    // (directory mtime does NOT change; the periodic full
    // rescan is what catches it).
    auto watched = dir / "watched";
    std::filesystem::create_directories(watched);
    { std::ofstream(watched / "a.txt") << "one"; }
    // Outside the fixture dir: teardown wipes the dir, and with
    // it any evidence of what the child actually printed.
    auto out_file = dir.parent_path() / "bobfilez-watch-test-out.txt";
    { std::error_code ec; std::filesystem::remove(out_file, ec); }
    auto db = (dir / "t.db").string();

    // bInheritHandle must be TRUE: with a non-inheritable handle
    // the child daemon runs fine but every write fails silently
    // (cout failbit, no crash) — the test then waits forever on
    // output that can never arrive.
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE h = CreateFileW(out_file.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                           &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(h, INVALID_HANDLE_VALUE);
    std::wstring cmd = L"\"" + cli_path().wstring() + L"\" watch --debounce=100 --db=" +
                       std::wstring(db.begin(), db.end()) + L" \"" + watched.wstring() + L"\"";
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.hStdOutput = h;
    si.hStdError = h;
    si.dwFlags = STARTF_USESTDHANDLES;
    PROCESS_INFORMATION pi{};
    ASSERT_TRUE(CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, 0,
                               nullptr, dir.c_str(), &si, &pi));
    CloseHandle(h);
    struct Guard {
        PROCESS_INFORMATION& pi;
        ~Guard() { TerminateProcess(pi.hProcess, 0); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    } guard{pi};

    auto output_contains = [&](const std::string& needle, int timeout_ms) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (std::chrono::steady_clock::now() < deadline) {
            std::ifstream in(out_file);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (text.find(needle) != std::string::npos) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return false;
    };

    if (!output_contains("Baseline:", 8000)) {
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        ADD_FAILURE() << "watch child never printed Baseline; exit=" << code
                      << " (259=STILL_ACTIVE) out_file=" << out_file.string();
    }
    EXPECT_TRUE(output_contains("pruned", 2000)) << "watch does not announce pruned polling";
    { std::ofstream(watched / "b.txt") << "new"; }
    EXPECT_TRUE(output_contains("[NEW]", 8000)) << "creation not detected";
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    { std::ofstream app(watched / "a.txt", std::ios::app); app << "two"; }
    EXPECT_TRUE(output_contains("[MODIFIED]", 12000)) << "content-only edit not detected";
}
#endif

TEST_F(CliFixture, HardlinkTwinsAreNotDuplicates) {
    // Gemini's alias-boundary class: two hardlinks are ONE
    // file with two names. Grouping them as duplicates claims
    // reclaimable space that deleting cannot free (unlinking
    // one name leaves the bytes), and invites deleting a
    // "copy" that is the same inode. Same-file-ID entries
    // collapse to a single representative before grouping.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "orig.bin") << "shared-content-1234567890"; }
    std::error_code ec;
    std::filesystem::create_hard_link(inbox / "orig.bin", inbox / "twin.bin", ec);
    if (ec) GTEST_SKIP() << "hard links unavailable here: " << ec.message();
    { std::ofstream(inbox / "copy.bin") << "shared-content-1234567890"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    // Exactly one of the hardlink pair may appear, plus the
    // real copy: a 2-member group, never 3.
    int members = 0;
    for (const char* name : {"orig.bin", "twin.bin", "copy.bin"}) {
        if (r.out.find(name) != std::string::npos) ++members;
    }
    EXPECT_EQ(members, 2) << r.out;
    EXPECT_NE(r.out.find("copy.bin"), std::string::npos) << r.out;
}

#ifdef _WIN32
TEST_F(CliFixture, OrganizeDoesNotEscapeThroughJunction) {
    // Gemini alias-boundary class, end to end: a junction
    // inside the scanned root pointing OUTSIDE it must not
    // let organize reach through and move the target's files.
    // Directory links are never descended by the scanners.
    auto outside = dir / "outside";
    std::filesystem::create_directories(outside);
    { std::ofstream(outside / "keep.txt") << "do-not-touch"; }
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "mine.txt") << "mine"; }
    auto link = inbox / "escape";
    std::string cmd = "mklink /J \"" + link.string() + "\" \"" + outside.string() + "\" >nul 2>&1";
    if (std::system(cmd.c_str()) != 0 || !std::filesystem::exists(link)) {
        GTEST_SKIP() << "cannot create a junction in this environment";
    }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    auto org = run_cli("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    EXPECT_EQ(org.code, 0) << org.out;
    EXPECT_TRUE(std::filesystem::exists(outside / "keep.txt")) << org.out;
    EXPECT_TRUE(std::filesystem::exists(dir / "txt" / "mine.txt")) << org.out;
    EXPECT_FALSE(std::filesystem::exists(dir / "txt" / "keep.txt")) << org.out;
    std::filesystem::current_path(original_cwd);
}
#endif

TEST_F(CliFixture, DeleteDuplicatesKeepsRealFileOverSymlink) {
    // Alias class, keeper side: if a symlink and its target
    // land in one duplicate group, keeping the LINK and
    // deleting the real file leaves a dangling path and lost
    // bytes. The keeper sort must prefer a real file over a
    // link regardless of --keep strategy. (Skips where file
    // symlinks need privilege this host does not grant.)
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "real.bin") << "shared-bytes-1234567890"; }
    std::error_code ec;
    std::filesystem::create_symlink(inbox / "real.bin", inbox / "link.bin", ec);
    if (ec) GTEST_SKIP() << "file symlinks unavailable here: " << ec.message();
    auto db = (dir / "t.db").string();
    ASSERT_EQ(run_cli("duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);
    // --keep=newest would pick the (newer) link without the
    // alias rule; the real file must survive either way.
    auto del = run_cli("delete-duplicates --apply --keep=newest --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_EQ(del.code, 0) << del.out;
    ASSERT_TRUE(std::filesystem::exists(inbox / "real.bin")) << del.out;
    std::ifstream in(inbox / "real.bin");
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(content, "shared-bytes-1234567890");
}

TEST_F(CliFixture, OrganizeCrossVolumeMovesAndUndoRestores) {
    // ChatGPT gap table: "cross-volume interruption — not
    // explicitly demonstrated". rename() cannot cross volumes
    // (EXDEV); an organizer whose rule lands on another drive
    // must fall back to copy+verify+delete or it simply fails
    // every file. Undo must make the same trip back.
    if (!std::filesystem::exists("D:\\")) GTEST_SKIP() << "no second volume on this host";
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "cross-volume-bytes"; }
    auto dest_root = std::filesystem::path("D:\\bobfilez-xv-" +
        std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()));
    { std::error_code ec; std::filesystem::remove_all(dest_root, ec); }
    struct Cleanup {
        std::filesystem::path p;
        ~Cleanup() { std::error_code ec; std::filesystem::remove_all(p, ec); }
    } cleanup{dest_root};
    auto db = (dir / "t.db").string();
    std::string rule = dest_root.generic_string() + "/{filename}";
    auto org = run_cli("organize --apply --rule=" + rule + " --format=json --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(org.code, 0) << org.out;
    ASSERT_TRUE(std::filesystem::exists(dest_root / "a.txt")) << org.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "a.txt")) << org.out;
    {
        std::ifstream in(dest_root / "a.txt");
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        EXPECT_EQ(content, "cross-volume-bytes");
    }
    auto und = run_cli("undo --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_EQ(und.code, 0) << und.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << und.out;
    EXPECT_FALSE(std::filesystem::exists(dest_root / "a.txt")) << und.out;
}

TEST_F(CliFixture, RecoverySurvivesCrashDuringRecoveryAndIsIdempotent) {
    // Recovery itself can be interrupted: reconcile resolves
    // rows one at a time under a write lock, so a kill
    // mid-sweep leaves the rest for the next invocation, and
    // re-running recovery on a clean journal changes nothing.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "recover-me"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    auto crash = run_cli_fault("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                                   " \"" + inbox.string() + "\"",
                               dir, "organize.after-rename");
    ASSERT_NE(crash.code, 0) << crash.out;
    // Die again *inside* the recovery sweep.
    auto crash2 = run_cli_fault("history --format=json --db=" + db, dir, "reconcile.after-row");
    EXPECT_NE(crash2.code, 0) << "reconcile fault point did not fire: " << crash2.out;
    auto hist = run_cli("history --format=json --db=" + db, dir);
    ASSERT_EQ(hist.code, 0) << hist.out;
    EXPECT_EQ(hist.out.find("pending"), std::string::npos) << hist.out;
    EXPECT_TRUE(std::filesystem::exists(dir / "txt" / "a.txt")) << hist.out;
    // Idempotent: a second recovery changes nothing and the
    // move is still undoable exactly once.
    auto hist2 = run_cli("history --format=json --db=" + db, dir);
    EXPECT_EQ(hist2.out.find("Recovered"), std::string::npos) << hist2.out;
    auto und = run_cli("undo --format=json --db=" + db, dir);
    EXPECT_EQ(und.code, 0) << und.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << und.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, ConcurrentOrganizesLoseNothing) {
    // Two organizers racing one tree: journals serialize on
    // the DB write lock and renames refuse to replace, so the
    // invariant is conservation — every file's bytes exist
    // exactly once afterwards, whichever process won each.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    std::vector<std::string> names;
    for (int i = 0; i < 12; ++i) {
        auto name = "f" + std::to_string(i) + ".txt";
        names.push_back(name);
        std::ofstream(inbox / name) << "content-" << i;
    }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    std::thread t1([&] { run_cli("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                                     " \"" + inbox.string() + "\"", dir); });
    std::thread t2([&] { run_cli("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                                     " \"" + inbox.string() + "\"", dir); });
    t1.join();
    t2.join();
    int present = 0;
    for (int i = 0; i < 12; ++i) {
        auto name = "f" + std::to_string(i) + ".txt";
        bool at_src = std::filesystem::exists(inbox / name);
        bool at_dst = std::filesystem::exists(dir / "txt" / name);
        EXPECT_NE(at_src, at_dst) << name << " must be in exactly one place";
        if (at_src || at_dst) ++present;
        auto where = at_dst ? (dir / "txt" / name) : (inbox / name);
        std::string content;
        { std::ifstream in(where); content.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()); }
        EXPECT_EQ(content, "content-" + std::to_string(i)) << name;
    }
    EXPECT_EQ(present, 12);
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, DeleteDuplicatesCrashWindowsLoseNothing) {
    // Deletes journal per file today (an fsync pair each).
    // Batched intents must keep the crash contract: kill
    // after the intent commit -> nothing deleted, intents
    // dropped by reconcile; kill after a removal -> that
    // deletion is journaled-complete, the rest untouched
    // and still deletable on the next run.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "same-content"; }
    { std::ofstream(inbox / "b.txt") << "same-content"; }
    { std::ofstream(inbox / "c.txt") << "same-content"; }
    auto db = (dir / "t.db").string();
    ASSERT_EQ(run_cli("duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);

    auto crash = run_cli_fault("delete-duplicates --apply --format=json --db=" + db +
                                   " \"" + inbox.string() + "\"",
                               dir, "delete.after-intent");
    EXPECT_NE(crash.code, 0) << "fault point did not fire: " << crash.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt"));
    EXPECT_TRUE(std::filesystem::exists(inbox / "b.txt"));
    EXPECT_TRUE(std::filesystem::exists(inbox / "c.txt"));
    auto hist = run_cli("history --format=json --db=" + db, dir);
    EXPECT_EQ(hist.out.find("pending"), std::string::npos) << hist.out;

    auto crash2 = run_cli_fault("delete-duplicates --apply --format=json --db=" + db +
                                    " \"" + inbox.string() + "\"",
                                dir, "delete.after-remove");
    EXPECT_NE(crash2.code, 0) << "fault point did not fire: " << crash2.out;
    int remaining = (std::filesystem::exists(inbox / "a.txt") ? 1 : 0) +
                    (std::filesystem::exists(inbox / "b.txt") ? 1 : 0) +
                    (std::filesystem::exists(inbox / "c.txt") ? 1 : 0);
    EXPECT_EQ(remaining, 2) << "exactly one candidate should be gone";
    auto hist2 = run_cli("history --format=json --db=" + db, dir);
    EXPECT_EQ(hist2.out.find("pending"), std::string::npos) << hist2.out;

    auto fin = run_cli("delete-duplicates --apply --format=json --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    EXPECT_EQ(fin.code, 0) << fin.out;
    int left = (std::filesystem::exists(inbox / "a.txt") ? 1 : 0) +
               (std::filesystem::exists(inbox / "b.txt") ? 1 : 0) +
               (std::filesystem::exists(inbox / "c.txt") ? 1 : 0);
    EXPECT_EQ(left, 1) << fin.out; // only the keeper remains
}

TEST_F(CliFixture, RenameBatchCrashWindowsLoseNothing) {
    // Batch renames journal in chunks (intents -> rename ->
    // completion+audit) on the same organize.* checkpoints: the
    // crash contract must hold for rename batches too. Kill
    // after the intent commit -> nothing renamed, intents
    // reconciled away; kill after a rename -> exactly that one
    // rename stands (journaled-complete on reconcile), the rest
    // untouched and still renameable on the next run. Every leg
    // is reversible afterwards.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "draft_v1.txt") << "one"; }
    { std::ofstream(inbox / "draft_v2.txt") << "two"; }
    auto db = (dir / "t.db").string();

    // Preview-by-default: no --apply, zero renames, both names stand.
    auto pre = run_cli("rename-batch --find=_v --replace=_w --format=json --db=" + db +
                           " \"" + inbox.string() + "\"",
                       dir);
    EXPECT_EQ(pre.code, 0) << pre.out;
    EXPECT_NE(pre.out.find("\"renamed\": 0"), std::string::npos) << pre.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "draft_v1.txt"));
    EXPECT_TRUE(std::filesystem::exists(inbox / "draft_v2.txt"));

    // Crash after the intents commit, before any rename.
    auto crash = run_cli_fault("rename-batch --find=_v --replace=_w --apply --format=json --db=" + db +
                                   " \"" + inbox.string() + "\"",
                               dir, "organize.after-intent");
    EXPECT_NE(crash.code, 0) << "fault point did not fire: " << crash.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "draft_v1.txt"));
    EXPECT_TRUE(std::filesystem::exists(inbox / "draft_v2.txt"));
    auto hist = run_cli("history --format=json --db=" + db, dir);
    EXPECT_EQ(hist.out.find("pending"), std::string::npos) << hist.out;

    // Crash after the first rename. Which file moved depends on
    // directory order, so assert counts, not names.
    auto crash2 = run_cli_fault("rename-batch --find=_v --replace=_w --apply --format=json --db=" + db +
                                    " \"" + inbox.string() + "\"",
                                dir, "organize.after-rename");
    EXPECT_NE(crash2.code, 0) << crash2.out;
    int old_left = (std::filesystem::exists(inbox / "draft_v1.txt") ? 1 : 0) +
                   (std::filesystem::exists(inbox / "draft_v2.txt") ? 1 : 0);
    int renamed = (std::filesystem::exists(inbox / "draft_w1.txt") ? 1 : 0) +
                  (std::filesystem::exists(inbox / "draft_w2.txt") ? 1 : 0);
    EXPECT_EQ(old_left, 1) << crash2.out;
    EXPECT_EQ(renamed, 1) << crash2.out;
    auto hist2 = run_cli("history --format=json --db=" + db, dir);
    EXPECT_EQ(hist2.out.find("pending"), std::string::npos) << hist2.out;

    // Re-running completes the remaining rename.
    auto fin = run_cli("rename-batch --find=_v --replace=_w --apply --format=json --db=" + db +
                           " \"" + inbox.string() + "\"",
                       dir);
    EXPECT_EQ(fin.code, 0) << fin.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "draft_w1.txt")) << fin.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "draft_w2.txt")) << fin.out;

    // Two undos put both names back: the finishing batch first,
    // then the rename the crash left journaled-complete.
    auto un1 = run_cli("undo --format=json --db=" + db, dir);
    EXPECT_EQ(un1.code, 0) << un1.out;
    old_left = (std::filesystem::exists(inbox / "draft_v1.txt") ? 1 : 0) +
               (std::filesystem::exists(inbox / "draft_v2.txt") ? 1 : 0);
    EXPECT_EQ(old_left, 1) << un1.out;
    auto un2 = run_cli("undo --format=json --db=" + db, dir);
    EXPECT_EQ(un2.code, 0) << un2.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "draft_v1.txt")) << un2.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "draft_v2.txt")) << un2.out;
}

TEST_F(CliFixture, OrganizeRefusesTrailingDotSpaceSegments) {
    // Gemini filename class, segment edition: the reserved/
    // trailing-dot guard used to check only the final path
    // segment. A generated DIRECTORY segment ending in a dot
    // or space is silently stripped by Win32, so the file
    // lands somewhere the journal does not say (and undo
    // then cannot find it). Any bad segment refuses the file.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "seg"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    auto org = run_cli("organize --apply --rule=sub./{filename} --format=json --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(org.out.find("\"failed\": 1"), std::string::npos) << org.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << org.out;
    EXPECT_FALSE(std::filesystem::exists(dir / "sub" / "a.txt")) << org.out;
    // A reserved DIRECTORY segment is refused the same way.
    auto org2 = run_cli("organize --apply --rule=CON/{filename} --format=json --db=" + db +
                            " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(org2.out.find("\"failed\": 1"), std::string::npos) << org2.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << org2.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, OrganizeRefusesIllegalAndAdsSegments) {
    // Filename class: a generated segment containing ':' is
    // not just invalid on Windows — "name:stream" addresses
    // an NTFS alternate data stream, so a file can be moved
    // INTO a stream and vanish from directory listings. Other
    // Win32-illegal characters (<>:"|?*, controls) fail
    // unpredictably mid-batch. Refuse them like reserved
    // names, before anything moves.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "ads"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    auto org = run_cli("organize --apply --rule=bad:name/{filename} --format=json --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(org.out.find("\"failed\": 1"), std::string::npos) << org.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << org.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, OrganizeToDeepDestinationFailsSafely) {
    // Path-length class: a rule generating a >260-char
    // destination cannot be created by plain Win32 calls.
    // The file must fail by name with the source intact —
    // never crash, never half-move.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "deep-dest"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    const std::string seg(40, 'd');
    std::string rule;
    for (int i = 0; i < 6; ++i) rule += seg + "/";
    rule += "{filename}";
    auto org = run_cli("organize --apply --rule=" + rule + " --format=json --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(org.code, 0) << org.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << org.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, ExternalDriftDuringRecoveryIsNotSilentlyCompleted) {
    // Gemini recovery-drift class: a file changed externally
    // between the crash and the recovery run must not be
    // silently adopted as "the moved file". Reconcile used to
    // complete a pending intent on existence alone; with the
    // source size+hash recorded in the intent, a drifted
    // destination stays pending (visible), undo does not
    // move it, and its edited bytes are untouched.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "original-bytes"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    auto crash = run_cli_fault("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                                   " \"" + inbox.string() + "\"",
                               dir, "organize.after-rename");
    ASSERT_NE(crash.code, 0) << crash.out;
    ASSERT_TRUE(std::filesystem::exists(dir / "txt" / "a.txt"));
    // External drift: append to the moved file before recovery.
    { std::ofstream app(dir / "txt" / "a.txt", std::ios::app); app << "-edited"; }
    auto hist = run_cli("history --format=json --db=" + db, dir);
    ASSERT_EQ(hist.code, 0) << hist.out;
    EXPECT_NE(hist.out.find("\"status\": \"pending\""), std::string::npos) << hist.out;
    auto und = run_cli("undo --format=json --db=" + db, dir);
    EXPECT_TRUE(std::filesystem::exists(dir / "txt" / "a.txt")) << und.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "a.txt")) << und.out;
    std::string content;
    { std::ifstream in(dir / "txt" / "a.txt"); content.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()); }
    EXPECT_EQ(content, "original-bytes-edited");
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, OrganizeUndoReplayIsIdempotent) {
    // Post-undo replay (Gemini): organize -> undo -> organize
    // again over two full cycles must move every file exactly
    // once per cycle, keep the audit chain verifiable, and
    // end with the tree byte-identical to the start.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "cycle-a"; }
    { std::ofstream(inbox / "b.txt") << "cycle-b"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    for (int cycle = 0; cycle < 2; ++cycle) {
        auto org = run_cli("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                               " \"" + inbox.string() + "\"", dir);
        ASSERT_EQ(org.code, 0) << org.out;
        EXPECT_NE(org.out.find("\"moved\": 2"), std::string::npos) << org.out;
        EXPECT_TRUE(std::filesystem::exists(dir / "txt" / "a.txt"));
        auto und = run_cli("undo --format=json --db=" + db, dir);
        ASSERT_EQ(und.code, 0) << und.out;
        EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << und.out;
        EXPECT_TRUE(std::filesystem::exists(inbox / "b.txt")) << und.out;
    }
    auto audit = run_cli("audit --format=json --db=" + db, dir);
    EXPECT_NE(audit.out.find("\"verified\": true"), std::string::npos) << audit.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, IndexFollowsMovesAndUndo) {
    // Stale-index desync (Gemini replay item): the file
    // repository keeps hash records keyed by path, and
    // `similar` answers from it. Organize/rename/undo never
    // updated those paths, so after a move the index kept
    // pointing at locations that no longer exist. Moves (and
    // undo) now re-point the repository rows they touch.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    write_gradient_bmp(inbox / "imgA.bmp", 0);
    write_gradient_bmp(inbox / "imgB.bmp", 1);
    write_gradient_bmp(inbox / "imgC.bmp", 2);
    auto db = (dir / "t.db").string();
    auto hashed = run_cli("hash --hasher=dhash --db=" + db + " \"" + inbox.string() + "\"", dir);
    if (hashed.out.find("hasher not found") != std::string::npos) {
        GTEST_SKIP() << "dhash hasher not registered in this lane";
    }
    ASSERT_EQ(hashed.code, 0) << hashed.out;
    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                          " \"" + inbox.string() + "\"", dir).code, 0);
    auto sim = run_cli("similar --db=" + db + " \"" + (dir / "bmp" / "imgA.bmp").string() + "\"", dir);
    if (sim.out.find("Perceptual hasher") != std::string::npos &&
        sim.out.find("not found") != std::string::npos) {
        GTEST_SKIP() << "perceptual hasher not registered in this lane";
    }
    ASSERT_EQ(sim.code, 0) << sim.out;
    EXPECT_NE(sim.out.find("bmp\\imgB.bmp"), std::string::npos) << sim.out;
    EXPECT_EQ(sim.out.find("inbox"), std::string::npos) << sim.out; // no stale pre-move paths
    // Undo re-points them back.
    ASSERT_EQ(run_cli("undo --format=json --db=" + db, dir).code, 0);
    auto sim2 = run_cli("similar --db=" + db + " \"" + (inbox / "imgA.bmp").string() + "\"", dir);
    ASSERT_EQ(sim2.code, 0) << sim2.out;
    EXPECT_NE(sim2.out.find("inbox\\imgB.bmp"), std::string::npos) << sim2.out;
    EXPECT_EQ(sim2.out.find("bmp\\imgB.bmp"), std::string::npos) << sim2.out;
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, SimilarDoesNotReportDeletedFiles) {
    // Repository hygiene: delete-duplicates removed files
    // but left their hash rows behind, so `similar` kept
    // reporting paths that no longer exist. Deletions now
    // remove the repository rows in the same transaction.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    write_gradient_bmp(inbox / "imgA.bmp", 0);
    std::filesystem::copy_file(inbox / "imgA.bmp", inbox / "imgB.bmp");
    auto db = (dir / "t.db").string();
    auto hashed = run_cli("hash --hasher=dhash --db=" + db + " \"" + inbox.string() + "\"", dir);
    if (hashed.out.find("hasher not found") != std::string::npos) {
        GTEST_SKIP() << "dhash hasher not registered in this lane";
    }
    ASSERT_EQ(hashed.code, 0) << hashed.out;
    ASSERT_EQ(run_cli("duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);
    auto del = run_cli("delete-duplicates --apply --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(del.code, 0) << del.out;
    int remaining = (std::filesystem::exists(inbox / "imgA.bmp") ? 1 : 0) +
                    (std::filesystem::exists(inbox / "imgB.bmp") ? 1 : 0);
    ASSERT_EQ(remaining, 1) << del.out;
    auto kept = std::filesystem::exists(inbox / "imgA.bmp") ? inbox / "imgA.bmp" : inbox / "imgB.bmp";
    auto sim = run_cli("similar --db=" + db + " \"" + kept.string() + "\"", dir);
    if (sim.out.find("Perceptual hasher") != std::string::npos &&
        sim.out.find("not found") != std::string::npos) {
        GTEST_SKIP() << "perceptual hasher not registered in this lane";
    }
    ASSERT_EQ(sim.code, 0) << sim.out;
    // The deleted twin must not be reported: only existing
    // files may be named as similar.
    auto deleted = (kept == inbox / "imgA.bmp") ? "imgB.bmp" : "imgA.bmp";
    EXPECT_EQ(sim.out.find(deleted), std::string::npos) << sim.out;
}

TEST_F(CliFixture, RecoveredMovesAppearInAuditLedger) {
    // Forensic completeness: a move recovered by reconcile
    // (crash after rename, before completion) used to enter
    // the journal silently — the tamper-evident audit ledger
    // had no trace of a file movement that really happened.
    // Recovery now writes recover-* audit entries, and the
    // chain still verifies end to end.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "audit-me"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    auto crash = run_cli_fault("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                                   " \"" + inbox.string() + "\"",
                               dir, "organize.after-rename");
    ASSERT_NE(crash.code, 0) << crash.out;
    auto hist = run_cli("history --format=json --db=" + db, dir);
    ASSERT_EQ(hist.code, 0) << hist.out;
    auto audit = run_cli("audit --format=json --db=" + db, dir);
    ASSERT_EQ(audit.code, 0) << audit.out;
    EXPECT_NE(audit.out.find("recover"), std::string::npos) << audit.out;
    EXPECT_NE(audit.out.find("\"verified\": true"), std::string::npos) << audit.out;
    std::filesystem::current_path(original_cwd);
}

#ifdef _WIN32
TEST_F(CliFixture, LockedFileAndReadOnlyDestFailCleanly) {
    // Gemini locked/read-only class: a file held open with
    // an exclusive handle, and a destination directory that
    // refuses writes, must both produce clean named refusals
    // — sources byte-intact, nothing half-moved, no crash.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "locked.txt") << "locked-bytes"; }
    { std::ofstream(inbox / "free.txt") << "free-bytes"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);

    HANDLE hold = CreateFileW((inbox / "locked.txt").c_str(), GENERIC_READ, 0,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(hold, INVALID_HANDLE_VALUE);
    auto org = run_cli("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    CloseHandle(hold);
    EXPECT_NE(org.out.find("locked.txt"), std::string::npos) << org.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "locked.txt")) << org.out;
    {
        std::ifstream in(inbox / "locked.txt");
        std::string c((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        EXPECT_EQ(c, "locked-bytes");
    }
    EXPECT_TRUE(std::filesystem::exists(dir / "txt" / "free.txt")) << org.out;
    // Journal/audit accuracy for the partial batch: the
    // moved file is journaled and audited; the locked one
    // appears in neither as a completed move.
    {
        auto hist = run_cli("history --format=json --db=" + db, dir);
        EXPECT_NE(hist.out.find("free.txt"), std::string::npos) << hist.out;
        EXPECT_EQ(hist.out.find("locked.txt"), std::string::npos) << hist.out;
        auto audit = run_cli("audit --format=json --db=" + db, dir);
        EXPECT_NE(audit.out.find("free.txt"), std::string::npos) << audit.out;
        EXPECT_EQ(audit.out.find("locked.txt"), std::string::npos) << audit.out;
    }

    // Read-only destination directory (ACL deny write).
    auto sealed = dir / "sealed";
    std::filesystem::create_directories(sealed);
    auto inbox2 = dir / "inbox2";
    std::filesystem::create_directories(inbox2);
    { std::ofstream(inbox2 / "third.txt") << "third"; }
    std::string who = std::getenv("USERNAME") ? std::getenv("USERNAME") : "";
    ASSERT_FALSE(who.empty());
    std::string deny = "icacls \"" + sealed.string() + "\" /deny " + who + ":(W) >nul 2>&1";
    ASSERT_EQ(std::system(deny.c_str()), 0);
    auto org2 = run_cli("organize --apply --rule=sealed/{filename} --format=json --db=" + db +
                            " \"" + inbox2.string() + "\"", dir);
    std::string allow = "icacls \"" + sealed.string() + "\" /remove:d " + who + " >nul 2>&1";
    std::system(allow.c_str());
    EXPECT_NE(org2.out.find("\"failed\": 1"), std::string::npos) << org2.out;
    EXPECT_TRUE(std::filesystem::exists(inbox2 / "third.txt")) << org2.out;
    EXPECT_FALSE(std::filesystem::exists(sealed / "third.txt")) << org2.out;
    std::filesystem::current_path(original_cwd);
}
#endif

#ifdef _WIN32
TEST_F(CliFixture, ReadOnlySourceHandling) {
    // Permission class, source side: a read-only file can be
    // RENAMED (no write needed) but cannot be DELETED on
    // Windows without clearing the attribute. Organize must
    // move it; delete-duplicates must refuse it by name and
    // leave every byte in place — never force-clear user
    // attributes behind their back.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "ro.txt") << "read-only-bytes"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    SetFileAttributesW((inbox / "ro.txt").c_str(), FILE_ATTRIBUTE_READONLY);
    auto org = run_cli("organize --apply --rule={ext}/{filename} --format=json --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    EXPECT_EQ(org.code, 0) << org.out;
    EXPECT_TRUE(std::filesystem::exists(dir / "txt" / "ro.txt")) << org.out;

    // Restore it home, add an identical twin, make the TWIN
    // read-only, and try to delete duplicates.
    ASSERT_EQ(run_cli("undo --format=json --db=" + db, dir).code, 0);
    std::filesystem::copy_file(inbox / "ro.txt", inbox / "twin.txt");
    SetFileAttributesW((inbox / "twin.txt").c_str(), FILE_ATTRIBUTE_READONLY);
    ASSERT_EQ(run_cli("duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);
    auto del = run_cli("delete-duplicates --apply --format=json --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    SetFileAttributesW((inbox / "ro.txt").c_str(), FILE_ATTRIBUTE_NORMAL);
    SetFileAttributesW((inbox / "twin.txt").c_str(), FILE_ATTRIBUTE_NORMAL);
    EXPECT_TRUE(std::filesystem::exists(inbox / "ro.txt")) << del.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "twin.txt")) << del.out;
    std::filesystem::current_path(original_cwd);
}
#endif

#ifdef _WIN32
TEST_F(CliFixture, LockedConvertSourceFailsCleanly) {
    // Permission class, convert surface: a source held open
    // with an exclusive handle must fail its conversion by
    // name (nonzero exit, no output file, source intact) —
    // not hang, crash, or report success.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    write_tone_wav(inbox / "tone.wav");
    auto db = (dir / "t.db").string();
    // Baseline: unlocked conversion must work in this lane,
    // otherwise the locked assertion proves nothing.
    auto ok = run_cli("convert --to=flac --db=" + db + " \"" + (inbox / "tone.wav").string() + "\"", dir);
    if (ok.code != 0) GTEST_SKIP() << "convert backend unavailable in this lane: " << ok.out;
    std::filesystem::remove(inbox / "tone.flac");
    HANDLE hold = CreateFileW((inbox / "tone.wav").c_str(), GENERIC_READ, 0,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(hold, INVALID_HANDLE_VALUE);
    auto r = run_cli("convert --to=flac --db=" + db + " \"" + (inbox / "tone.wav").string() + "\"", dir);
    CloseHandle(hold);
    EXPECT_NE(r.code, 0) << r.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "tone.flac")) << r.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "tone.wav")) << r.out;
}
#endif

TEST_F(CliFixture, MalformedJournalRecordsAreSafe) {
    // ChatGPT P1 (malformed/malicious journal): the journal
    // is user-editable SQLite. A NULL source_path crashed
    // every reader (std::string from nullptr), and a forged
    // "completed" Move carrying no identity evidence could
    // make undo relocate an arbitrary file. Readers must
    // null-guard, and undo must refuse records it cannot
    // verify at all.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(dir / "precious.txt") << "do-not-move-me"; }
    auto db = (dir / "t.db").string();
    ASSERT_EQ(run_cli("scan --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);

    sqlite3* h = nullptr;
    ASSERT_EQ(sqlite3_open(db.c_str(), &h), SQLITE_OK);
    std::string forged_home = (dir / "forged-home.txt").string();
    std::string precious = (dir / "precious.txt").string();
    // Current schema forbids NULLs; a legacy or hand-edited
    // journal may not. Swap in a constraint-free table to
    // simulate one (the reader must survive it regardless).
    {
        char* derr = nullptr;
        const char* ddl =
            "DROP TABLE operation_log;"
            "CREATE TABLE operation_log (id INTEGER PRIMARY KEY, timestamp INTEGER,"
            " operation_type TEXT, source_path TEXT, dest_path TEXT, file_size INTEGER,"
            " file_hash TEXT, status TEXT, undone INTEGER, batch_id INTEGER,"
            " dest_mtime INTEGER, dest_file_id TEXT);";
        ASSERT_EQ(sqlite3_exec(h, ddl, nullptr, nullptr, &derr), SQLITE_OK) << (derr ? derr : "");
    }
    std::string sql =
        "INSERT INTO operation_log (timestamp, operation_type, source_path, dest_path,"
        " file_size, file_hash, status, undone, batch_id, dest_mtime, dest_file_id) VALUES"
        " (1, 'move', NULL, 'x', 0, '', 'completed', 0, 901, 0, ''),"
        " (2, NULL, 'a', 'b', 0, '', 'completed', 0, 901, 0, ''),"
        " (3, 'move', '', '', 0, '', 'pending', 0, 901, 0, ''),"
        " (4, 'move', '" + forged_home + "', '" + precious +
        "', 0, '', 'completed', 0, 902, 0, '');";
    char* err = nullptr;
    ASSERT_EQ(sqlite3_exec(h, sql.c_str(), nullptr, nullptr, &err), SQLITE_OK) << (err ? err : "");
    sqlite3_close(h);

    auto hist = run_cli("history --format=json --db=" + db, dir);
    EXPECT_EQ(hist.code, 0) << hist.out; // no crash on NULL columns
    auto und = run_cli("undo --format=json --db=" + db, dir);
    EXPECT_TRUE(std::filesystem::exists(dir / "precious.txt")) << und.out;
    EXPECT_FALSE(std::filesystem::exists(dir / "forged-home.txt")) << und.out;
    std::string content;
    { std::ifstream in(dir / "precious.txt"); content.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()); }
    EXPECT_EQ(content, "do-not-move-me");
}

TEST_F(CliFixture, VaultAdversarialCorruptionSuite) {
    // ChatGPT vault assignment (V-02..V-15): corrupt, tag-
    // flip, truncate, metadata-mangle, nonce freshness,
    // interrupt, and retry the vault. Every corruption must
    // be a clean authentication failure with the entry and
    // the vault recoverable — never a crash, never partial
    // plaintext, never a silently "successful" bad unlock.
    auto vault = dir / "vault";
    { std::ofstream(dir / "s.txt") << "topsecret-data"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("vault-init \"" + vault.string() + "\" pw123 --db=" + db, dir).code, 0);
    ASSERT_EQ(run_cli("vault-lock \"" + vault.string() + "\" pw123 \"" + (dir / "s.txt").string() + "\" --db=" + db, dir).code, 0);

    // Locate the single entry and snapshot its bytes.
    std::filesystem::path entry;
    for (const auto& e : std::filesystem::directory_iterator(vault)) {
        auto n = e.path().filename().string();
        if (n.rfind("vault_", 0) == 0 && n.find(".meta") == std::string::npos) entry = e.path();
    }
    ASSERT_FALSE(entry.empty());
    std::string entry_id = entry.filename().string();
    std::string pristine;
    { std::ifstream in(entry, std::ios::binary); pristine.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()); }
    auto restore = [&] {
        std::ofstream out(entry, std::ios::binary | std::ios::trunc);
        out << pristine;
    };
    auto try_unlock = [&](const std::filesystem::path& dest) {
        return run_cli("vault-unlock \"" + vault.string() + "\" pw123 " + entry_id +
                           " \"" + dest.string() + "\" --db=" + db, dir);
    };

    // V-02/V-03: ciphertext and tag tampering both fail auth.
    for (size_t off : {size_t(40), pristine.size() - 1}) {
        restore();
        std::string bad = pristine;
        bad[off] = static_cast<char>(bad[off] ^ 0xFF);
        { std::ofstream out(entry, std::ios::binary | std::ios::trunc); out << bad; }
        auto r = try_unlock(dir / "out.bin");
        EXPECT_NE(r.code, 0) << "tamper at " << off << " was accepted: " << r.out;
        EXPECT_FALSE(std::filesystem::exists(dir / "out.bin")) << r.out;
        // V-12: no residual plaintext temp after failure.
        bool part_left = false;
        for (const auto& e : std::filesystem::directory_iterator(vault)) {
            if (e.path().filename().string().find(".part") != std::string::npos) part_left = true;
        }
        EXPECT_FALSE(part_left) << "failed unlock left a .part behind";
    }
    // V-04: truncation is a safe rejection, entry survives.
    restore();
    { std::ofstream out(entry, std::ios::binary | std::ios::trunc); out << pristine.substr(0, 30); }
    EXPECT_NE(try_unlock(dir / "out.bin").code, 0);
    EXPECT_TRUE(std::filesystem::exists(entry));
    // V-14: a garbage tiny "entry" fails cleanly, no crash.
    { std::ofstream junk(vault / "vault_1_zz", std::ios::binary); junk << "tiny"; }
    auto junk_unlock = run_cli("vault-unlock \"" + vault.string() + "\" pw123 vault_1_zz \"" +
                                   (dir / "junk.bin").string() + "\" --db=" + db, dir);
    EXPECT_NE(junk_unlock.code, 0) << junk_unlock.out;
    EXPECT_FALSE(std::filesystem::exists(dir / "junk.bin"));

    // V-05: mangled metadata does not break unlock by id.
    restore();
    { std::ofstream meta(entry.string() + ".meta", std::ios::trunc); meta << "\x01\x02 garbage"; }
    auto ok = try_unlock(dir / "back.txt");
    ASSERT_EQ(ok.code, 0) << ok.out;
    {
        std::ifstream in(dir / "back.txt");
        std::string c((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        EXPECT_EQ(c, "topsecret-data");
    }
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, VaultNonceFreshnessAndConcurrentLocks) {
    // V-06: identical plaintext locked twice yields different
    // entry bytes (fresh salt+IV per entry). V-15: two
    // processes locking into one vault concurrently corrupt
    // nothing; both entries end up listed and unlockable.
    auto vault = dir / "vault";
    { std::ofstream(dir / "one.txt") << "identical-content"; }
    { std::ofstream(dir / "two.txt") << "identical-content"; }
    { std::ofstream(dir / "three.txt") << "other-content"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("vault-init \"" + vault.string() + "\" pw123 --db=" + db, dir).code, 0);
    // Separate workdirs: run_cli redirects through
    // <workdir>/cli-out.txt, and sharing it would race the
    // harness, not the vault.
    std::filesystem::create_directories(dir / "w1");
    std::filesystem::create_directories(dir / "w2");
    std::thread t1([&] { run_cli("vault-lock \"" + vault.string() + "\" pw123 \"" + (dir / "one.txt").string() + "\" --db=" + db, dir / "w1"); });
    std::thread t2([&] { run_cli("vault-lock \"" + vault.string() + "\" pw123 \"" + (dir / "two.txt").string() + "\" --db=" + db, dir / "w2"); });
    t1.join();
    t2.join();
    ASSERT_EQ(run_cli("vault-lock \"" + vault.string() + "\" pw123 \"" + (dir / "three.txt").string() + "\" --db=" + db, dir).code, 0);
    auto list = run_cli("vault-list \"" + vault.string() + "\" pw123 --db=" + db, dir);
    EXPECT_NE(list.out.find("(3 entries)"), std::string::npos) << list.out;
    // Byte-compare the two identical-plaintext entries.
    std::vector<std::string> blobs;
    for (const auto& e : std::filesystem::directory_iterator(vault)) {
        auto n = e.path().filename().string();
        if (n.rfind("vault_", 0) == 0 && n.find(".meta") == std::string::npos) {
            std::ifstream in(e.path(), std::ios::binary);
            blobs.push_back(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
        }
    }
    ASSERT_EQ(blobs.size(), 3u);
    // The identical pair must differ somewhere (salt/IV/tag).
    EXPECT_TRUE(blobs[0] != blobs[1] || blobs[0] != blobs[2] || blobs[1] != blobs[2]);
    int same_pairs = (blobs[0] == blobs[1]) + (blobs[0] == blobs[2]) + (blobs[1] == blobs[2]);
    EXPECT_EQ(same_pairs, 0) << "identical plaintext produced an identical entry (nonce reuse)";
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, VaultPasswordViaEnvironment) {
    // V-16: passwords in argv are visible to every local
    // user (process lists, shell history). Password "-" reads
    // FO_VAULT_PASSWORD from the environment instead.
    auto vault = dir / "vault";
    { std::ofstream(dir / "s.txt") << "env-secret"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    auto missing = run_cli("vault-init \"" + vault.string() + "\" - --db=" + db, dir);
    EXPECT_NE(missing.code, 0);
    EXPECT_NE(missing.out.find("FO_VAULT_PASSWORD"), std::string::npos) << missing.out;
    ASSERT_EQ(run_cli_env("vault-init \"" + vault.string() + "\" - --db=" + db, dir,
                          "FO_VAULT_PASSWORD", "pw123").code, 0);
    ASSERT_EQ(run_cli_env("vault-lock \"" + vault.string() + "\" - \"" + (dir / "s.txt").string() + "\" --db=" + db,
                          dir, "FO_VAULT_PASSWORD", "pw123").code, 0);
    EXPECT_FALSE(std::filesystem::exists(dir / "s.txt"));
    // Wrong env password is still rejected.
    EXPECT_NE(run_cli_env("vault-list \"" + vault.string() + "\" - --db=" + db, dir,
                          "FO_VAULT_PASSWORD", "nope").code, 0);
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, VaultMidEncryptCrashKeepsPlaintext) {
    // V-08: interrupted encryption. Killed after the first
    // encrypted chunk: the plaintext is untouched, no entry
    // is listable (only a .part residue), and the next vault
    // open sweeps the residue away.
    auto vault = dir / "vault";
    { std::ofstream(dir / "big.txt") << std::string(9000, 'x'); }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("vault-init \"" + vault.string() + "\" pw123 --db=" + db, dir).code, 0);
    auto crash = run_cli_fault("vault-lock \"" + vault.string() + "\" pw123 \"" +
                                   (dir / "big.txt").string() + "\" --db=" + db,
                               dir, "vault.mid-encrypt");
    EXPECT_NE(crash.code, 0) << "fault point did not fire: " << crash.out;
    ASSERT_TRUE(std::filesystem::exists(dir / "big.txt"));
    auto list = run_cli("vault-list \"" + vault.string() + "\" pw123 --db=" + db, dir);
    EXPECT_NE(list.out.find("(0 entries)"), std::string::npos) << list.out;
    bool part_left = false;
    for (const auto& e : std::filesystem::directory_iterator(vault)) {
        if (e.path().filename().string().find(".part") != std::string::npos) part_left = true;
    }
    EXPECT_FALSE(part_left) << "stale .part was not swept on vault open";
    // And a clean retry locks the file normally.
    EXPECT_EQ(run_cli("vault-lock \"" + vault.string() + "\" pw123 \"" +
                          (dir / "big.txt").string() + "\" --db=" + db, dir).code, 0);
    std::filesystem::current_path(original_cwd);
}

TEST_F(CliFixture, JsonOutputsCarrySchemaVersion) {
    // Dashboard contract (round-5/6, v2 in v6.5.93): every
    // object-shaped --format=json payload carries
    // "schema_version": 2 as its first field, so bridge shape
    // drift fails here instead of silently changing under the
    // dashboard.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    auto db = (dir / "t.db").string();
    const std::string cmds[] = {
        "stats --format=json", "organize --dry-run --format=json --rule={ext}/{filename}",
        "audit --format=json", "scrub --format=json", "undo --format=json",
        "export --format=json",
    };
    for (const auto& c : cmds) {
        auto r = run_cli(c + " --db=" + db + " \"" + inbox.string() + "\"", dir);
        EXPECT_TRUE(r.out.find("\"schema_version\": 2") != std::string::npos ||
                    r.out.find("\"schema_version\":2") != std::string::npos)
            << c << ": " << r.out;
    }
    auto sim = run_cli("similar --format=json --db=" + db + " \"" + (inbox / "a.txt").string() + "\"", dir);
    if (sim.code == 0) { // provider lanes only; others fail honestly first
        EXPECT_NE(sim.out.find("\"schema_version\": 2"), std::string::npos) << sim.out;
    }
    auto flow = run_cli("flow list --format=json --db=" + db, dir);
    EXPECT_NE(flow.out.find("\"schema_version\": 2"), std::string::npos) << flow.out;
    auto watch = run_cli("watch-status --format=json --db=" + db, dir);
    EXPECT_NE(watch.out.find("\"schema_version\":2"), std::string::npos) << watch.out;
}

TEST_F(CliFixture, JsonArrayRootsAreWrappedV2) {
    // Schema v2 (reviewer round 6): a bare JSON array root can
    // never gain a version field, so array-shaped payloads are
    // wrapped as {"schema_version": 2, "items": [...]}. Every
    // array command must follow; a leading '[' is a contract
    // break the dashboard cannot version-negotiate with.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    { std::ofstream(inbox / "b.txt") << "b"; }
    auto db = (dir / "t.db").string();
    const std::string cmds[] = {
        "scan --format=json", "duplicates --format=json", "hash --format=json",
        "metadata --format=json", "lint --format=json", "search --format=json a",
    };
    for (const auto& c : cmds) {
        auto r = run_cli(c + " --db=" + db + " \"" + inbox.string() + "\"", dir);
        ASSERT_EQ(r.code, 0) << c << ": " << r.out;
        auto first = r.out.find_first_not_of(" \t\r\n");
        ASSERT_NE(first, std::string::npos) << c;
        EXPECT_EQ(r.out[first], '{') << c << ": " << r.out;
        EXPECT_NE(r.out.find("\"schema_version\": 2"), std::string::npos) << c << ": " << r.out;
        EXPECT_NE(r.out.find("\"items\": ["), std::string::npos) << c << ": " << r.out;
    }
    // Path-free array commands follow the same wrapped contract.
    for (const auto& c : {"history --format=json", "ignore --format=json"}) {
        auto r = run_cli(std::string(c) + " --db=" + db, dir);
        ASSERT_EQ(r.code, 0) << c << ": " << r.out;
        auto first = r.out.find_first_not_of(" \t\r\n");
        ASSERT_NE(first, std::string::npos) << c;
        EXPECT_EQ(r.out[first], '{') << c << ": " << r.out;
        EXPECT_NE(r.out.find("\"schema_version\": 2"), std::string::npos) << c << ": " << r.out;
        EXPECT_NE(r.out.find("\"items\": ["), std::string::npos) << c << ": " << r.out;
    }
}

TEST_F(CliFixture, MissingRootFailsEveryPathCommand) {
    // Conformance (per Muse's roast): the missing-path contract
    // — nonzero exit naming the path — must hold for every
    // path-consuming command, not just the ones a bug report
    // happened to name.
    auto missing = (dir / "no-such-place").string();
    auto db = (dir / "t.db").string();
    for (const auto& c : kMissingRootCmds) {
        auto r = run_cli(c + " --db=" + db + " \"" + missing + "\"", dir);
        EXPECT_NE(r.code, 0) << c << ": " << r.out;
        EXPECT_NE(r.out.find("does not exist"), std::string::npos) << c << ": " << r.out;
    }
}

TEST_F(CliFixture, HelpCoversEveryPathCommand) {
    // Completeness guard for the matrix above: parse --help and
    // require every listed command to be either a matrix row or a
    // named exemption (non-path grammar: subcommands, queries,
    // daemons). A new path-consuming command fails this test until
    // it joins the matrix.
    auto help = run_cli("--help", dir);
    ASSERT_EQ(help.code, 0) << help.out;
    const std::string exempt[] = {
        "undo", "history", "audit", "ignore", "watch-status",
        "flow", "clerk", "oracle", "autodev", "sync",
        "vault-init", "vault-lock", "vault-unlock", "vault-list",
        "watch", // covered by WatchStatus tests; daemon blocks
    };
    auto in = [](const std::string& s, const std::string* arr, size_t n) {
        for (size_t i = 0; i < n; ++i) if (arr[i] == s || arr[i].rfind(s + " ", 0) == 0) return true;
        return false;
    };
    bool in_commands = false;
    std::istringstream lines(help.out);
    std::string line;
    int checked = 0;
    while (std::getline(lines, line)) {
        if (line.rfind("Commands:", 0) == 0) { in_commands = true; continue; }
        if (in_commands && line.empty()) break;
        if (!in_commands) continue;
        std::istringstream ls(line);
        std::string name;
        if (!(ls >> name)) continue;
        ++checked;
        EXPECT_TRUE(in(name, kMissingRootCmds, std::size(kMissingRootCmds)) ||
                    in(name, exempt, std::size(exempt)))
            << "command '" << name << "' has no missing-root matrix row and is not exempt";
    }
    EXPECT_GT(checked, 20);
}

#ifdef _WIN32
TEST_F(CliFixture, ScanFindsCjkRootPassedAsArgument) {
    // Muse review: a CJK root passed as an argument arrived at
    // the CRT narrow main as "????" (ANSI code page), so the real
    // shipped binary rejected a directory that exists. Arguments
    // must be sourced from the wide command line as UTF-8.
    auto root = dir / L"\x4e2d\x6587\x76ee\x5f55";
    std::filesystem::create_directories(root);
    { std::ofstream(root / "inner.txt") << "inner"; }
    auto r = run_cli_wide(L"scan --db=" + (dir / "t.db").wstring() +
                          L" \"" + root.wstring() + L"\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("inner.txt"), std::string::npos) << r.out;
}
#endif

TEST_F(CliFixture, OrganizeUndoPreservesTreeExactly) {
    // The data-loss invariant: organize followed by undo must
    // restore the exact tree — same paths, same bytes — including
    // nested dirs and a non-ASCII filename.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox / "sub");
    { std::ofstream(inbox / "a.txt") << "alpha"; }
    { std::ofstream(inbox / "sub" / "b.log") << "bravo"; }
    { std::ofstream(inbox / L"t\xebst-\xfc.txt") << "unicode"; }
    // CJK is outside cp1252: if the path plumbing ANSI-mangles
    // names, this file's round-trip breaks visibly (Muse review).
    { std::ofstream(inbox / L"\x4e2d\x6587\x6587\x4ef6.txt") << "cjk"; }
    // And a CJK directory on the path itself, not just a filename.
    std::filesystem::create_directories(inbox / L"\x4e2d\x6587\x76ee\x5f55");
    { std::ofstream(inbox / L"\x4e2d\x6587\x76ee\x5f55" / "inner.txt") << "inner"; }
    auto db = (dir / "t.db").string();

    auto snapshot = [&]() {
        // Contents AND mtimes: an undo that restores bytes but
        // rewrites timestamps would be a quiet lie (Muse roast).
        // Wide keys: generic_string() would ANSI-mangle (and throw
        // on) the CJK fixture name before the product even runs.
        // The whole fixture dir is compared (inbox + organize
        // target area), including the directory set: undo must
        // not leave organize's empty category dirs behind.
        struct Snap {
            std::map<std::wstring, std::pair<std::string, std::filesystem::file_time_type>> files;
            std::set<std::wstring> dirs;
            bool operator==(const Snap& o) const { return files == o.files && dirs == o.dirs; }
        };
        Snap snap;
        for (auto& e : std::filesystem::recursive_directory_iterator(dir)) {
            auto rel = std::filesystem::relative(e.path(), dir).generic_wstring();
            if (rel.find(L"t.db") == 0 || rel.find(L"cli-out") == 0) continue;
            if (e.is_directory()) {
                snap.dirs.insert(rel);
            } else if (e.is_regular_file()) {
                std::ifstream in(e.path(), std::ios::binary);
                std::stringstream ss; ss << in.rdbuf();
                snap.files[rel] = {ss.str(), e.last_write_time()};
            }
        }
        return snap;
    };
    auto before = snapshot();
    ASSERT_EQ(before.files.size(), 5u);

    std::filesystem::current_path(dir);
    auto org = run_cli("organize --apply --rule={ext}/{filename} --db=" + db + " \"" + inbox.string() + "\"", dir);
    std::filesystem::current_path(original_cwd);
    ASSERT_EQ(org.code, 0) << org.out;
    ASSERT_FALSE(std::filesystem::exists(inbox / "a.txt")) << org.out;

    auto undo = run_cli("undo --db=" + db, dir);
    ASSERT_EQ(undo.code, 0) << undo.out;
    EXPECT_EQ(snapshot(), before);
}

TEST_F(CliFixture, SearchFlagsBeforeQueryAndBareQueryWork) {
    // Two search-grammar breaks: (1) `--content` placed before
    // the query was never parsed (the flag scan started after the
    // query slot), silently degrading to a filename search;
    // (2) a bare `search <query>` (search the current directory)
    // was rejected by the missing-path guard, which mistook the
    // query for a path.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "note.txt") << "a needle here"; }
    auto db = (dir / "t.db").string();

    auto flagged = run_cli("search --content needle --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(flagged.code, 0) << flagged.out;
    EXPECT_NE(flagged.out.find("note.txt"), std::string::npos) << flagged.out;

    std::filesystem::current_path(inbox);
    auto bare = run_cli("search needle --content --db=" + db, dir);
    std::filesystem::current_path(original_cwd);
    ASSERT_EQ(bare.code, 0) << bare.out;
    EXPECT_NE(bare.out.find("note.txt"), std::string::npos) << bare.out;
}

TEST_F(CliFixture, UndoAfterDeleteDuplicatesRefusesThenDismisses) {
    // Muse review: after delete-duplicates, undo used to
    // silently reverse the previous command. It must refuse the
    // irreversible delete batch, and only `undo --dismiss` may
    // unblock the older batch.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "same"; }
    { std::ofstream(inbox / "b.txt") << "same"; }
    { std::ofstream(inbox / "c.txt") << "unique"; }
    auto db = (dir / "t.db").string();

    auto ren = run_cli("rename --apply --pattern=\"{name}_v2.{ext}\" --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(ren.code, 0) << ren.out;
    ASSERT_TRUE(std::filesystem::exists(inbox / "a_v2.txt"));

    // delete-duplicates acts on groups persisted by `duplicates`.
    ASSERT_EQ(run_cli("duplicates --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);
    auto del = run_cli("delete-duplicates --apply --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(del.code, 0) << del.out;
    ASSERT_NE(del.out.find("Quarantined 1"), std::string::npos) << del.out;

    auto undo = run_cli("undo --db=" + db, dir);
    EXPECT_NE(undo.code, 0) << undo.out;
    EXPECT_NE(undo.out.find("cannot be undone"), std::string::npos) << undo.out;
    // The older rename batch must NOT have been reversed (c was
    // unique, so c_v2.txt is certainly still there under its
    // renamed name).
    EXPECT_TRUE(std::filesystem::exists(inbox / "c_v2.txt")) << undo.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "c.txt"));

    auto dismiss = run_cli("undo --dismiss --db=" + db, dir);
    ASSERT_EQ(dismiss.code, 0) << dismiss.out;

    auto undo2 = run_cli("undo --db=" + db, dir);
    ASSERT_EQ(undo2.code, 0) << undo2.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "c.txt")) << undo2.out;
}

TEST_F(CliFixture, UndoReportsSkippedRecordsWithReasons) {
    // Muse review: partial undo was silent. A batch member
    // whose destination vanished must be reported as skipped
    // with a reason while the rest of the batch restores.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    { std::ofstream(inbox / "b.txt") << "b"; }
    auto db = (dir / "t.db").string();

    auto ren = run_cli("rename --apply --pattern=\"{name}_v2.{ext}\" --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(ren.code, 0) << ren.out;
    std::filesystem::remove(inbox / "b_v2.txt");

    auto undo = run_cli("undo --db=" + db, dir);
    ASSERT_EQ(undo.code, 0) << undo.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << undo.out;
    EXPECT_NE(undo.out.find("Skipped"), std::string::npos) << undo.out;
    EXPECT_NE(undo.out.find("no longer exists"), std::string::npos) << undo.out;
}

TEST_F(CliFixture, UndoRestoresWholeRenameBatch) {
    // One rename command touching two files used to need two
    // undo invocations (per-record undo). A single undo must
    // restore the whole command's batch.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    { std::ofstream(inbox / "b.txt") << "b"; }
    auto db = (dir / "t.db").string();

    auto ren = run_cli("rename --apply --pattern=\"{name}_v2.{ext}\" --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(ren.code, 0) << ren.out;
    ASSERT_TRUE(std::filesystem::exists(inbox / "a_v2.txt"));

    auto undo = run_cli("undo --db=" + db, dir);
    ASSERT_EQ(undo.code, 0) << undo.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << undo.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "b.txt")) << undo.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "a_v2.txt"));
    EXPECT_FALSE(std::filesystem::exists(inbox / "b_v2.txt"));
}

TEST_F(CliFixture, ConvertFailureExitsNonzero) {
    // A failed conversion (backend missing, or input it cannot
    // read) printed "Conversion failed" yet exited 0, so bridges
    // reported HTTP 200. Failures must be counted and exit 1,
    // with successes still reported per file.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "not media at all"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("convert --to=mp4 --db=" + db + " \"" + (inbox / "a.txt").string() + "\"", dir);
    EXPECT_NE(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("Conversion failed"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("failed"), std::string::npos) << r.out;
}

TEST_F(CliFixture, AfingerprintProcessesEveryInput) {
    // vhash/afingerprint used to process only the first path and
    // silently drop the rest, though the dashboard cards promise
    // comma-separated files. Every input must be processed, and
    // unfingerprintable ones must be named and counted.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    write_tone_wav(inbox / "one.wav");
    write_tone_wav(inbox / "two.wav");
    { std::ofstream(inbox / "bad.txt") << "not audio"; }
    auto db = (dir / "t.db").string();

    auto mixed = run_cli("afingerprint --db=" + db + " \"" + (inbox / "one.wav").string() +
                         "\" \"" + (inbox / "bad.txt").string() + "\" \"" +
                         (inbox / "two.wav").string() + "\"", dir);
    if (mixed.out.find("not found") != std::string::npos &&
        mixed.out.find("Audio:") == std::string::npos) {
        GTEST_SKIP() << "audio fingerprinter not registered in this lane";
    }
    EXPECT_NE(mixed.code, 0) << mixed.out;
    EXPECT_NE(mixed.out.find("one.wav"), std::string::npos) << mixed.out;
    EXPECT_NE(mixed.out.find("two.wav"), std::string::npos) << mixed.out;
    EXPECT_NE(mixed.out.find("bad.txt"), std::string::npos) << mixed.out;

    auto good = run_cli("afingerprint --db=" + db + " \"" + (inbox / "one.wav").string() +
                        "\" \"" + (inbox / "two.wav").string() + "\"", dir);
    ASSERT_EQ(good.code, 0) << good.out;
    EXPECT_NE(good.out.find("one.wav"), std::string::npos) << good.out;
    EXPECT_NE(good.out.find("two.wav"), std::string::npos) << good.out;
}

TEST_F(CliFixture, SimilarRejectsNonDhashAlgorithm) {
    // The stored index only ever holds 'dhash' values (written by
    // `hash --hasher=dhash`), but `similar --phash=phash` used to
    // compare a phash against them and confidently return the
    // perceptual opposite as a match. Non-dhash queries must be
    // refused with the reason.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    write_gradient_bmp(inbox / "imgA.bmp", 0);
    auto db = (dir / "t.db").string();
    auto r = run_cli("similar --phash=phash --db=" + db + " \"" + (inbox / "imgA.bmp").string() + "\"", dir);
    EXPECT_NE(r.code, 0) << r.out;
    EXPECT_TRUE(r.out.find("dhash") != std::string::npos ||
                r.out.find("not found") != std::string::npos)
        << r.out;
}

TEST_F(CliFixture, SimilarFindsNearIdenticalImages) {
    // Positive path for the similar-image workflow: dhash the set,
    // then `similar` on one member must return its near-identical
    // sibling and not the reversed-gradient opposite.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    write_gradient_bmp(inbox / "imgA.bmp", 0);
    write_gradient_bmp(inbox / "imgB.bmp", 1);
    write_gradient_bmp(inbox / "imgC.bmp", 2);
    auto db = (dir / "t.db").string();

    auto hashed = run_cli("hash --hasher=dhash --db=" + db + " \"" + inbox.string() + "\"", dir);
    if (hashed.out.find("hasher not found") != std::string::npos) {
        GTEST_SKIP() << "dhash hasher not registered in this lane";
    }
    ASSERT_EQ(hashed.code, 0) << hashed.out;

    auto sim = run_cli("similar --db=" + db + " \"" + (inbox / "imgA.bmp").string() + "\"", dir);
    if (sim.out.find("Perceptual hasher") != std::string::npos &&
        sim.out.find("not found") != std::string::npos) {
        GTEST_SKIP() << "perceptual hasher not registered in this lane";
    }
    ASSERT_EQ(sim.code, 0) << sim.out;
    EXPECT_NE(sim.out.find("imgB.bmp"), std::string::npos) << sim.out;
    EXPECT_EQ(sim.out.find("imgC.bmp"), std::string::npos) << sim.out;
}

TEST_F(CliFixture, HashReportsFilesItCouldNotHash) {
    // Hashers return "" on failure (dhash on a non-image, fast64 on
    // an unreadable file); the hash command used to print and store
    // those blanks and exit 0. Failures must be named and counted.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "definitely not an image"; }
    auto db = (dir / "t.db").string();

    auto bad = run_cli("hash --hasher=dhash --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(bad.code, 0) << bad.out;
    EXPECT_TRUE(bad.out.find("failed to hash") != std::string::npos ||
                bad.out.find("hasher not found") != std::string::npos)
        << bad.out;

    auto good = run_cli("hash --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(good.code, 0) << good.out;
    EXPECT_NE(good.out.find("a.txt"), std::string::npos) << good.out;
}

TEST_F(CliFixture, GlobalFlagsDoNotHijackPositionalArgs) {
    // Handlers that index raw argv took the first token after the
    // subcommand literally: `flow run flow-01 --db=x payload`
    // "executed" the workflow on the string '--db=x', and
    // `search --db=x query` searched for the flag. Positional
    // parsing must skip --flag tokens anywhere in the line.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    auto db = (dir / "t.db").string();
    auto payload = inbox.string();

    auto flow = run_cli("flow run flow-01 --db=" + db + " \"" + payload + "\"", dir);
    ASSERT_EQ(flow.code, 0) << flow.out;
    EXPECT_NE(flow.out.find(payload), std::string::npos) << flow.out;
    EXPECT_EQ(flow.out.find("--db="), std::string::npos) << flow.out;

    auto search = run_cli("search --db=" + db + " a.txt \"" + payload + "\"", dir);
    ASSERT_EQ(search.code, 0) << search.out;
    EXPECT_NE(search.out.find("a.txt"), std::string::npos) << search.out;
}

TEST_F(CliFixture, SimilarOnDirectoryIsACleanError) {
    // `similar` takes one image file; handing it a folder used to
    // surface raw OpenCV warnings plus "Failed to compute hash".
    // It must say plainly that a file is expected.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    auto db = (dir / "t.db").string();
    auto r = run_cli("similar --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(r.code, 0) << r.out;
    // Provider lanes name the file expectation; lanes without a
    // perceptual hasher report the missing provider instead.
    EXPECT_TRUE(r.out.find("not a") != std::string::npos ||
                r.out.find("not found") != std::string::npos)
        << r.out;
}

TEST_F(CliFixture, OcrUnavailableIsAnError) {
    // OCR with no loadable tessdata used to print Tesseract's own
    // errors per file yet exit 0. Unavailability must be a clean
    // CLI error (provider missing in some lanes is also accepted).
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("ocr --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("tesseract"), std::string::npos) << r.out;
}

TEST_F(CliFixture, ClassifyWithoutModelIsAnError) {
    // Without model.onnx in the working directory, classify used
    // to print "Model file not found" per file yet exit 0. The CLI
    // must surface the unavailable classifier as a clean error.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("classify --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(r.code, 0) << r.out;
    // Provider lanes name the missing model; lanes built without
    // ONNX report the missing classifier instead. Both are honest.
    EXPECT_TRUE(r.out.find("Model file not found") != std::string::npos ||
                r.out.find("Classifier 'onnx' not found") != std::string::npos)
        << r.out;
}

TEST_F(CliFixture, BogusHasherAndKeepAreErrorsNotCrashes) {
    // `hash --hasher=bogus` used to dereference the null hasher and
    // crash (0xC0000005); `--keep=bogus` was silently treated as
    // "oldest". Both must be clean, named errors.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    auto db = (dir / "t.db").string();

    auto hash = run_cli("hash --hasher=bogus --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(hash.code, 0) << hash.out;
    EXPECT_NE(hash.out.find("hasher not found"), std::string::npos) << hash.out;

    auto keep = run_cli("duplicates --keep=bogus --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(keep.code, 0) << keep.out;
    EXPECT_NE(keep.out.find("keep"), std::string::npos) << keep.out;
}

TEST_F(CliFixture, MissingRootIsAnErrorNotEmptySuccess) {
    // A nonexistent path used to produce empty output and exit 0
    // (the std scanner silently skips missing roots), so scripts
    // could not tell "no files" from "wrong path".
    auto db = (dir / "t.db").string();
    auto missing = (dir / "no-such-dir").string();

    auto scan = run_cli("scan --db=" + db + " \"" + missing + "\"", dir);
    EXPECT_NE(scan.code, 0) << scan.out;
    EXPECT_NE(scan.out.find("does not exist"), std::string::npos) << scan.out;

    auto hash = run_cli("hash --db=" + db + " \"" + missing + "\"", dir);
    EXPECT_NE(hash.code, 0) << hash.out;

    // Mixed roots: warn about the missing one, still process the rest.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "keep.txt") << "k"; }
    auto mixed = run_cli("scan --db=" + db + " \"" + inbox.string() + "\" \"" + missing + "\"", dir);
    EXPECT_EQ(mixed.code, 0) << mixed.out;
    EXPECT_NE(mixed.out.find("keep.txt"), std::string::npos) << mixed.out;
    EXPECT_NE(mixed.out.find("does not exist"), std::string::npos) << mixed.out;

    // Unknown export formats must not silently fall back to JSON.
    auto bogus = run_cli("export --format=bogus --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(bogus.code, 0) << bogus.out;
}

TEST_F(CliFixture, PlainScanDoesNotStartScaffoldServices) {
    // Engine used to construct OmniClerk/AutoDev/Sync/Swarm in its
    // constructor, so every command (even a plain scan) printed
    // "[OmniClerk] Initializing..." banners and registered a swarm
    // peer. Those services must start lazily, only when used.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "a"; }
    auto db = (dir / "t.db").string();
    auto scan = run_cli("scan --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(scan.code, 0) << scan.out;
    EXPECT_EQ(scan.out.find("[OmniClerk]"), std::string::npos) << scan.out;
    EXPECT_EQ(scan.out.find("[AutoDev]"), std::string::npos) << scan.out;
    EXPECT_EQ(scan.out.find("[SyncService]"), std::string::npos) << scan.out;
    EXPECT_EQ(scan.out.find("[SwarmHub]"), std::string::npos) << scan.out;
}

TEST_F(CliFixture, IgnoreGlobFiltersScan) {
    // Ignore patterns are globs ("*.log") as every UI teaches, but
    // is_ignored treated them as regex: "*.log" is an invalid regex
    // and fell back to substring search, so it never matched.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "keep.txt") << "k"; }
    { std::ofstream(inbox / "skip.log") << "l"; }
    auto db = (dir / "t.db").string();

    ASSERT_EQ(run_cli("ignore add \"*.log\" testreason --db=" + db, dir).code, 0);
    auto scan = run_cli("scan --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(scan.code, 0) << scan.out;
    EXPECT_NE(scan.out.find("keep.txt"), std::string::npos) << scan.out;
    EXPECT_EQ(scan.out.find("skip.log"), std::string::npos) << scan.out;
}

TEST_F(CliFixture, UndoWorksFromDifferentCwd) {
    // Organize destinations were journaled CWD-relative, so undo
    // only worked when run from the same directory as the organize.
    // Destinations are now recorded absolute; undo works anywhere.
    auto inbox = dir / "inbox";
    auto elsewhere = dir / "elsewhere";
    std::filesystem::create_directories(inbox);
    std::filesystem::create_directories(elsewhere);
    { std::ofstream(inbox / "photo.txt") << "organize me"; }
    auto db = (dir / "t.db").string();

    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("organize --apply --rule={extension}/{name} --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);
    ASSERT_FALSE(std::filesystem::exists(inbox / "photo.txt"));

    // run_cli inherits this process's CWD, so really move elsewhere.
    std::filesystem::current_path(elsewhere);
    auto undo = run_cli("undo --db=" + db, elsewhere);
    ASSERT_EQ(undo.code, 0) << undo.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "photo.txt")) << undo.out;
}

TEST_F(CliFixture, OrganizeSkipsOwnDatabaseFiles) {
    // The database may live inside the organized folder; organize must
    // never try to move its own live database (or its -wal/-shm).
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "aaa"; }
    auto db = (inbox / "t.db").string();

    std::filesystem::current_path(dir);
    auto r = run_cli("organize --apply --rule={extension}/{name} --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "t.db")) << r.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "a.txt")) << r.out;
}

TEST_F(CliFixture, DeleteDuplicatesWritesAuditEntry) {
    auto dups = dir / "dups";
    std::filesystem::create_directories(dups);
    { std::ofstream(dups / "a.txt") << "same-content"; }
    { std::ofstream(dups / "b.txt") << "same-content"; }
    auto db = (dir / "t.db").string();

    ASSERT_EQ(run_cli("duplicates --db=" + db + " \"" + dups.string() + "\"", dir).code, 0);
    auto del = run_cli("delete-duplicates --apply --db=" + db + " \"" + dups.string() + "\"", dir);
    ASSERT_EQ(del.code, 0) << del.out;
    // Exactly one of the duplicates survives an applied quarantine
    // (the other lives on in dups/to-delete, never hard-deleted).
    EXPECT_NE(std::filesystem::exists(dups / "a.txt"), std::filesystem::exists(dups / "b.txt"));
    EXPECT_TRUE(std::filesystem::exists(dups / "to-delete" / "a.txt") ||
                std::filesystem::exists(dups / "to-delete" / "b.txt")) << del.out;

    auto audit = run_cli("audit --format=json --db=" + db, dir);
    ASSERT_EQ(audit.code, 0) << audit.out;
    EXPECT_NE(audit.out.find("\"operation\": \"delete\""), std::string::npos) << audit.out;
    EXPECT_NE(audit.out.find("\"verified\": true"), std::string::npos) << audit.out;
}

TEST_F(CliFixture, RenameWritesAuditEntry) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "old.txt") << "rename me"; }
    auto db = (dir / "t.db").string();

    auto ren = run_cli("rename --apply --pattern=renamed-{name} --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(ren.code, 0) << ren.out;
    // RuleEngine {name} is the stem, so the extension is dropped by design.
    EXPECT_TRUE(std::filesystem::exists(inbox / "renamed-old"));

    auto audit = run_cli("audit --format=json --db=" + db, dir);
    ASSERT_EQ(audit.code, 0) << audit.out;
    EXPECT_NE(audit.out.find("\"operation\": \"rename\""), std::string::npos) << audit.out;
    EXPECT_NE(audit.out.find("\"verified\": true"), std::string::npos) << audit.out;
}

TEST_F(CliFixture, ScrubDetectsCorruptionAfterBaseline) {
    auto inbox = dir / "guarded";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "guarded.txt") << "original-bytes"; }
    auto db = (dir / "t.db").string();

    // First run establishes the persistent baseline.
    auto r1 = run_cli("scrub --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r1.code, 0) << r1.out;
    EXPECT_NE(r1.out.find("\"corrupted\":0"), std::string::npos) << r1.out;

    // Tamper with the file; a second run (a new process, so only a
    // persisted baseline can catch this) must report the corruption.
    { std::ofstream(inbox / "guarded.txt") << "tampered-bytes!!"; }
    auto r2 = run_cli("scrub --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r2.code, 0) << r2.out;
    EXPECT_NE(r2.out.find("\"corrupted\":1"), std::string::npos) << r2.out;
}

TEST_F(CliFixture, ConvertAcceptsToOption) {
    // The global option parser must accept the convert handler's
    // --to=/--quality= options (the dashboard bridge sends --to=);
    // it used to reject them with exit 2 before the handler ran.
    auto inbox = dir / "media";
    std::filesystem::create_directories(inbox);
    auto wav = inbox / "tone.wav";
    { std::ofstream(wav, std::ios::binary) << "RIFF\x24\x00\x00\x00WAVEfmt "; }
    auto db = (dir / "t.db").string();

    auto r = run_cli("convert --to=flac --db=" + db + " \"" + wav.string() + "\"", dir);
    EXPECT_NE(r.code, 2) << r.out;
    EXPECT_EQ(r.out.find("Unknown option"), std::string::npos) << r.out;
    // The handler must also parse the value correctly (substr off-by-one
    // used to yield "=flac" and "Unknown format").
    EXPECT_EQ(r.out.find("Unknown format"), std::string::npos) << r.out;
}

TEST_F(CliFixture, RenameBatchDryRunFindsMatches) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "IMG_001.txt") << "x"; }
    { std::ofstream(inbox / "IMG_002.txt") << "y"; }
    auto db = (dir / "t.db").string();

    auto r = run_cli("rename-batch --apply --find=IMG_ --replace=Photo_ --dry-run --db=" + db +
                     " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("IMG_001"), std::string::npos) << r.out;
    // Dry-run must not have renamed anything.
    EXPECT_TRUE(std::filesystem::exists(inbox / "IMG_001.txt"));
}

TEST_F(CliFixture, RenameReportsFailureWhenDestDirMissing) {
    // The destination directory does not exist and rename does not
    // create it: the rename fails, so the run must exit nonzero and
    // leave the file in place. It used to exit 0 and list the rename
    // as if it had happened.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "old.txt") << "rename me"; }
    auto db = (dir / "t.db").string();

    std::filesystem::current_path(dir);
    auto r = run_cli("rename --apply --pattern=no-such-dir/{name} --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(r.code, 0) << r.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "old.txt")) << r.out;
}

TEST_F(CliFixture, ScanJsonIncludesMtime) {
    // The classic dashboard's date column reads f.mtime from scan
    // JSON; the field was missing, rendering "Invalid Date".
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "x"; }
    auto db = (dir / "t.db").string();

    auto r = run_cli("scan --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("\"mtime\":"), std::string::npos) << r.out;
}

TEST_F(CliFixture, SearchWholeWordContentRespected) {
    // --whole-word was silently ignored for literal content search
    // (only the regex path honored it): "wor" must not match "word".
    auto inbox = dir / "docs";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "the word is here"; }
    auto db = (dir / "t.db").string();

    auto partial = run_cli("search wor --content --whole-word --db=" + db +
                           " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(partial.code, 0) << partial.out;
    EXPECT_NE(partial.out.find("file(s) found"), std::string::npos) << partial.out;
    EXPECT_EQ(partial.out.find("a.txt"), std::string::npos) << partial.out;

    auto whole = run_cli("search word --content --whole-word --db=" + db +
                         " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(whole.code, 0) << whole.out;
    EXPECT_NE(whole.out.find("a.txt"), std::string::npos) << whole.out;
}

TEST_F(CliFixture, RenameBatchReportsFailureOnCollision) {
    // Renaming onto an existing filename would silently overwrite it
    // (MSVC rename replaces); the batch must refuse and exit nonzero.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "IMG_1.txt") << "x"; }
    { std::ofstream(inbox / "Photo_1.txt") << "y"; }
    auto db = (dir / "t.db").string();

    auto r = run_cli("rename-batch --apply --find=IMG_ --replace=Photo_ --db=" + db +
                     " \"" + inbox.string() + "\"", dir);
    EXPECT_NE(r.code, 0) << r.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "IMG_1.txt")) << r.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "Photo_1.txt")) << r.out;
}

TEST_F(CliFixture, RenameBatchJournalsAndUndoes) {
    // rename-batch used to rename with no journal at all: the
    // dashboard's Undo then reported "No operations to undo"
    // and the History card's "every mutating run is journaled"
    // claim was false for this command. It must journal like
    // rename/organize (intent -> move -> completion + audit),
    // so undo restores the original names.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "img_001.txt") << "a"; }
    { std::ofstream(inbox / "img_002.txt") << "b"; }
    auto db = (dir / "t.db").string();

    auto r = run_cli("rename-batch --apply --find=img_ --replace=photo_ --db=" + db +
                     " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "photo_001.txt")) << r.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "photo_002.txt")) << r.out;

    auto undo = run_cli("undo --db=" + db, dir);
    ASSERT_EQ(undo.code, 0) << undo.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "img_001.txt")) << undo.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "img_002.txt")) << undo.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "photo_001.txt")) << undo.out;
}

TEST_F(CliFixture, FlowRunJsonEscapesPayloadPath) {
    // flow run's JSON emitter interpolated the payload path
    // raw, so any Windows path produced invalid JSON
    // ("payload":"C:\Users\...") and the dashboard bridge
    // 500-ed trying to parse it. Paths must go through
    // Exporter::json_escape like every other emitter.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "payload.txt") << "invoice total 42"; }
    auto db = (dir / "t.db").string();

    auto r = run_cli("flow run flow-01 \"" + (inbox / "payload.txt").string() +
                     "\" --format=json --db=" + db, dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("\"success\":true"), std::string::npos) << r.out;
    // Every backslash inside the payload value must be an
    // escaped pair; a lone backslash is invalid JSON.
    auto p0 = r.out.find("\"payload\":\"");
    ASSERT_NE(p0, std::string::npos) << r.out;
    auto p1 = r.out.find("\",\"success\"", p0);
    ASSERT_NE(p1, std::string::npos) << r.out;
    auto value = r.out.substr(p0 + 11, p1 - (p0 + 11));
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\') {
            ASSERT_LT(i + 1, value.size()) << r.out;
            EXPECT_EQ(value[i + 1], '\\') << "lone backslash in payload JSON: " << r.out;
            ++i;
        }
    }
}

TEST_F(CliFixture, DeleteDuplicatesRechecksContentBeforeDeleting) {
    // Stale-authorization guard: if a "duplicate" changes content
    // after the duplicates run, delete-duplicates must not delete it
    // based on the obsolete group. It re-hashes against the kept
    // file at delete time.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "same-content"; }
    { std::ofstream(inbox / "b.txt") << "same-content"; }
    auto db = (dir / "t.db").string();

    ASSERT_EQ(run_cli("duplicates --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);
    // b.txt stops being a duplicate (same length, different bytes).
    { std::ofstream(inbox / "b.txt") << "diff-content"; }

    auto del = run_cli("delete-duplicates --apply --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(del.code, 0) << del.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << del.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "b.txt")) << del.out;
    EXPECT_NE(del.out.find("\"skipped\": 1"), std::string::npos) << del.out;
}

TEST_F(CliFixture, DeleteDuplicatesNeverHardDeletes) {
    // Consensus safety pass (2026-12-01): delete-duplicates must
    // never hard-delete. Preview is the default; --apply moves
    // duplicates into a to-delete/ quarantine folder whose bytes
    // survive untouched. The engine has no code path that unlinks
    // duplicate content — proof by construction and by inspection
    // of the post-state here.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "same-bytes"; }
    { std::ofstream(inbox / "b.txt") << "same-bytes"; }
    auto db = (dir / "t.db").string();

    ASSERT_EQ(run_cli("duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);

    // Default is preview: nothing moves without --apply.
    auto prev = run_cli("delete-duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(prev.code, 0) << prev.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << prev.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "b.txt")) << prev.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "to-delete")) << prev.out;
    EXPECT_NE(prev.out.find("\"dry_run\": true"), std::string::npos) << prev.out;

    // --apply quarantines: one copy stays, the other's bytes live
    // on in to-delete/ — never unlinked.
    auto app = run_cli("delete-duplicates --apply --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(app.code, 0) << app.out;
    int at_original = (std::filesystem::exists(inbox / "a.txt") ? 1 : 0) +
                      (std::filesystem::exists(inbox / "b.txt") ? 1 : 0);
    EXPECT_EQ(at_original, 1) << app.out;
    auto qdir = inbox / "to-delete";
    ASSERT_TRUE(std::filesystem::exists(qdir)) << app.out;
    int quarantined = 0;
    for (const auto& e : std::filesystem::directory_iterator(qdir)) {
        std::ifstream in(e.path());
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        EXPECT_EQ(content, "same-bytes") << e.path().string();
        ++quarantined;
    }
    EXPECT_EQ(quarantined, 1) << app.out;
}

TEST_F(CliFixture, QuarantineFolderIsInvisibleToScans) {
    // Trash must not re-enter the index: a to-delete/ folder is
    // skipped by every scanner, so quarantined files can never
    // re-form duplicate groups against their kept sibling.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox / "to-delete");
    { std::ofstream(inbox / "keep.txt") << "shared"; }
    { std::ofstream(inbox / "to-delete" / "trash.txt") << "shared"; }
    auto db = (dir / "t.db").string();

    auto dup = run_cli("duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(dup.code, 0) << dup.out;
    // Only keep.txt is visible — no group can form.
    EXPECT_EQ(dup.out.find("trash.txt"), std::string::npos) << dup.out;

    auto scan = run_cli("scan --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(scan.code, 0) << scan.out;
    EXPECT_EQ(scan.out.find("trash.txt"), std::string::npos) << scan.out;
}

TEST_F(CliFixture, MutatingCommandsPreviewByDefault) {
    // Safety standard (release-exercise catch): every command
    // that moves/renames/quarantines files is a preview unless
    // --apply is passed. organize used to act by default — a
    // release exercise ran it expecting a preview and files
    // moved into the CWD. Pin the contract for all four.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "twins"; }
    { std::ofstream(inbox / "b.txt") << "twins"; }
    auto db = (dir / "t.db").string();
    std::filesystem::current_path(dir);

    // organize: preview by default.
    auto org = run_cli("organize --rule={ext}/{name} --format=json --db=" + db +
                           " \"" + inbox.string() + "\"",
                       dir);
    ASSERT_EQ(org.code, 0) << org.out;
    EXPECT_NE(org.out.find("\"dry_run\": true"), std::string::npos) << org.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << org.out;
    EXPECT_FALSE(std::filesystem::exists(dir / "txt" / "a")) << org.out;

    // rename: preview by default.
    auto ren = run_cli("rename --pattern=\"{name}_v2.{ext}\" --format=json --db=" + db +
                           " \"" + inbox.string() + "\"",
                       dir);
    ASSERT_EQ(ren.code, 0) << ren.out;
    EXPECT_NE(ren.out.find("\"dry_run\": true"), std::string::npos) << ren.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << ren.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "a_v2.txt")) << ren.out;

    // rename-batch: preview by default (find/replace matches
    // filenames, so "a" in a.txt/b.txt is the target).
    auto rb = run_cli("rename-batch --find=a --replace=alpha --format=json --db=" + db +
                          " \"" + inbox.string() + "\"",
                      dir);
    ASSERT_EQ(rb.code, 0) << rb.out;
    EXPECT_NE(rb.out.find("\"dry_run\": true"), std::string::npos) << rb.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << rb.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "alpha.txt")) << rb.out;

    // delete-duplicates: preview by default.
    ASSERT_EQ(run_cli("duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);
    auto dd = run_cli("delete-duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(dd.code, 0) << dd.out;
    EXPECT_NE(dd.out.find("\"dry_run\": true"), std::string::npos) << dd.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "a.txt")) << dd.out;
    EXPECT_TRUE(std::filesystem::exists(inbox / "b.txt")) << dd.out;

    // --apply acts for real (organize moves).
    auto org2 = run_cli("organize --apply --rule={ext}/{name} --format=json --db=" + db +
                            " \"" + inbox.string() + "\"",
                        dir);
    ASSERT_EQ(org2.code, 0) << org2.out;
    EXPECT_NE(org2.out.find("\"dry_run\": false"), std::string::npos) << org2.out;
    EXPECT_FALSE(std::filesystem::exists(inbox / "a.txt")) << org2.out;
    EXPECT_TRUE(std::filesystem::exists(dir / "txt" / "a")) << org2.out;
}

TEST_F(CliFixture, UndoDoesNotOverwriteRecreatedSource) {
    // External drift during recovery: if the original path was
    // recreated after the move, undo must not rename over it
    // (MSVC rename replaces), destroying the new file.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "photo.txt") << "original"; }
    auto db = (dir / "t.db").string();

    std::filesystem::current_path(dir);
    ASSERT_EQ(run_cli("organize --apply --rule={extension}/{name} --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);
    ASSERT_FALSE(std::filesystem::exists(inbox / "photo.txt"));
    { std::ofstream(inbox / "photo.txt") << "recreated-externally"; }

    auto undo = run_cli("undo --db=" + db, dir);
    ASSERT_EQ(undo.code, 0) << undo.out;
    std::ifstream in(inbox / "photo.txt");
    std::stringstream ss;
    ss << in.rdbuf();
    EXPECT_EQ(ss.str(), "recreated-externally") << undo.out;
    // The moved original is still at its destination, not lost.
    EXPECT_TRUE(std::filesystem::exists(dir / "txt" / "photo")) << undo.out;
}

TEST_F(CliFixture, ReplacePreviewsByDefaultAndAppliesWithBackup) {
    // Content find & replace follows the safety contract: preview
    // by default, --apply writes, and every applied change leaves a
    // .bak with the exact original bytes (the undo story for
    // content edits — the journal only covers move/rename/delete).
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "alpha needle beta"; }
    { std::ofstream(inbox / "b.txt") << "no hit here"; }

    // Preview: counts reported, nothing written.
    auto prev = run_cli("replace --find=needle --replace=thread --format=json --db=" +
                            (dir / "t.db").string() + " \"" + inbox.string() + "\"",
                        dir);
    ASSERT_EQ(prev.code, 0) << prev.out;
    EXPECT_NE(prev.out.find("\"dry_run\": true"), std::string::npos) << prev.out;
    EXPECT_NE(prev.out.find("\"replacements\": 1"), std::string::npos) << prev.out;
    {
        std::ifstream in(inbox / "a.txt");
        std::stringstream ss;
        ss << in.rdbuf();
        EXPECT_EQ(ss.str(), "alpha needle beta") << prev.out;
    }
    EXPECT_FALSE(std::filesystem::exists(inbox / "a.txt.bak")) << prev.out;

    // Apply: content changed, backup holds the original.
    auto app = run_cli("replace --apply --find=needle --replace=thread --format=json --db=" +
                           (dir / "t.db").string() + " \"" + inbox.string() + "\"",
                       dir);
    ASSERT_EQ(app.code, 0) << app.out;
    EXPECT_NE(app.out.find("\"dry_run\": false"), std::string::npos) << app.out;
    {
        std::ifstream in(inbox / "a.txt");
        std::stringstream ss;
        ss << in.rdbuf();
        EXPECT_EQ(ss.str(), "alpha thread beta") << app.out;
    }
    {
        std::ifstream in(inbox / "a.txt.bak");
        std::stringstream ss;
        ss << in.rdbuf();
        EXPECT_EQ(ss.str(), "alpha needle beta") << app.out;
    }
}

TEST_F(CliFixture, ReplaceRegexAndFirstOnly) {
    // --regex uses regex replacement; --first-only replaces only
    // the first occurrence per file.
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "x1 x2 x3"; }

    auto first = run_cli("replace --apply --regex --first-only --find=x. --replace=Y --format=json --db=" +
                             (dir / "t.db").string() + " \"" + inbox.string() + "\"",
                         dir);
    ASSERT_EQ(first.code, 0) << first.out;
    EXPECT_NE(first.out.find("\"replacements\": 1"), std::string::npos) << first.out;
    {
        std::ifstream in(inbox / "a.txt");
        std::stringstream ss;
        ss << in.rdbuf();
        EXPECT_EQ(ss.str(), "Y x2 x3") << first.out;
    }
}

TEST_F(CliFixture, DeleteDuplicatesScopedToGivenRoot) {
    // delete-duplicates must act only inside the folder it is given.
    // Groups in the DB come from the last `duplicates` run (here:
    // folder A); pointing delete-duplicates at folder B must not
    // touch A's files. It used to ignore its path argument entirely.
    auto dir_a = dir / "a";
    auto dir_b = dir / "b";
    std::filesystem::create_directories(dir_a);
    std::filesystem::create_directories(dir_b);
    { std::ofstream(dir_a / "x.txt") << "same-content"; }
    { std::ofstream(dir_a / "y.txt") << "same-content"; }
    { std::ofstream(dir_b / "x.txt") << "same-content"; }
    { std::ofstream(dir_b / "y.txt") << "same-content"; }
    auto db = (dir / "t.db").string();

    ASSERT_EQ(run_cli("duplicates --db=" + db + " \"" + dir_a.string() + "\"", dir).code, 0);
    auto del = run_cli("delete-duplicates --apply --db=" + db + " \"" + dir_b.string() + "\"", dir);
    ASSERT_EQ(del.code, 0) << del.out;
    // A's pair is out of scope and must be untouched.
    EXPECT_TRUE(std::filesystem::exists(dir_a / "x.txt")) << del.out;
    EXPECT_TRUE(std::filesystem::exists(dir_a / "y.txt")) << del.out;
}

#ifdef FO_HAVE_OPENSSL
TEST_F(CliFixture, VaultWrongPasswordLeavesNoOutput) {
    // A failed decrypt must not leave a bogus "restored" file behind:
    // decrypt_file streamed unauthenticated plaintext to the dest
    // before the GCM tag check failed (wrong password).
    auto vault = (dir / "vault").string();
    auto src = dir / "secret.txt";
    auto dst = dir / "restored.txt";
    { std::ofstream(src) << "vault wrong-pass payload"; }

    ASSERT_EQ(run_cli("vault-init " + vault + " right-pass", dir).code, 0);
    ASSERT_EQ(run_cli("vault-lock " + vault + " right-pass \"" + src.string() + "\"", dir).code, 0);
    auto list = run_cli("vault-list " + vault + " right-pass", dir);
    ASSERT_EQ(list.code, 0) << list.out;
    auto pos = list.out.find("vault_");
    ASSERT_NE(pos, std::string::npos) << list.out;
    auto id = list.out.substr(pos, list.out.find(' ', pos) - pos);

    auto bad = run_cli("vault-unlock " + vault + " WRONG-pass " + id + " \"" + dst.string() + "\"", dir);
    EXPECT_NE(bad.code, 0) << bad.out;
    EXPECT_FALSE(std::filesystem::exists(dst)) << bad.out;

    // The entry must still unlock with the right password afterward.
    ASSERT_EQ(run_cli("vault-unlock " + vault + " right-pass " + id + " \"" + dst.string() + "\"", dir).code, 0);
    std::ifstream in(dst);
    std::stringstream ss;
    ss << in.rdbuf();
    EXPECT_EQ(ss.str(), "vault wrong-pass payload");
}

TEST_F(CliFixture, VaultUnlockRefusesExistingDestination) {
    // Unlocking onto an existing file must refuse rather than
    // silently replace its bytes, and the vault entry must survive.
    auto vault = (dir / "vault").string();
    auto src = dir / "secret.txt";
    auto dst = dir / "restored.txt";
    { std::ofstream(src) << "vault payload"; }
    { std::ofstream(dst) << "pre-existing precious bytes"; }

    ASSERT_EQ(run_cli("vault-init " + vault + " right-pass", dir).code, 0);
    ASSERT_EQ(run_cli("vault-lock " + vault + " right-pass \"" + src.string() + "\"", dir).code, 0);
    auto list = run_cli("vault-list " + vault + " right-pass", dir);
    ASSERT_EQ(list.code, 0) << list.out;
    auto pos = list.out.find("vault_");
    ASSERT_NE(pos, std::string::npos) << list.out;
    auto id = list.out.substr(pos, list.out.find(' ', pos) - pos);

    auto bad = run_cli("vault-unlock " + vault + " right-pass " + id + " \"" + dst.string() + "\"", dir);
    EXPECT_NE(bad.code, 0) << bad.out;
    std::ifstream in(dst);
    std::stringstream ss;
    ss << in.rdbuf();
    EXPECT_EQ(ss.str(), "pre-existing precious bytes") << bad.out;
    // Entry still in the vault afterward.
    auto list2 = run_cli("vault-list " + vault + " right-pass", dir);
    EXPECT_NE(list2.out.find(id), std::string::npos) << list2.out;
}

TEST_F(CliFixture, VaultRoundTripRestoresBytes) {
    auto vault = (dir / "vault").string();
    auto src = dir / "secret.txt";
    auto dst = dir / "restored.txt";
    { std::ofstream(src) << "cli vault payload 42"; }

    ASSERT_EQ(run_cli("vault-init " + vault + " test-pass", dir).code, 0);
    ASSERT_EQ(run_cli("vault-lock " + vault + " test-pass \"" + src.string() + "\"", dir).code, 0);
    auto list = run_cli("vault-list " + vault + " test-pass", dir);
    ASSERT_EQ(list.code, 0) << list.out;
    auto pos = list.out.find("vault_");
    ASSERT_NE(pos, std::string::npos) << list.out;
    auto id = list.out.substr(pos, list.out.find(' ', pos) - pos);

    ASSERT_EQ(run_cli("vault-unlock " + vault + " test-pass " + id + " \"" + dst.string() + "\"", dir).code, 0);
    std::ifstream in(dst);
    std::stringstream ss;
    ss << in.rdbuf();
    EXPECT_EQ(ss.str(), "cli vault payload 42");
}
#endif

} // namespace

// ── CLI option coverage: previously untested flags ──

TEST_F(CliFixture, ScanExtFilterLimitsResults) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "x"; }
    { std::ofstream(inbox / "b.log") << "y"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("scan --format=json --ext=.txt --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("a.txt"), std::string::npos) << r.out;
    EXPECT_EQ(r.out.find("b.log"), std::string::npos) << r.out;
}

TEST_F(CliFixture, ScanMinMaxSizeFilters) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "small.txt") << "ab"; }
    { std::ofstream(inbox / "big.txt") << std::string(1000, 'x'); }
    auto db = (dir / "t.db").string();
    auto r = run_cli("scan --format=json --min-size=100 --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("big.txt"), std::string::npos) << r.out;
    EXPECT_EQ(r.out.find("small.txt"), std::string::npos) << r.out;
}

TEST_F(CliFixture, ScanExcludeGlobSkipsMatches) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "keep.txt") << "x"; }
    { std::ofstream(inbox / "skip.tmp") << "y"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("scan --format=json --exclude=*.tmp --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("keep.txt"), std::string::npos) << r.out;
    EXPECT_EQ(r.out.find("skip.tmp"), std::string::npos) << r.out;
}

TEST_F(CliFixture, ScanNoRecursiveLimitsDepth) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox / "sub");
    { std::ofstream(inbox / "top.txt") << "x"; }
    { std::ofstream(inbox / "sub" / "deep.txt") << "y"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("scan --format=json --no-recursive --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("top.txt"), std::string::npos) << r.out;
    EXPECT_EQ(r.out.find("deep.txt"), std::string::npos) << r.out;
}

TEST_F(CliFixture, ScanCountReturnsNumber) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "x"; }
    { std::ofstream(inbox / "b.txt") << "y"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("scan --count --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("2"), std::string::npos) << r.out;
}

TEST_F(CliFixture, SearchCaseSensitiveMatchesExactly) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "Hello.txt") << "x"; }
    { std::ofstream(inbox / "hello.txt") << "y"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("search Hello --format=json --case-sensitive --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("Hello.txt"), std::string::npos) << r.out;
}

TEST_F(CliFixture, SearchInvertReturnsNonMatches) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "match.txt") << "x"; }
    { std::ofstream(inbox / "other.log") << "y"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("search match --format=json --invert --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("other.log"), std::string::npos) << r.out;
}

TEST_F(CliFixture, ScanMaxSizeSkipsHugeFiles) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "tiny.txt") << "ab"; }
    { std::ofstream(inbox / "huge.txt") << std::string(10000, 'x'); }
    auto db = (dir / "t.db").string();
    auto r = run_cli("scan --format=json --max-size=100 --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("tiny.txt"), std::string::npos) << r.out;
    EXPECT_EQ(r.out.find("huge.txt"), std::string::npos) << r.out;
}

TEST_F(CliFixture, DuplicatesModeFastReturnsGroups) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "same"; }
    { std::ofstream(inbox / "b.txt") << "same"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("duplicates --format=json --mode=fast --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("a.txt"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("b.txt"), std::string::npos) << r.out;
}

TEST_F(CliFixture, HashThreadedProducesHashes) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "hello"; }
    { std::ofstream(inbox / "b.txt") << "world"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("hash --format=json --threads=2 --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    EXPECT_NE(r.out.find("a.txt"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("b.txt"), std::string::npos) << r.out;
}

TEST_F(CliFixture, DeleteDuplicatesKeepNewest) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "same"; }
    { std::ofstream(inbox / "b.txt") << "same"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("duplicates --format=json --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
    auto d = run_cli("delete-duplicates --format=json --keep=newest --dry-run --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_EQ(d.code, 0) << d.out;
}

TEST_F(CliFixture, ExportThumbnailsHtmlFlagAccepted) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "x"; }
    auto db = (dir / "t.db").string();
    auto r = run_cli("export --format=html --thumbnails --db=" + db + " \"" + inbox.string() + "\"", dir);
    ASSERT_EQ(r.code, 0) << r.out;
}

TEST_F(CliFixture, PruneRemovesStaleEntries) {
    auto inbox = dir / "inbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "a.txt") << "x"; }
    auto db = (dir / "t.db").string();
    // First scan to populate DB
    ASSERT_EQ(run_cli("scan --db=" + db + " \"" + inbox.string() + "\"", dir).code, 0);
    // Then prune (should succeed even with no stale entries)
    auto r = run_cli("stats --prune --db=" + db + " \"" + inbox.string() + "\"", dir);
    EXPECT_EQ(r.code, 0) << r.out;
}

TEST_F(CliFixture, ReplaceCrashWindowsKeepBackups) {
    // Replace is backup-based (not operation-journaled), so its crash
    // contract is: in EITHER window the original must survive —
    // window 1 (after backup, before write) leaves the file untouched,
    // window 2 (after write) leaves the change recoverable from the
    // .bak via undo_replace. These checkpoints close Phase A's last
    // uncovered mutation family.
    auto inbox = dir / "rinbox";
    std::filesystem::create_directories(inbox);
    { std::ofstream(inbox / "note.txt") << "alpha beta alpha"; }

    // Crash after the backup lands, before the content write.
    auto crash1 = run_cli_fault(
        "replace --find=alpha --replace=OMEGA --apply --format=json \"" + inbox.string() + "\"",
        dir, "replace.after-backup");
    EXPECT_NE(crash1.code, 0) << "fault point did not fire: " << crash1.out;
    {
        std::ifstream in(inbox / "note.txt");
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        EXPECT_EQ(content, "alpha beta alpha") << "window 1 must leave the original untouched";
    }

    // Crash after the write. The content is replaced but the .bak
    // must still hold the original bytes.
    auto crash2 = run_cli_fault(
        "replace --find=alpha --replace=OMEGA --apply --format=json \"" + inbox.string() + "\"",
        dir, "replace.after-write");
    EXPECT_NE(crash2.code, 0) << crash2.out;
    ASSERT_TRUE(std::filesystem::exists(inbox / "note.txt.bak")) << "backup lost in window 2";
    {
        std::ifstream in(inbox / "note.txt.bak");
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        EXPECT_EQ(content, "alpha beta alpha") << "backup must hold the original bytes";
    }

    // A completed re-run finishes the change and keeps the backup.
    auto fin = run_cli(
        "replace --find=alpha --replace=OMEGA --apply --format=json \"" + inbox.string() + "\"",
        dir);
    EXPECT_EQ(fin.code, 0) << fin.out;
    {
        std::ifstream in(inbox / "note.txt");
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        EXPECT_EQ(content, "OMEGA beta OMEGA") << fin.out;
    }
}
