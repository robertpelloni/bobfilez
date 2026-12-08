#include "fo/core/engine.hpp"
#include "fo/core/registry.hpp"
#include "fo/core/provider_registration.hpp"
#include "fo/core/ocr_interface.hpp"
#include "fo/core/perceptual_hash_interface.hpp"
#include "fo/core/video_hash_interface.hpp"
#include "fo/core/audio_fingerprint_interface.hpp"
#include "fo/core/classification_interface.hpp"
#include "fo/core/rule_engine.hpp"
#include "fo/core/export.hpp"
#include "fo/core/search_interface.hpp"
#include "fo/core/lint_interface.hpp"
#include "fo/core/version.hpp"
#include "fo/core/operation_repository.hpp"
#include "fo/core/fault_injection.hpp"
#include "fo/core/fs_walk.hpp"
#include "fo/core/omniflow_engine_interface.hpp"
#include "fo/core/omniclerk_interface.hpp"
#include "fo/core/omni_oracle_interface.hpp"
#include "fo/core/vault_manager.hpp"
#include "fo/core/audit_logger_interface.hpp"
#include <iostream>
#include <string>
#include <vector>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <ctime>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <unordered_map>
#include <thread>
#include <regex>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <locale>
#endif

// Strict integer parse for CLI option values: nullopt on any
// trailing garbage or non-numeric input. Raw std::stoi here used
// to abort the process (uncaught invalid_argument) on values
// like --threshold=abc.
static std::optional<int> parse_int_strict(const std::string& s) {
    try {
        size_t pos = 0;
        int v = std::stoi(s, &pos);
        if (pos != s.size()) return std::nullopt;
        return v;
    } catch (...) {
        return std::nullopt;
    }
}

// Parse size string with optional K/M/G suffix (e.g., "1M" -> 1048576)
// Throws std::invalid_argument on malformed input (callers turn
// that into a usage error).
static std::uintmax_t parse_size_string(const std::string& s) {
    if (s.empty()) throw std::invalid_argument("empty size");
    char suffix = s.back();
    std::uintmax_t multiplier = 1;
    std::string num_part = s;
    if (suffix == 'K' || suffix == 'k') { multiplier = 1024ULL; num_part.pop_back(); }
    else if (suffix == 'M' || suffix == 'm') { multiplier = 1024ULL * 1024; num_part.pop_back(); }
    else if (suffix == 'G' || suffix == 'g') { multiplier = 1024ULL * 1024 * 1024; num_part.pop_back(); }
    size_t pos = 0;
    auto v = std::stoull(num_part, &pos);
    if (pos != num_part.size()) throw std::invalid_argument("bad size: " + s);
    return static_cast<std::uintmax_t>(v) * multiplier;
}

// ── Watcher status heartbeat ─────────────────────────────────────────────
// `watch` is a blocking poll loop, so other processes cannot ask it for
// status. Instead the watcher publishes a heartbeat JSON file in the temp
// dir; `watch-status` (and the dashboard bridge) read it non-blockingly.
// A heartbeat older than kWatchStaleSec means the watcher is gone.
static constexpr long long kWatchStaleSec = 15;
static std::filesystem::path watch_status_path() {
    return std::filesystem::temp_directory_path() / "bobfilez_watch_status.json";
}
static long long unix_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
static void write_watch_status(long long started, const std::vector<std::string>& paths,
                               long long events, const std::string& last_event) {
    // Write to a sibling temp, then rename over: a watcher
    // killed mid-write must not leave a truncated heartbeat
    // for watch-status to choke on.
    auto target = watch_status_path();
    auto tmp = target;
    tmp += ".tmp";
    std::ofstream out(tmp, std::ios::trunc);
    if (!out) return;
    auto esc = [](std::string s) { // JSON-safe: forward slashes, no quotes
        std::replace(s.begin(), s.end(), '\\', '/');
        s.erase(std::remove(s.begin(), s.end(), '"'), s.end());
        return s;
    };
    // Numbers via std::to_string, never streamed: this
    // ofstream is created after main imbued the UTF-8 process
    // locale, whose numpunct groups thousands - streamed
    // epochs came out as 1,796,048,818 (invalid JSON), and
    // watch-status's stoll stopped at the first comma and
    // reported live watchers as stale.
    out << "{\"schema_version\":2,\"watching\":true,\"started\":" << std::to_string(started)
        << ",\"heartbeat\":" << std::to_string(unix_now()) << ",\"events\":" << std::to_string(events)
        << ",\"last_event\":\"" << esc(last_event) << "\",\"paths\":[";
    for (size_t i = 0; i < paths.size(); ++i) {
        if (i) out << ",";
        out << "\"" << esc(paths[i]) << "\"";
    }
    out << "]}";
    out.close();
    std::error_code ec;
    // rename replaces on Windows via std::filesystem; the
    // heartbeat is advisory, so a failed swap just leaves the
    // previous heartbeat in place.
    std::filesystem::rename(tmp, target, ec);
}

// Durable residue record for moved-but-unjournaled files (journal
// write failed AND rollback failed). Appended next to the database
// so the residue survives the session and can be reconciled by
// hand; stderr alone evaporates (Muse review).
// Win32 reserved destination names: renaming a file onto CON,
// NUL, AUX, COM1... "succeeds" into a device and the bytes are
// gone. Names ending in a dot or space are silently stripped by
// Win32, landing somewhere other than the journal says. Refuse
// such destinations per-file before anything moves. EVERY
// segment is checked, not just the filename: a generated
// directory segment like "sub." or "CON" fails the same way.
static bool destination_name_is_unsafe(const std::filesystem::path& dest) {
#ifdef _WIN32
    static const char* reserved[] = {"CON", "PRN", "AUX", "NUL",
        "COM0", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
        "LPT0", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
#endif
    bool any_segment = false;
    for (const auto& seg_path : dest) {
        std::string seg = seg_path.string();
        if (seg.empty() || seg == "/" || seg == "\\") continue;
        any_segment = true;
        if (seg.back() == '.' || seg.back() == ' ') {
            // A trailing dot/space is only meaningful on a
            // generated segment; the drive/root and "." are
            // structural. Any real segment qualifies.
            if (seg != "." && seg != "..") return true;
        }
#ifdef _WIN32
        std::string stem = seg.substr(0, seg.find('.'));
        for (auto& c : stem) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        for (const char* r : reserved) if (stem == r) return true;
#endif
    }
    return !any_segment;
}

// record_journal_residue was removed in v6.5.111: its last callers (move/rename completion rollbacks) were replaced by pending-intent reconciliation, which is strictly stronger - residue is now a journal state, not a side log.

// Raw-string twin of destination_name_is_unsafe, run on the
// rule output BEFORE it becomes a std::filesystem::path:
// path construction normalizes segments like "sub." away,
// which would hide exactly the names this guard exists for.
static bool destination_string_is_unsafe(const std::string& raw) {
    std::string cur;
    bool first_seg = true;
    auto check_seg = [&](const std::string& seg) {
        if (seg.empty() || seg == "." || seg == "..") return false;
        if (seg.back() == '.' || seg.back() == ' ') return true;
#ifdef _WIN32
        // Win32-illegal characters: a ':' outside the drive
        // prefix addresses an NTFS alternate data stream
        // ("name:stream" would hide the file from listings),
        // the rest fail unpredictably mid-batch. Refuse with
        // a clear name instead of a cryptic OS error.
        for (size_t i = 0; i < seg.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(seg[i]);
            if (c < 0x20) return true;
            if (c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*') return true;
            if (c == ':' && !(first_seg && i == 1 && seg.size() == 2)) return true;
        }
#endif
#ifdef _WIN32
        std::string stem = seg.substr(0, seg.find('.'));
        for (auto& c : stem) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        static const char* reserved[] = {"CON", "PRN", "AUX", "NUL",
            "COM0", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
            "LPT0", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
        for (const char* r : reserved) if (stem == r) return true;
#endif
        return false;
    };
    for (char c : raw) {
        if (c == '/' || c == '\\') {
            if (check_seg(cur)) return true;
            cur.clear();
            first_seg = false;
        } else {
            cur += c;
        }
    }
    return check_seg(cur);
}

// Simple glob matching (supports * and ? wildcards against filename only)
static bool glob_match(const std::string& pattern, const std::string& text) {
    size_t pi = 0, ti = 0;
    size_t star_p = std::string::npos, star_t = 0;
    while (ti < text.size()) {
        if (pi < pattern.size() && (pattern[pi] == text[ti] || pattern[pi] == '?')) {
            ++pi; ++ti;
        } else if (pi < pattern.size() && pattern[pi] == '*') {
            star_p = pi++; star_t = ti;
        } else if (star_p != std::string::npos) {
            pi = star_p + 1; ti = ++star_t;
        } else {
            return false;
        }
    }
    while (pi < pattern.size() && pattern[pi] == '*') ++pi;
    return pi == pattern.size();
}

static std::string format_human_size(std::uintmax_t bytes) {
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double val = static_cast<double>(bytes);
    int unit = 0;
    while (val >= 1024.0 && unit < 4) { val /= 1024.0; ++unit; }
    std::ostringstream oss;
    if (unit == 0) oss << bytes << " B";
    else oss << std::fixed << std::setprecision(2) << val << " " << units[unit];
    return oss.str();
}

void lint_command(const std::vector<std::string>& paths, bool json_output);

using namespace std::chrono;

static void print_usage() {
    std::cout << "filez v" << fo::core::FO_VERSION << "\n";
    std::cout << "Usage: fo_cli <command> [options] [paths...]\n"
              << "Commands:\n"
              << "  scan         Scan for files\n"
              << "  duplicates   Find duplicate files\n"
              << "  hash         Compute file hashes\n"
              << "  metadata     Extract file metadata\n"
              << "  ocr          Extract text from images\n"
              << "  similar      Find similar images\n"
              << "  vhash        Compute video perceptual hash\n"
              << "  afingerprint Compute audio fingerprint\n"
              << "  classify     Classify images using AI\n"
              << "  organize     Organize files into rule-based folders (preview by default; --apply to move)\n"
              << "  delete-duplicates Quarantine duplicate files into to-delete/ (preview by default)\n"
              << "  rename       Rename files based on pattern (preview by default; --apply to rename)\n"
              << "  stats        Show file statistics and distribution\n"
              << "  lint         Lint filesystem for empty files/broken links\n"
              << "  export       Export scan results to JSON/CSV/HTML\n"
              << "  undo         Undo the last operation (--restore puts quarantined files back, --dismiss acknowledges a deletion)\n"
              << "  history      Show operation history\n"
              << "  audit        Show forensic audit ledger [--limit=N] [--format=json]\n"
              << "  ignore       Manage ignore rules (add, remove, list)\n"
              << "  convert      Convert files between formats (via FFmpeg/ImageMagick/Pandoc)\n"
              << "  search       Search files by name, content, or AI (semantic search)\n"
              << "  replace      Replace text inside file contents (preview by default; --apply to write)\n"
              << "  rename-batch Batch rename files using rule chains (preview by default; --apply to rename)\n"
              << "  watch        Real-time directory watcher (Shadow Sorter)\n"
              << "  watch-status Show watcher status (non-blocking, reads heartbeat)\n"
              << "  flow         Manage OmniFlow automation workflows (list, run, save)\n"
              << "  clerk        Start OmniClerk autonomous secretary (auto-filing)\n"
              << "  oracle       Ask the filesystem AI a question\n"
              << "  scrub        Verify file integrity against stored baselines\n"
              << "  vault-init   Create/open vault: vault-init <vaultPath> <password>\n"
              << "  vault-lock   Encrypt file into vault: vault-lock <vaultPath> <password> <file>\n"
              << "  vault-unlock Decrypt from vault: vault-unlock <vaultPath> <password> <vaultId> <dest>\n"
              << "  vault-list   List vault contents: vault-list <vaultPath> <password>\n"
              << "  autodev      Start Autonomous Development loop (auto-build/test)\n"
              << "  sync         Start Autonomous Sync daemon (auto-versioning)\n"
              << "\nSearch Options:\n"
              << "  --content          Search inside file contents\n"
              << "  --regex            Use regex matching\n"
              << "  --wildcard         Use wildcard matching (* and ?)\n"
              << "  --case-sensitive   Case-sensitive matching\n"
              << "  --whole-word       Match whole words only\n"
              << "  --invert           Invert match (return non-matching files)\n"
              << "  --max-results=<N>  Limit number of results\n"
              << "\nOptions:\n"
              << "  --scanner=<name>    Select scanner (e.g., std, win32, s3, gdrive)\n"
              << "  --hasher=<name>     Select hasher (e.g., fast64, blake3)\n"
              << "  --s3-bucket=<bkt>   S3 bucket name for S3Scanner\n"
              << "  --gdrive-token=<tk> Google Drive Access Token for GDriveScanner\n"
              << "  --db=<path>         Database path (default: fo.db)\n"
              << "  --rule=<template>   Organization rule (e.g., '/Photos/{year}/{month}')\n"
              << "  --dest=<dir>        Root for relative organize destinations (default: current directory)\n"
              << "  --rules=<file.yaml> Load organization rules from YAML file\n"
              << "  --pattern=<tmpl>    Rename pattern (e.g., '{year}_{name}.{ext}')\n"
              << "  --keep=<strategy>   Keep strategy: oldest, newest, shortest, longest (default: oldest)\n"
              << "  --output=<path>     Output file path for export command\n"
              << "  --dry-run           Preview without changing files (the default for organize/rename/rename-batch/delete-duplicates)\n"
              << "  --apply             Act for real: move/rename/quarantine files (default is preview)\n"
              << "  --to-delete=<dir>   Quarantine folder for delete-duplicates (default: <root>/to-delete)\n"
              << "  --prune             Remove stale DB entries for files no longer on disk\n"
              << "  --count             Output only the count (files, groups, etc.)\n"
              << "  --ext=<.jpg,.png>   Comma-separated list of extensions\n"
              << "  --follow-symlinks   Follow symbolic links\n"
              << "  --format=<fmt>      Output format (json, csv, html)\n"
              << "  --threshold=<N>     Similarity threshold (default: 10)\n"
              << "  --phash=<algo>      Perceptual hash algorithm (dhash, phash, ahash)\n"
              << "  --min-size=<N>      Minimum file size filter (supports K/M/G suffix)\n"
              << "  --max-size=<N>      Maximum file size filter (supports K/M/G suffix)\n"
              << "  --exclude=<glob>    Exclude files matching glob pattern (repeatable)\n"
              << "  --mode=<mode>       Verification mode: fast, safe, paranoid (default: fast)\n"
              << "  --threads=<N>       Number of hashing threads (default: 1)\n"
              << "  --no-recursive      Only scan files directly in specified directories\n"
              << "  --time              Display elapsed wall-clock time after command\n"
              << "  --verbose           Show progress during long operations\n"
              << "  --use-ads-cache     Use Windows NTFS Alternate Data Streams for hash caching\n"
              << "  --thumbnails        Include thumbnails in HTML export (images only)\n"
              << "  --list-scanners     List available scanners\n"
              << "  --list-hashers      List available hashers\n"
              << "  --list-metadata     List available metadata providers\n"
              << "  --list-ocr          List available OCR providers\n"
              << "  --list-classifiers  List available classifiers\n"
              << "  --list-phash        List available perceptual hash algorithms\n"
              << "  --list-linters     List available filesystem linters\n"
              << "  --modules          List all registered modules/providers\n"
              << "  --download-models   Download default AI models\n";
}

#ifdef FO_HAVE_S3
namespace fo::core {
    void init_aws_api();
    void shutdown_aws_api();
}
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
    // Source arguments from the wide command line, converted to
    // UTF-8: the CRT's narrow argv is ANSI-code-page encoded, so
    // a path outside that code page (CJK, emoji) arrives as
    // "????" before any of our code runs — the shipped binary
    // then reports an existing directory as missing. The UTF-8
    // locale (set here and in Engine) makes every downstream
    // path conversion speak UTF-8 consistently.
    std::vector<std::string> utf8_args;
    std::vector<char*> utf8_argv;
    {
        int wargc = 0;
        if (auto* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc)) {
            for (int i = 0; i < wargc; ++i) {
                int len = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, nullptr, 0, nullptr, nullptr);
                std::string s(len > 1 ? static_cast<size_t>(len - 1) : 0, '\0');
                if (len > 1) WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, s.data(), len, nullptr, nullptr);
                utf8_args.push_back(std::move(s));
            }
            LocalFree(wargv);
            utf8_argv.reserve(utf8_args.size());
            for (auto& s : utf8_args) utf8_argv.push_back(s.data());
            argc = static_cast<int>(utf8_argv.size());
            argv = utf8_argv.data();
        }
        try { std::locale::global(std::locale(".UTF-8")); } catch (...) {}
    }
#endif
#ifdef FO_HAVE_S3
    struct AwsLifecycle {
        AwsLifecycle() { fo::core::init_aws_api(); }
        ~AwsLifecycle() { fo::core::shutdown_aws_api(); }
    } aws_lifecycle;
#endif

    fo::core::register_all_providers();

    if (argc < 2) {
        print_usage();
        return 1;
    }

    std::string command = argv[1];
    if (command == "-h" || command == "--help") {
        print_usage();
        return 0;
    }
    if (command == "--download-models") {
        std::cout << "Downloading models...\n";
        // Placeholder for actual download logic
        // In a real scenario, we would use libcurl or a system command
        // For now, just print instructions
        std::cout << "Please download the following files to your working directory:\n";
        std::cout << "1. ResNet50 ONNX model: https://github.com/onnx/models/raw/main/vision/classification/resnet/model/resnet50-v2-7.onnx (rename to model.onnx)\n";
        std::cout << "2. ImageNet Labels: https://raw.githubusercontent.com/onnx/models/main/vision/classification/synset.txt (rename to labels.txt)\n";
        return 0;
    }
    if (command == "-v" || command == "--version") {
        std::cout << "filez v" << fo::core::FO_VERSION << "\n";
        std::cout << "Build Date: " << __DATE__ << " " << __TIME__ << "\n";
        return 0;
    }
    if (command == "--modules") {
        std::cout << "Registered Modules:\n";
        
        auto& scanners = fo::core::Registry<fo::core::IFileScanner>::instance();
        std::cout << "  Scanners: ";
        for (const auto& n : scanners.names()) std::cout << n << " ";
        std::cout << "\n";

        auto& hashers = fo::core::Registry<fo::core::IHasher>::instance();
        std::cout << "  Hashers: ";
        for (const auto& n : hashers.names()) std::cout << n << " ";
        std::cout << "\n";

        auto& meta = fo::core::Registry<fo::core::IMetadataProvider>::instance();
        std::cout << "  Metadata: ";
        for (const auto& n : meta.names()) std::cout << n << " ";
        std::cout << "\n";

        auto& ocr = fo::core::Registry<fo::core::IOCRProvider>::instance();
        std::cout << "  OCR: ";
        for (const auto& n : ocr.names()) std::cout << n << " ";
        std::cout << "\n";

        auto& classifiers = fo::core::Registry<fo::core::IImageClassifier>::instance();
        std::cout << "  Classifiers: ";
        for (const auto& n : classifiers.names()) std::cout << n << " ";
        std::cout << "\n";

        auto& phash = fo::core::Registry<fo::core::IPerceptualHasher>::instance();
        std::cout << "  Perceptual Hash: ";
        for (const auto& n : phash.names()) std::cout << n << " ";
        std::cout << "\n";

        auto& linters = fo::core::Registry<fo::core::ILinter>::instance();
        std::cout << "  Linters: ";
        for (const auto& n : linters.names()) std::cout << n << " ";
        std::cout << "\n";

        return 0;
    }
    if (command == "--list-scanners") {
        auto& reg = fo::core::Registry<fo::core::IFileScanner>::instance();
        std::cout << "Available scanners:";
        for (auto& n : reg.names()) std::cout << " " << n;
        std::cout << "\n";
        return 0;
    }
    if (command == "--list-hashers") {
        auto& reg = fo::core::Registry<fo::core::IHasher>::instance();
        std::cout << "Available hashers:";
        for (auto& n : reg.names()) std::cout << " " << n;
        std::cout << "\n";
        return 0;
    }
    if (command == "--list-metadata") {
        auto& reg = fo::core::Registry<fo::core::IMetadataProvider>::instance();
        std::cout << "Available metadata providers:";
        for (auto& n : reg.names()) std::cout << " " << n;
        std::cout << "\n";
        return 0;
    }
    if (command == "--list-ocr") {
        auto& reg = fo::core::Registry<fo::core::IOCRProvider>::instance();
        std::cout << "Available OCR providers:";
        for (auto& n : reg.names()) std::cout << " " << n;
        std::cout << "\n";
        return 0;
    }
    if (command == "--list-classifiers") {
        auto& reg = fo::core::Registry<fo::core::IImageClassifier>::instance();
        std::cout << "Available classifiers:";
        for (auto& n : reg.names()) std::cout << " " << n;
        std::cout << "\n";
        return 0;
    }
    if (command == "--list-phash") {
        auto& reg = fo::core::Registry<fo::core::IPerceptualHasher>::instance();
        std::cout << "Available perceptual hash algorithms:";
        for (auto& n : reg.names()) std::cout << " " << n;
        std::cout << "\n";
        return 0;
    }
    if (command == "--list-vhash") {
        auto& reg = fo::core::Registry<fo::core::IVideoHasher>::instance();
        std::cout << "Available video hash algorithms:";
        for (auto& n : reg.names()) std::cout << " " << n;
        std::cout << "\n";
        return 0;
    }
    if (command == "--list-ahash") {
        auto& reg = fo::core::Registry<fo::core::IAudioFingerprinter>::instance();
        std::cout << "Available audio fingerprint algorithms:";
        for (auto& n : reg.names()) std::cout << " " << n;
        std::cout << "\n";
        return 0;
    }
    if (command == "--list-linters") {
        auto& reg = fo::core::Registry<fo::core::ILinter>::instance();
        std::cout << "Available linters:";
        for (auto& n : reg.names()) std::cout << " " << n;
        std::cout << "\n";
        return 0;
    }

    std::vector<std::filesystem::path> roots;
    std::vector<std::string> exts;
    bool follow_symlinks = false;
    std::string format;
    std::string lang = "eng";
    std::string rule_template;
    std::string rules_file;
    std::string dest_dir;
    std::string rename_pattern;
    std::string keep_strategy = "oldest";
    std::string output_path;
    std::string phash_algo = "dhash";
    std::string verification_mode = "fast";
    bool dry_run = false;
    bool apply = false;
    std::string to_delete_dir;
    bool prune = false;
    bool include_thumbnails = false;
    bool no_recursive = false;
    bool show_time = false;
    bool verbose = false;
    bool count_only = false;
    int threshold = 10;
    int num_threads = 1;
    int journal_hash_limit_mb = 64;
    std::uintmax_t min_size = 0;
    std::uintmax_t max_size = std::numeric_limits<std::uintmax_t>::max();
    std::vector<std::string> exclude_patterns;
    fo::core::EngineConfig cfg;

    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-h" || a == "--help") { print_usage(); return 0; }
        else if (a == "--list-scanners") {
            auto& reg = fo::core::Registry<fo::core::IFileScanner>::instance();
            std::cout << "Available scanners:";
            for (auto& n : reg.names()) std::cout << " " << n;
            std::cout << "\n";
            return 0;
        }
        else if (a == "--list-hashers") {
            auto& reg = fo::core::Registry<fo::core::IHasher>::instance();
            std::cout << "Available hashers:";
            for (auto& n : reg.names()) std::cout << " " << n;
            std::cout << "\n";
            return 0;
        }
        else if (a == "--list-metadata") {
            auto& reg = fo::core::Registry<fo::core::IMetadataProvider>::instance();
            std::cout << "Available metadata providers:";
            for (auto& n : reg.names()) std::cout << " " << n;
            std::cout << "\n";
            return 0;
        }
        else if (a == "--list-ocr") {
            auto& reg = fo::core::Registry<fo::core::IOCRProvider>::instance();
            std::cout << "Available OCR providers:";
            for (auto& n : reg.names()) std::cout << " " << n;
            std::cout << "\n";
            return 0;
        }
        else if (a == "--list-classifiers") {
            auto& reg = fo::core::Registry<fo::core::IImageClassifier>::instance();
            std::cout << "Available classifiers:";
            for (auto& n : reg.names()) std::cout << " " << n;
            std::cout << "\n";
            return 0;
        }
        else if (a == "--list-phash") {
            auto& reg = fo::core::Registry<fo::core::IPerceptualHasher>::instance();
            std::cout << "Available perceptual hash algorithms:";
            for (auto& n : reg.names()) std::cout << " " << n;
            std::cout << "\n";
            return 0;
        }
        else if (a == "--list-linters") {
            auto& reg = fo::core::Registry<fo::core::ILinter>::instance();
            std::cout << "Available linters:";
            for (auto& n : reg.names()) std::cout << " " << n;
            std::cout << "\n";
            return 0;
        }
        else if (a.rfind("--phash=", 0) == 0) phash_algo = a.substr(8);
        else if (a.rfind("--scanner=", 0) == 0) cfg.scanner = a.substr(10);
        else if (a.rfind("--hasher=", 0) == 0) cfg.hasher = a.substr(9);
        else if (a.rfind("--s3-bucket=", 0) == 0) cfg.s3_bucket = a.substr(12);
        else if (a.rfind("--gdrive-token=", 0) == 0) cfg.gdrive_token = a.substr(15);
        else if (a.rfind("--azure-connection=", 0) == 0) cfg.azure_connection_str = a.substr(19);
        else if (a.rfind("--azure-container=", 0) == 0) cfg.azure_container = a.substr(18);
        else if (a.rfind("--db=", 0) == 0) cfg.db_path = a.substr(5);
        else if (a.rfind("--rule=", 0) == 0) rule_template = a.substr(7);
        else if (a.rfind("--rules=", 0) == 0) rules_file = a.substr(8);
        else if (a.rfind("--dest=", 0) == 0) dest_dir = a.substr(7);
        else if (a.rfind("--pattern=", 0) == 0) rename_pattern = a.substr(10);
        else if (a.rfind("--keep=", 0) == 0) {
            keep_strategy = a.substr(7);
            if (keep_strategy != "oldest" && keep_strategy != "newest" &&
                keep_strategy != "shortest" && keep_strategy != "longest") {
                std::cerr << "Unknown keep strategy: " << keep_strategy
                          << " (use oldest, newest, shortest, or longest)\n";
                return 2;
            }
        }
        else if (a.rfind("--output=", 0) == 0) output_path = a.substr(9);
        else if (a == "--dry-run") dry_run = true;
        else if (a == "--apply") apply = true;
        else if (a.rfind("--to-delete=", 0) == 0) to_delete_dir = a.substr(12);
        else if (a == "--prune" || a == "--incremental") prune = true;
        else if (a == "--use-ads-cache") cfg.use_ads_cache = true;
        else if (a == "--thumbnails") include_thumbnails = true;
        else if (a.rfind("--lang=", 0) == 0) lang = a.substr(7);
        else if (a.rfind("--threshold=", 0) == 0) {
            auto v = parse_int_strict(a.substr(12));
            if (!v) { std::cerr << "Invalid --threshold value: " << a.substr(12) << " (expected a number)\n"; return 2; }
            threshold = *v;
        }
        else if (a.rfind("--ext=", 0) == 0) {
            auto list = a.substr(6);
            size_t pos = 0;
            while (pos < list.size()) {
                auto comma = list.find(',', pos);
                if (comma == std::string::npos) comma = list.size();
                exts.push_back(list.substr(pos, comma - pos));
                pos = comma + 1;
            }
        } else if (a.rfind("--format=", 0) == 0) {
            format = a.substr(9);
        } else if (a == "--follow-symlinks") {
            follow_symlinks = true;
        } else if (a.rfind("--min-size=", 0) == 0) {
            try { min_size = parse_size_string(a.substr(11)); }
            catch (...) { std::cerr << "Invalid --min-size value: " << a.substr(11) << "\n"; return 2; }
        } else if (a.rfind("--max-size=", 0) == 0) {
            try { max_size = parse_size_string(a.substr(11)); }
            catch (...) { std::cerr << "Invalid --max-size value: " << a.substr(11) << "\n"; return 2; }
        } else if (a.rfind("--exclude=", 0) == 0) {
            exclude_patterns.push_back(a.substr(10));
        } else if (a.rfind("--mode=", 0) == 0) {
            verification_mode = a.substr(7);
            if (verification_mode != "fast" && verification_mode != "safe" && verification_mode != "paranoid" && verification_mode != "media") {
                std::cerr << "Unknown mode: " << verification_mode << " (use fast, safe, paranoid, or media)\n";
                return 2;
            }
        } else if (a == "--no-recursive") {
            no_recursive = true;
        } else if (a == "--time") {
            show_time = true;
        } else if (a == "--verbose") {
            verbose = true;
        } else if (a == "--count") {
            count_only = true;
        } else if (a == "--content" || a == "--regex" || a == "--wildcard"
                   || a == "--case-sensitive" || a == "--whole-word" || a == "--invert") {
            // Parsed by the search command handler below; accept silently here.
        } else if (a == "--first-only") {
            // Parsed by the replace command handler below; accept silently here.
        } else if (a.rfind("--max-results=", 0) == 0) {
            // Parsed by the search command handler below; accept silently here.
        } else if (a.rfind("--find=", 0) == 0 || a.rfind("--replace=", 0) == 0 || a == "--regex") {
            // Parsed by the rename-batch command handler below; accept silently here.
        } else if (a.rfind("--to=", 0) == 0 || a.rfind("--quality=", 0) == 0) {
            // Parsed by the convert command handler below; accept silently here.
        } else if (a.rfind("--limit=", 0) == 0 || a == "--verify") {
            // Parsed by the audit command handler below; accept silently here.
        } else if (a == "--dismiss" || a == "--restore") {
            // Parsed by the undo command handler below; accept silently here.
        } else if (a == "-") {
            // Bare "-" is a positional value (e.g. the vault
            // password sentinel), not an option.
        } else if (a.rfind("--debounce=", 0) == 0 || a.rfind("--full-scan-every=", 0) == 0) {
            // Parsed by the watch command handler below; accept
            // silently here. (Missing from this list until
            // v6.5.101: watch --debounce always died here with
            // "Unknown option" before dispatch.)
        } else if (a.rfind("--threads=", 0) == 0) {
            auto v = parse_int_strict(a.substr(10));
            if (!v) { std::cerr << "Invalid --threads value: " << a.substr(10) << " (expected a number)\n"; return 2; }
            num_threads = *v;
            if (num_threads < 1) num_threads = 1;
        } else if (a.rfind("--hash-limit-mb=", 0) == 0) {
            try { journal_hash_limit_mb = std::stoi(a.substr(16)); } catch (...) {
                std::cerr << "Invalid --hash-limit-mb value: " << a.substr(16) << "\n";
                return 2;
            }
            if (journal_hash_limit_mb < 0) journal_hash_limit_mb = 0;
        } else if (!a.empty() && a[0] == '-') {
            std::cerr << "Unknown option: " << a << "\n";
            return 2;
        } else {
            roots.emplace_back(a);
        }
    }

#ifdef _WIN32
    if (!cfg.s3_bucket.empty()) _putenv_s("S3_BUCKET", cfg.s3_bucket.c_str());
    if (!cfg.gdrive_token.empty()) _putenv_s("GDRIVE_TOKEN", cfg.gdrive_token.c_str());
    if (!cfg.azure_connection_str.empty()) _putenv_s("AZURE_STORAGE_CONNECTION_STRING", cfg.azure_connection_str.c_str());
    if (!cfg.azure_container.empty()) _putenv_s("AZURE_CONTAINER", cfg.azure_container.c_str());
#else
    if (!cfg.s3_bucket.empty()) setenv("S3_BUCKET", cfg.s3_bucket.c_str(), 1);
    if (!cfg.gdrive_token.empty()) setenv("GDRIVE_TOKEN", cfg.gdrive_token.c_str(), 1);
    if (!cfg.azure_connection_str.empty()) setenv("AZURE_STORAGE_CONNECTION_STRING", cfg.azure_connection_str.c_str(), 1);
    if (!cfg.azure_container.empty()) setenv("AZURE_CONTAINER", cfg.azure_container.c_str(), 1);
#endif

    try {
        auto timer_start = std::chrono::steady_clock::now();
        fo::core::Engine engine(cfg);

        // Crash recovery (roast rounds 6/8): a previous process
        // may have died between journaling an intent row and its
        // rename (or inside undo's). Reconcile those rows against
        // the live tree before doing anything else, so the
        // journal never silently disagrees with the disk.
        try {
            fo::core::OperationRepository recovery_repo(engine.database());
            if (int n = recovery_repo.reconcile_pending(); n > 0) {
                std::cerr << "Recovered " << n
                          << " interrupted operation record(s) from a previous crash.\n";
            }
        } catch (const std::exception& re) {
            std::cerr << "Warning: crash recovery skipped (" << re.what() << ")\n";
        }

        // Convenience aliases for newer command blocks added later in the file.
        std::vector<std::string> args;
        args.reserve(static_cast<size_t>(argc > 1 ? argc - 1 : 0));
        for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);

        // Positional view (command + non-flag tokens). Handlers that
        // index positionally must use this: global options such as
        // --db=<path> may appear anywhere, and raw indexing took
        // them as values (flow run "executed" on '--db=...').
        // Handlers scanning for their own --flags keep using args.
        std::vector<std::string> pargs;
        for (const auto& a : args) {
            if (pargs.empty() || a.empty() || a[0] != '-' || a == "-") pargs.push_back(a);
        }

        std::vector<std::string> paths;
        paths.reserve(roots.size());
        for (const auto& root : roots) paths.push_back(root.string());

        // Post-scan filter lambda for size, exclude patterns, and depth
        auto apply_filters = [&](std::vector<fo::core::FileInfo>& files) {
            if (min_size > 0 || max_size < std::numeric_limits<std::uintmax_t>::max() || !exclude_patterns.empty() || no_recursive) {
                // Build normalized root set for depth filtering
                std::vector<std::string> norm_roots;
                if (no_recursive) {
                    for (const auto& r : roots) {
                        auto p = std::filesystem::canonical(r).string();
                        if (!p.empty() && p.back() != '/' && p.back() != '\\') p += '\\';
                        norm_roots.push_back(p);
                    }
                }
                std::erase_if(files, [&](const fo::core::FileInfo& f) {
                    if (f.size < min_size || f.size > max_size) return true;
                    // Extract filename from URI
                    std::string fname = f.uri;
                    auto slash = fname.find_last_of("/\\");
                    if (!exclude_patterns.empty()) {
                        std::string name_only = (slash != std::string::npos) ? fname.substr(slash + 1) : fname;
                        for (const auto& pat : exclude_patterns) {
                            if (glob_match(pat, name_only)) return true;
                        }
                    }
                    if (no_recursive) {
                        // File must be directly inside one of the roots (no extra subdirectory)
                        std::string dir = (slash != std::string::npos) ? fname.substr(0, slash + 1) : "";
                        try {
                            auto canon_dir = std::filesystem::canonical(dir).string();
                            if (!canon_dir.empty() && canon_dir.back() != '/' && canon_dir.back() != '\\') canon_dir += '\\';
                            bool in_root = false;
                            for (const auto& nr : norm_roots) {
                                if (canon_dir == nr) { in_root = true; break; }
                            }
                            if (!in_root) return true;
                        } catch (...) { return true; }
                    }
                    return false;
                });
            }
        };

        // Honest paths: the std scanner silently skips nonexistent
        // roots, so a typo'd path used to produce empty output and
        // exit 0. Warn about every missing root, and fail when a
        // path-consuming command has nothing existing to process.
        {
            // "search" is exempt: its first positional is a query,
            // not a path, and the handler validates its own roots.
            static const std::string kPathCommands[] = {
                "scan", "duplicates", "hash", "metadata", "ocr", "similar",
                "vhash", "afingerprint", "classify", "organize",
                "delete-duplicates", "rename", "stats", "export", "convert",
                "rename-batch", "watch", "scrub", "lint", "replace",
            };
            bool path_command = std::find(std::begin(kPathCommands), std::end(kPathCommands),
                                          command) != std::end(kPathCommands);
            if (path_command && !roots.empty()) {
                size_t existing = 0;
                for (const auto& r : roots) {
                    // Cloud-scanner URIs (gdrive://, s3://, azure://) are
                    // not filesystem paths; the selected provider validates
                    // its own URI. Checking std::filesystem::exists() on
                    // them used to reject every cloud scan up front.
                    if (r.string().find("://") != std::string::npos) {
                        ++existing;
                        continue;
                    }
                    std::error_code ec;
                    if (std::filesystem::exists(r, ec)) {
                        ++existing;
                    } else {
                        std::cerr << "Warning: path does not exist: " << r.string() << "\n";
                    }
                }
                if (existing == 0) {
                    std::cerr << "Error: no existing paths to process.\n";
                    return 1;
                }
            }
        }

        if (command == "scan") {
            auto files = engine.scan(roots, exts, follow_symlinks, prune);
            apply_filters(files);
            if (count_only) {
                std::cout << files.size() << "\n";
            } else if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"items\": [\n";
                for (size_t i = 0; i < files.size(); ++i) {
                    // mtime (unix seconds): the classic dashboard's
                    // date column reads it; it was missing, which
                    // rendered "Invalid Date" for every row.
                    auto mtime_unix = std::chrono::system_clock::to_time_t(
                        std::chrono::clock_cast<std::chrono::system_clock>(files[i].mtime));
                    std::cout << "  {\"path\": \"" << fo::core::Exporter::json_escape(files[i].uri)
                              << "\", \"size\": " << files[i].size
                              << ", \"mtime\": " << mtime_unix << "}";
                    if (i + 1 < files.size()) std::cout << ",";
                    std::cout << "\n";
                }
                std::cout << "]}\n";
            } else {
                for (const auto& f : files) {
                    std::cout << f.uri << "\n";
                }
            }
            if (verbose) std::cerr << "Scanned " << files.size() << " files\n";
        } else if (command == "duplicates") {
            auto files = engine.scan(roots, exts, follow_symlinks, prune);
            apply_filters(files);
            
            std::vector<fo::core::DuplicateGroup> groups;
            
            if (verification_mode == "media") {
                if (verbose) std::cerr << "Scanned " << files.size() << " files, analyzing media...\n";
                // Separate videos and audio
                std::vector<fo::core::FileInfo> videos;
                std::vector<fo::core::FileInfo> audios;
                
                for (const auto& f : files) {
                    std::string ext = std::filesystem::path(f.uri).extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                    if (ext == ".mp4" || ext == ".mkv" || ext == ".avi" || ext == ".mov" || ext == ".webm") videos.push_back(f);
                    else if (ext == ".mp3" || ext == ".flac" || ext == ".wav" || ext == ".aac" || ext == ".ogg" || ext == ".m4a") audios.push_back(f);
                }
                
                if (verbose) std::cerr << "Found " << videos.size() << " videos and " << audios.size() << " audio files.\n";
                
                // --- Video Deduplication ---
                auto vhasher = fo::core::Registry<fo::core::IVideoHasher>::instance().create("ffmpeg");
                if (vhasher && !videos.empty()) {
                    if (verbose) std::cerr << "Hashing " << videos.size() << " videos...\n";
                    std::vector<fo::core::VideoHashResult> vhashes(videos.size());
                    
                    if (num_threads > 1) {
                        std::vector<std::thread> threads;
                        size_t chunk = (videos.size() + num_threads - 1) / num_threads;
                        for (int t = 0; t < num_threads; ++t) {
                            size_t start = t * chunk;
                            size_t end = std::min(start + chunk, videos.size());
                            if (start >= videos.size()) break;
                            threads.emplace_back([&, start, end]() {
                                auto th_hasher = fo::core::Registry<fo::core::IVideoHasher>::instance().create("ffmpeg");
                                for (size_t i = start; i < end; ++i) {
                                    try { vhashes[i] = th_hasher->hash_video(videos[i].uri, 32); } catch (...) {}
                                }
                            });
                        }
                        for (auto& th : threads) th.join();
                    } else {
                        for (size_t i = 0; i < videos.size(); ++i) {
                            try { vhashes[i] = vhasher->hash_video(videos[i].uri, 32); } catch (...) {}
                        }
                    }
                    
                    // Group similar videos O(N^2)
                    std::vector<bool> grouped(videos.size(), false);
                    for (size_t i = 0; i < videos.size(); ++i) {
                        if (grouped[i] || vhashes[i].frame_hashes.empty()) continue;
                        
                        fo::core::DuplicateGroup dg;
                        dg.files.push_back(videos[i]);
                        grouped[i] = true;
                        
                        for (size_t j = i + 1; j < videos.size(); ++j) {
                            if (grouped[j] || vhashes[j].frame_hashes.empty()) continue;
                            if (vhashes[i].similarity(vhashes[j]) >= 0.90) { // 90% similarity
                                dg.files.push_back(videos[j]);
                                grouped[j] = true;
                            }
                        }
                        if (dg.files.size() > 1) {
                            dg.size = dg.files[0].size; // reference size
                            dg.fast64 = "vhash_sim";
                            groups.push_back(std::move(dg));
                        }
                    }
                }
                
                // --- Audio Deduplication ---
                auto ahasher = fo::core::Registry<fo::core::IAudioFingerprinter>::instance().create("chromaprint");
                if (ahasher && !audios.empty()) {
                    if (verbose) std::cerr << "Fingerprinting " << audios.size() << " audios...\n";
                    std::vector<fo::core::AudioFingerprint> afingerprints(audios.size());
                    
                    if (num_threads > 1) {
                        std::vector<std::thread> threads;
                        size_t chunk = (audios.size() + num_threads - 1) / num_threads;
                        for (int t = 0; t < num_threads; ++t) {
                            size_t start = t * chunk;
                            size_t end = std::min(start + chunk, audios.size());
                            if (start >= audios.size()) break;
                            threads.emplace_back([&, start, end]() {
                                auto th_hasher = fo::core::Registry<fo::core::IAudioFingerprinter>::instance().create("chromaprint");
                                for (size_t i = start; i < end; ++i) {
                                    try { afingerprints[i] = th_hasher->fingerprint(audios[i].uri, 120.0); } catch (...) {}
                                }
                            });
                        }
                        for (auto& th : threads) th.join();
                    } else {
                        for (size_t i = 0; i < audios.size(); ++i) {
                            try { afingerprints[i] = ahasher->fingerprint(audios[i].uri, 120.0); } catch (...) {}
                        }
                    }
                    
                    // Group similar audios O(N^2)
                    std::vector<bool> grouped(audios.size(), false);
                    for (size_t i = 0; i < audios.size(); ++i) {
                        if (grouped[i] || afingerprints[i].fingerprints.empty()) continue;
                        
                        fo::core::DuplicateGroup dg;
                        dg.files.push_back(audios[i]);
                        grouped[i] = true;
                        
                        for (size_t j = i + 1; j < audios.size(); ++j) {
                            if (grouped[j] || afingerprints[j].fingerprints.empty()) continue;
                            if (afingerprints[i].similarity(afingerprints[j]) >= 0.85) { // 85% similarity
                                dg.files.push_back(audios[j]);
                                grouped[j] = true;
                            }
                        }
                        if (dg.files.size() > 1) {
                            dg.size = dg.files[0].size; // reference size
                            dg.fast64 = "afingerprint_sim";
                            groups.push_back(std::move(dg));
                        }
                    }
                }
                if (verbose) std::cerr << "Media analysis completed.\n";
            } else {
                if (verbose) std::cerr << "Scanned " << files.size() << " files, finding duplicates...\n";
                groups = engine.find_duplicates(files);
                if (verbose) std::cerr << "Found " << groups.size() << " duplicate groups\n";

                // Apply verification mode
                if (verification_mode == "safe" || verification_mode == "paranoid") {
                    if (verbose) std::cerr << "Running strong hash verification...\n";
                    // Collect all files that need strong hashing across all groups
                    struct StrongHashTask { size_t group_idx; size_t file_idx; std::string hash; };
                    std::vector<StrongHashTask> tasks;
                    for (size_t gi = 0; gi < groups.size(); ++gi) {
                        for (size_t fi = 0; fi < groups[gi].files.size(); ++fi) {
                            tasks.push_back({gi, fi, ""});
                        }
                    }

                    auto& hasher = engine.hasher();
                    if (num_threads > 1 && tasks.size() > 1) {
                        // Parallel strong hashing
                        std::vector<std::thread> threads;
                        size_t chunk = (tasks.size() + num_threads - 1) / num_threads;
                        for (int t = 0; t < num_threads; ++t) {
                            size_t start = t * chunk;
                            size_t end = std::min(start + chunk, tasks.size());
                            if (start >= tasks.size()) break;
                            threads.emplace_back([&, start, end]() {
                                auto th = fo::core::Registry<fo::core::IHasher>::instance().create(hasher.name());
                                for (size_t i = start; i < end; ++i) {
                                    auto strong = th->strong(std::filesystem::path(groups[tasks[i].group_idx].files[tasks[i].file_idx].uri));
                                    tasks[i].hash = strong.value_or("unknown");
                                }
                            });
                        }
                        for (auto& th : threads) th.join();
                    } else {
                    // Sequential strong hashing
                    for (auto& task : tasks) {
                        auto strong = hasher.strong(std::filesystem::path(groups[task.group_idx].files[task.file_idx].uri));
                        task.hash = strong.value_or("unknown");
                    }
                }

                // Regroup by strong hash within each original group
                std::vector<fo::core::DuplicateGroup> refined;
                size_t task_idx = 0;
                for (size_t gi = 0; gi < groups.size(); ++gi) {
                    std::unordered_map<std::string, std::vector<fo::core::FileInfo>> by_strong;
                    for (size_t fi = 0; fi < groups[gi].files.size(); ++fi) {
                        by_strong[tasks[task_idx].hash].push_back(std::move(groups[gi].files[fi]));
                        ++task_idx;
                    }
                    for (auto& kv : by_strong) {
                        if (kv.second.size() >= 2) {
                            fo::core::DuplicateGroup rg;
                            rg.size = groups[gi].size;
                            rg.fast64 = groups[gi].fast64;
                            rg.files = std::move(kv.second);
                            refined.push_back(std::move(rg));
                        }
                    }
                }
                groups = std::move(refined);
                if (verbose) std::cerr << "Strong hash refined to " << groups.size() << " groups\n";
            }

            if (verification_mode == "paranoid") {
                // Byte-by-byte comparison: confirm duplicates by reading file contents
                std::vector<fo::core::DuplicateGroup> verified;
                for (auto& g : groups) {
                    if (g.files.size() < 2) continue;
                    // Compare all files byte-by-byte against the first file
                    auto& reference = g.files[0];
                    std::vector<fo::core::FileInfo> matches;
                    matches.push_back(reference);

                    std::ifstream ref_stream(reference.uri, std::ios::binary);
                    if (!ref_stream) continue;
                    std::vector<char> ref_buf(std::istreambuf_iterator<char>(ref_stream), {});

                    for (size_t i = 1; i < g.files.size(); ++i) {
                        std::ifstream cmp_stream(g.files[i].uri, std::ios::binary);
                        if (!cmp_stream) continue;
                        std::vector<char> cmp_buf(std::istreambuf_iterator<char>(cmp_stream), {});
                        if (ref_buf == cmp_buf) {
                            matches.push_back(g.files[i]);
                        }
                    }
                    if (matches.size() >= 2) {
                        fo::core::DuplicateGroup vg;
                        vg.size = g.size;
                        vg.fast64 = g.fast64;
                        vg.files = std::move(matches);
                        verified.push_back(std::move(vg));
                    }
                }
                groups = std::move(verified);
            }
            
            } // End of else block for normal duplicates

            if (count_only) {
                std::cout << groups.size() << "\n";
            } else if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"items\": [\n";
                for (size_t i = 0; i < groups.size(); ++i) {
                    const auto& g = groups[i];
                    std::cout << "  {\"size\": " << g.size << ", \"hash\": \"" << g.fast64
                              << "\", \"mode\": \"" << verification_mode << "\", \"files\": [\n";
                    for (size_t j = 0; j < g.files.size(); ++j) {
                        std::cout << "    \"" << fo::core::Exporter::json_escape(g.files[j].uri) << "\"";
                        if (j + 1 < g.files.size()) std::cout << ",";
                        std::cout << "\n";
                    }
                    std::cout << "  ]}";
                    if (i + 1 < groups.size()) std::cout << ",";
                    std::cout << "\n";
                }
                std::cout << "]}\n";
            } else {
                std::cout << "Verification mode: " << verification_mode << "\n";
                for (const auto& g : groups) {
                    std::cout << "== size=" << g.size << ", fast64=" << g.fast64 << "\n";
                    for (const auto& f : g.files) {
                        std::cout << "  " << f.uri << "\n";
                    }
                }
            }
        } else if (command == "hash") {
            auto files = engine.scan(roots, exts, follow_symlinks, prune);
            apply_filters(files);
            auto& hasher = engine.hasher();

            // Compute hashes (parallel if --threads > 1)
            struct HashResult { size_t idx; std::string hash; };
            std::vector<HashResult> results(files.size());

            if (num_threads > 1 && files.size() > 1) {
                // Parallel hashing with thread pool
                std::vector<std::thread> threads;
                size_t chunk = (files.size() + num_threads - 1) / num_threads;

                for (int t = 0; t < num_threads; ++t) {
                    size_t start = t * chunk;
                    size_t end = std::min(start + chunk, files.size());
                    if (start >= files.size()) break;

                    threads.emplace_back([&, start, end]() {
                        // Each thread gets its own hasher instance to avoid contention.
                        // Per-item catch: an exception escaping a
                        // thread body is std::terminate. Hashers
                        // signal failure with an empty hash (see
                        // the accounting below), so a vanishing or
                        // unreadable file degrades to "" here too.
                        auto thread_hasher = fo::core::Registry<fo::core::IHasher>::instance().create(hasher.name());
                        for (size_t i = start; i < end; ++i) {
                            try {
                                results[i] = { i, thread_hasher->fast64(std::filesystem::path(files[i].uri)) };
                            } catch (...) {
                                results[i] = { i, std::string() };
                            }
                        }
                    });
                }
                for (auto& th : threads) th.join();
            } else {
                // Sequential hashing
                for (size_t i = 0; i < files.size(); ++i) {
                    results[i] = { i, hasher.fast64(std::filesystem::path(files[i].uri)) };
                }
            }

            // Output results (always on main thread). Hashers signal
            // failure with an empty hash (dhash on a non-image,
            // fast64 on an unreadable file): never print or store
            // blanks as if they were hashes — name and count them.
            size_t failed_hashes = 0;
            for (size_t i = 0; i < results.size(); ++i) {
                if (results[i].hash.empty()) {
                    ++failed_hashes;
                    std::cerr << "Warning: could not hash " << files[i].uri << "\n";
                }
            }
            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"items\": [\n";
                bool first = true;
                for (size_t i = 0; i < results.size(); ++i) {
                    if (results[i].hash.empty()) continue;
                    if (!first) std::cout << ",\n";
                    first = false;
                    std::cout << "  {\"path\": \"" << fo::core::Exporter::json_escape(files[i].uri)
                              << "\", \"hash\": \"" << results[i].hash << "\"}";
                    if (files[i].id != 0) {
                        engine.file_repository().add_hash(files[i].id, hasher.name(), results[i].hash);
                    }
                }
                std::cout << "\n]}\n";
            } else {
                for (size_t i = 0; i < results.size(); ++i) {
                    if (results[i].hash.empty()) continue;
                    std::cout << results[i].hash << "  " << files[i].uri << "\n";
                    if (files[i].id != 0) {
                        engine.file_repository().add_hash(files[i].id, hasher.name(), results[i].hash);
                    }
                }
            }
            if (failed_hashes > 0) {
                std::cerr << "Error: failed to hash " << failed_hashes << " of "
                          << results.size() << " file(s).\n";
                return 1;
            }
        } else if (command == "metadata") {
            auto files = engine.scan(roots, exts, follow_symlinks, prune);
            apply_filters(files);
            auto provider = fo::core::Registry<fo::core::IMetadataProvider>::instance().create("tinyexif");
            if (!provider) {
                std::cerr << "Metadata provider 'tinyexif' not found.\n";
                return 1;
            }
            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"items\": [\n";
                bool first = true;
                for (const auto& f : files) {
                    fo::core::ImageMetadata meta;
                    if (provider->read(std::filesystem::path(f.uri), meta)) {
                        if (!first) std::cout << ",\n";
                        first = false;
                        std::cout << "  {\"path\": \"" << fo::core::Exporter::json_escape(f.uri) << "\"";
                        if (meta.date.has_taken) {
                            auto t = std::chrono::system_clock::to_time_t(meta.date.taken);
                            std::tm tm_buf;
#ifdef _WIN32
                            localtime_s(&tm_buf, &t);
#else
                            localtime_r(&t, &tm_buf);
#endif
                            std::ostringstream oss;
                            oss << std::put_time(&tm_buf, "%Y-%m-%dT%H:%M:%S");
                            std::cout << ", \"taken\": \"" << oss.str() << "\"";
                        }
                        if (meta.has_gps) {
                            std::cout << ", \"gps_lat\": " << meta.gps_lat << ", \"gps_lon\": " << meta.gps_lon;
                        }
                        std::cout << "}";
                    }
                }
                std::cout << "\n]}\n";
            } else {
                for (const auto& f : files) {
                    fo::core::ImageMetadata meta;
                    if (provider->read(std::filesystem::path(f.uri), meta)) {
                        std::cout << f.uri << ":\n";
                        if (meta.date.has_taken) {
                            auto t = std::chrono::system_clock::to_time_t(meta.date.taken);
#ifdef _WIN32
                            char tbuf[64];
                            ctime_s(tbuf, sizeof(tbuf), &t);
                            std::cout << "  Taken: " << tbuf;
#else
                            char tbuf_posix[26]; ctime_r(&t, tbuf_posix); tbuf_posix[24] = 0; std::cout << "  Taken: " << tbuf_posix;
#endif
                        }
                        if (meta.has_gps) {
                            std::cout << "  GPS: " << meta.gps_lat << ", " << meta.gps_lon << "\n";
                        }
                    }
                }
            }
        } else if (command == "ocr") {
            auto files = engine.scan(roots, exts, follow_symlinks, prune);
            apply_filters(files);
            auto provider = fo::core::Registry<fo::core::IOCRProvider>::instance().create("tesseract");
            if (!provider) {
                std::cerr << "OCR provider 'tesseract' not found.\n";
                return 1;
            }
            if (auto reason = provider->unavailable_reason(lang)) {
                std::cerr << "OCR provider 'tesseract' unavailable: " << *reason << "\n";
                return 1;
            }
            for (const auto& f : files) {
                auto result = provider->recognize(std::filesystem::path(f.uri), lang);
                if (result) {
                    std::cout << f.uri << ":\n";
                    std::cout << "  Text: " << result->text << "\n";
                }
            }
        } else if (command == "similar") {
            if (roots.empty()) {
                std::cerr << "Usage: fo similar <image_path> [--threshold=10] [--phash=dhash|phash|ahash]\n";
                return 1;
            }

            auto provider = fo::core::Registry<fo::core::IPerceptualHasher>::instance().create(phash_algo);
            if (!provider) {
                std::cerr << "Perceptual hasher '" << phash_algo << "' not found. Use --list-phash to see available options.\n";
                return 1;
            }

            // The stored index only ever holds 'dhash' values (the
            // hash command's sole perceptual hasher). Comparing a
            // phash/ahash query hash against them returns confident
            // nonsense (the perceptual opposite "matched"), so
            // refuse providers whose algorithm is not dhash. The
            // provider's own name() is the check: "opencv" is a
            // dhash alias and stays allowed.
            if (provider->name() != "dhash") {
                std::cerr << "Error: the similarity index stores only 'dhash' hashes "
                             "(written by `hash --hasher=dhash`); --phash=" << phash_algo
                          << " (" << provider->name() << ") cannot be compared against them. "
                             "Re-run with the default dhash.\n";
                return 1;
            }

            {
                std::error_code ec;
                if (!std::filesystem::is_regular_file(roots[0], ec)) {
                    std::cerr << "Error: " << roots[0]
                              << " is not a file (similar takes one image file, not a folder).\n";
                    return 1;
                }
            }

            auto res = provider->compute(roots[0]);
            if (!res) {
                std::cerr << "Failed to compute hash for " << roots[0] << "\n";
                return 1;
            }

            auto matches = engine.file_repository().find_similar_images(res->value, threshold);

            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"query\": \"" << fo::core::Exporter::json_escape(roots[0].string()) << "\""
                          << ", \"hash\": \"" << res->value << "\""
                          << ", \"algorithm\": \"" << phash_algo << "\""
                          << ", \"threshold\": " << threshold
                          << ", \"matches\": [\n";
                for (size_t i = 0; i < matches.size(); ++i) {
                    auto fi = engine.file_repository().get_by_id(matches[i]);
                    if (fi) {
                        std::cout << "    {\"id\": " << fi->id
                                  << ", \"path\": \"" << fo::core::Exporter::json_escape(fi->uri) << "\""
                                  << ", \"size\": " << fi->size
                                  << "}" << (i + 1 < matches.size() ? "," : "") << "\n";
                    }
                }
                std::cout << "  ]\n}\n";
            } else {
                std::cout << "Target hash: " << res->value << " (" << res->method << ")\n";
                std::cout << "Algorithm: " << phash_algo << ", Threshold: " << threshold << "\n";
                std::cout << "Found " << matches.size() << " similar images:\n";
                for (auto id : matches) {
                    auto fi = engine.file_repository().get_by_id(id);
                    if (fi) {
                        std::cout << "  " << fi->uri << "\n";
                    }
                }
            }
        } else if (command == "vhash") {
            if (roots.empty()) {
                std::cerr << "Usage: fo vhash <video_path>\n";
                return 1;
            }

            auto provider = fo::core::Registry<fo::core::IVideoHasher>::instance().create("ffmpeg");
            if (!provider) {
                std::cerr << "Video hasher 'ffmpeg' not found (ensure FFmpeg is available and compiled).\n";
                return 1;
            }

            // Every input is hashed (the dashboard cards promise
            // comma-separated files); failures are named and counted
            // instead of silently dropping inputs after the first.
            size_t failed_media = 0;
            if (format == "json") std::cout << "{\"schema_version\": 2, \"items\": [\n";
            bool first_json = true;
            for (const auto& root : roots) {
                fo::core::VideoHashResult res;
                try {
                    res = provider->hash_video(root, 16); // sample 16 frames for speed
                } catch (const std::exception& e) {
                    ++failed_media;
                    std::cerr << "Warning: could not hash video " << root << ": " << e.what() << "\n";
                    continue;
                }
                if (format == "json") {
                    if (!first_json) std::cout << ",\n";
                    first_json = false;
                    std::cout << "  {\n";
                    std::cout << "    \"path\": \"" << fo::core::Exporter::json_escape(res.path.string()) << "\",\n";
                    std::cout << "    \"duration\": " << res.duration_sec << ",\n";
                    std::cout << "    \"width\": " << res.width << ",\n";
                    std::cout << "    \"height\": " << res.height << ",\n";
                    std::cout << "    \"codec\": \"" << fo::core::Exporter::json_escape(res.codec) << "\",\n";
                    std::cout << "    \"fps\": " << res.fps << ",\n";
                    std::cout << "    \"frames\": [\n";
                    for (size_t i = 0; i < res.frame_hashes.size(); ++i) {
                        std::cout << "      {\"timestamp\": " << res.frame_hashes[i].timestamp_sec
                                  << ", \"hash\": " << res.frame_hashes[i].hash << "}"
                                  << (i + 1 < res.frame_hashes.size() ? "," : "") << "\n";
                    }
                    std::cout << "    ]\n";
                    std::cout << "  }";
                } else {
                    std::cout << "Video: " << res.path << "\n";
                    std::cout << "  Codec: " << res.codec << " (" << res.width << "x" << res.height << " @ " << res.fps << " fps)\n";
                    std::cout << "  Duration: " << std::fixed << std::setprecision(2) << res.duration_sec << "s\n";
                    std::cout << "  Hashes (" << res.frame_hashes.size() << " samples):\n";
                    for (const auto& fh : res.frame_hashes) {
                        std::cout << "    [" << std::fixed << std::setprecision(2) << fh.timestamp_sec << "s] " << fh.hash << "\n";
                    }
                }
            }
            if (format == "json") std::cout << "\n]}\n";
            if (failed_media > 0) {
                std::cerr << "Error: failed to hash " << failed_media << " of "
                          << roots.size() << " file(s).\n";
                return 1;
            }

        } else if (command == "afingerprint") {
            if (roots.empty()) {
                std::cerr << "Usage: fo afingerprint <audio_path>\n";
                return 1;
            }

            auto provider = fo::core::Registry<fo::core::IAudioFingerprinter>::instance().create("chromaprint");
            if (!provider) {
                std::cerr << "Audio fingerprinter 'chromaprint' not found (ensure Chromaprint/FFmpeg are available and compiled).\n";
                return 1;
            }

            // Every input is fingerprinted (see vhash); failures
            // are named and counted instead of silently dropped.
            size_t failed_media = 0;
            if (format == "json") std::cout << "{\"schema_version\": 2, \"items\": [\n";
            bool first_json = true;
            for (const auto& root : roots) {
                fo::core::AudioFingerprint res;
                try {
                    res = provider->fingerprint(root, 120.0); // max 120s
                } catch (const std::exception& e) {
                    ++failed_media;
                    std::cerr << "Warning: could not fingerprint " << root << ": " << e.what() << "\n";
                    continue;
                }
                if (format == "json") {
                    if (!first_json) std::cout << ",\n";
                    first_json = false;
                    std::cout << "  {\n";
                    std::cout << "    \"path\": \"" << fo::core::Exporter::json_escape(res.path.string()) << "\",\n";
                    std::cout << "    \"duration\": " << res.duration_sec << ",\n";
                    std::cout << "    \"sample_rate\": " << res.sample_rate << ",\n";
                    std::cout << "    \"channels\": " << res.channels << ",\n";
                    std::cout << "    \"codec\": \"" << fo::core::Exporter::json_escape(res.codec) << "\",\n";
                    std::cout << "    \"bitrate\": " << res.bitrate << ",\n";
                    std::cout << "    \"fingerprint_chunks\": " << res.fingerprints.size() << "\n";
                    std::cout << "  }";
                } else {
                    std::cout << "Audio: " << res.path << "\n";
                    std::cout << "  Codec: " << res.codec << " (" << res.sample_rate << "Hz, " << res.channels << "ch, " << (res.bitrate/1000) << "kbps)\n";
                    std::cout << "  Duration: " << std::fixed << std::setprecision(2) << res.duration_sec << "s\n";
                    std::cout << "  Fingerprint: Generated " << res.fingerprints.size() << " 32-bit chunks.\n";
                }
            }
            if (format == "json") std::cout << "\n]}\n";
            if (failed_media > 0) {
                std::cerr << "Error: failed to fingerprint " << failed_media << " of "
                          << roots.size() << " file(s).\n";
                return 1;
            }
        } else if (command == "classify") {
            auto files = engine.scan(roots, exts, follow_symlinks, prune);
            apply_filters(files);
            auto provider = fo::core::Registry<fo::core::IImageClassifier>::instance().create("onnx");
            if (!provider) {
                std::cerr << "Classifier 'onnx' not found.\n";
                return 1;
            }
            if (auto reason = provider->unavailable_reason()) {
                std::cerr << "Classifier 'onnx' unavailable: " << *reason << "\n";
                return 1;
            }

            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"items\": [\n";
                bool first_file = true;
                for (const auto& f : files) {
                    auto results = provider->classify(std::filesystem::path(f.uri));
                    if (!results.empty()) {
                        if (!first_file) std::cout << ",\n";
                        first_file = false;
                        std::cout << "  {\"path\": \"" << fo::core::Exporter::json_escape(f.uri) << "\""
                                  << ", \"classifications\": [";
                        for (size_t i = 0; i < results.size(); ++i) {
                            const auto& r = results[i];
                            std::cout << "{\"label\": \"" << fo::core::Exporter::json_escape(r.label) << "\""
                                      << ", \"confidence\": " << r.confidence << "}";
                            if (i + 1 < results.size()) std::cout << ", ";
                            if (f.id != 0) {
                                engine.file_repository().add_tag(f.id, r.label, r.confidence, "ai");
                            }
                        }
                        std::cout << "]}";
                    }
                }
                std::cout << "\n]}\n";
            } else {
                for (const auto& f : files) {
                    auto results = provider->classify(std::filesystem::path(f.uri));
                    if (!results.empty()) {
                        std::cout << f.uri << ":\n";
                        for (const auto& r : results) {
                            std::cout << "  " << r.label << " (" << r.confidence << ")\n";
                            if (f.id != 0) {
                                engine.file_repository().add_tag(f.id, r.label, r.confidence, "ai");
                            }
                        }
                    }
                }
            }
        } else if (command == "organize") {
            if (rule_template.empty() && rules_file.empty()) {
                std::cerr << "Error: --rule or --rules argument is required for organize command.\n";
                return 1;
            }
            // Preview by default (safety standard): organizing
            // moves files, so it acts only with --apply, matching
            // delete-duplicates. --dry-run previews even when
            // --apply is also given.
            const bool applied = apply && !dry_run;

            auto files = engine.scan(roots, exts, follow_symlinks, prune);
            apply_filters(files);
            // Never move our own live database files: the --db path may
            // sit inside the organized folder, and renaming an open
            // SQLite database (or its -wal/-shm) corrupts state.
            {
                const auto db_abs = std::filesystem::absolute(engine.database().db_path());
                auto is_own_db = [&](const std::string& uri) {
                    std::error_code ec;
                    auto p = std::filesystem::absolute(uri, ec);
                    if (ec) return false;
                    return p == db_abs || p == db_abs.string() + "-wal" ||
                           p == db_abs.string() + "-shm" || p == db_abs.string() + "-journal";
                };
                files.erase(std::remove_if(files.begin(), files.end(),
                                           [&](const fo::core::FileInfo& fi) { return is_own_db(fi.uri); }),
                            files.end());
            }
            fo::core::RuleEngine rule_engine;

            if (!rule_template.empty()) {
                rule_engine.add_rule({"cli_rule", "", rule_template});
            }

            if (!rules_file.empty()) {
                if (!rule_engine.load_rules_from_yaml(rules_file)) {
                    std::cerr << "Failed to load rules from " << rules_file << "\n";
                    return 1;
                }
            }

            // Malformed templates expand literally (a "{bogus}"
            // folder of renamed files); reject them as usage
            // errors before touching anything.
            for (const auto& r : rule_engine.rules()) {
                if (auto bad = fo::core::RuleEngine::validate_template(r.destination_template)) {
                    std::cerr << "Invalid rule template \"" << r.destination_template << "\": " << *bad << "\n";
                    return 2;
                }
            }

            std::vector<std::pair<std::string, std::string>> moves;
            // One journal batch for the whole command, so a single
            // undo restores every move this invocation made.
            fo::core::OperationRepository batch_repo(engine.database());
            const int64_t op_batch_id = batch_repo.allocate_batch_id();
            // Journal-time content hash: undo verifies the file at
            // the destination is still the file that was moved.
            auto journal_hasher = fo::core::Registry<fo::core::IHasher>::instance().create("fast64");
            int failed_moves = 0;

            struct MovePlan {
                const fo::core::FileInfo* f;
                std::filesystem::path new_path;
                int64_t intent_id = 0;
                fo::core::OperationRecord rec;
            };
            // Plan one move: resolve the destination, create and
            // journal its directories, refuse unsafe names and
            // occupied destinations. Shared by the dry-run pass
            // and the chunked real run below.
            auto make_plan = [&](const fo::core::FileInfo& f) -> std::optional<MovePlan> {
                std::vector<std::string> tags;
                if (f.id != 0) {
                    auto tag_pairs = engine.file_repository().get_tags(f.id);
                    for (const auto& p : tag_pairs) tags.push_back(p.first);
                }
                auto new_path_opt = rule_engine.apply_rules(f, tags);
                if (!new_path_opt || new_path_opt->string() == f.uri) return std::nullopt;
                if (destination_string_is_unsafe(new_path_opt->string())) {
                    ++failed_moves;
                    std::cerr << "Failed to move " << f.uri
                              << ": unsafe destination name in " << *new_path_opt << "\n";
                    return std::nullopt;
                }
                auto new_path = *new_path_opt;
                // Journal (and perform) the move with an absolute
                // destination: CWD-relative records made undo
                // silently do nothing from any other directory.
                // --dest roots relative destinations under a
                // chosen base instead of the process CWD (the
                // dashboard bridge sorts into the target folder;
                // its CWD is the server directory).
                if (new_path.is_relative()) {
                    std::error_code aec;
                    std::filesystem::path abs_path = dest_dir.empty()
                        ? std::filesystem::absolute(new_path, aec)
                        : std::filesystem::absolute(std::filesystem::path(dest_dir) / new_path, aec);
                    if (!aec) new_path = abs_path;
                }
                if (destination_name_is_unsafe(new_path)) {
                    ++failed_moves;
                    std::cerr << "Failed to move " << f.uri
                              << ": unsafe destination name " << new_path.filename() << "\n";
                    return std::nullopt;
                }
                if (applied) {
                    try {
                        if (!new_path.parent_path().empty()) {
                            // Create missing ancestors one segment
                            // at a time, journaling only segments
                            // THIS run actually created
                            // (create-then-journal: a directory
                            // another process created first is
                            // never journaled, so undo can never
                            // prune somebody else's dir).
                            std::vector<std::filesystem::path> missing;
                            for (auto p = new_path.parent_path();
                                 !p.empty() && !std::filesystem::exists(p);) {
                                missing.push_back(p);
                                auto parent = p.parent_path();
                                if (parent == p) break;
                                p = parent;
                            }
                            std::vector<std::string> created_dirs;
                            std::error_code dir_ec;
                            for (auto it = missing.rbegin(); it != missing.rend(); ++it) {
                                if (std::filesystem::create_directory(*it, dir_ec)) {
                                    created_dirs.push_back(std::filesystem::absolute(*it).string());
                                }
                                dir_ec.clear();
                            }
                            if (!created_dirs.empty()) {
                                fo::core::OperationRepository dir_repo(engine.database());
                                dir_repo.log_created_dirs(op_batch_id, created_dirs);
                            }
                            // Any remainder (race, perms) gets the
                            // bulk call; its failure surfaces at
                            // the rename below.
                            std::filesystem::create_directories(new_path.parent_path());
                        }
                        fo::core::fault_checkpoint("organize.after-mkdir");
                        // MSVC's rename replaces existing files:
                        // never silently overwrite a destination.
                        if (std::filesystem::exists(new_path)) {
                            throw std::runtime_error("destination exists: " + new_path.string());
                        }
                    } catch (const std::exception& e) {
                        ++failed_moves;
                        std::cerr << "Failed to move " << f.uri << ": " << e.what() << "\n";
                        return std::nullopt;
                    }
                }
                MovePlan p;
                p.f = &f;
                p.new_path = new_path;
                // Record the source's content identity in the
                // intent: if the destination drifts externally
                // before recovery, reconcile can tell it is no
                // longer the file that was moved.
                if (journal_hasher && f.size <= static_cast<std::uintmax_t>(journal_hash_limit_mb) * 1024 * 1024) {
                    try { p.rec.file_hash = journal_hasher->fast64(f.uri); } catch (...) {}
                }
                p.rec.timestamp = std::chrono::system_clock::now();
                p.rec.type = fo::core::OperationType::Move;
                p.rec.source_path = std::filesystem::path(f.uri).is_relative()
                    ? std::filesystem::absolute(f.uri).string() : f.uri;
                p.rec.dest_path = new_path.string();
                p.rec.file_size = f.size;
                p.rec.batch_id = op_batch_id;
                p.rec.status = "pending";
                return p;
            };

            if (!applied) {
                for (const auto& f : files) {
                    if (auto p = make_plan(f)) moves.push_back({f.uri, p->new_path.string()});
                }
            } else {
                // Chunked execution (durability vs fsync cost):
                // intents for a whole chunk commit in ONE
                // transaction BEFORE any of its moves, so the
                // intent-before-move promise holds per chunk,
                // not per fsync. Completions+audit commit in a
                // second transaction after the chunk's moves.
                // A crash anywhere reconciles: un-moved intents
                // drop, moved ones complete (identity fields
                // may be absent; undo falls back to size).
                fo::core::OperationRepository op_repo(engine.database());
                constexpr size_t kChunk = 128;
                for (size_t base = 0; base < files.size(); base += kChunk) {
                    std::vector<MovePlan> plans;
                    size_t chunk_end = std::min(base + kChunk, files.size());
                    for (size_t i = base; i < chunk_end; ++i) {
                        if (auto p = make_plan(files[i])) plans.push_back(std::move(*p));
                    }
                    if (plans.empty()) continue;
                    try {
                        engine.database().execute("BEGIN IMMEDIATE;");
                        for (auto& p : plans) p.intent_id = op_repo.log_operation(p.rec);
                        engine.database().execute("COMMIT;");
                    } catch (const std::exception& je) {
                        try { engine.database().execute("ROLLBACK;"); } catch (...) {}
                        for (auto& p : plans) {
                            ++failed_moves;
                            std::cerr << "Failed to move " << p.f->uri
                                      << ": journal intent write failed (" << je.what()
                                      << "); move not attempted\n";
                        }
                        continue;
                    }
                    fo::core::fault_checkpoint("organize.after-intent");
                    std::vector<MovePlan*> done;
                    for (auto& p : plans) {
                        std::error_code ren_ec;
                        if (!fo::core::move_file_no_replace(p.f->uri, p.new_path, ren_ec)) {
                            ++failed_moves;
                            std::cerr << "Failed to move " << p.f->uri << ": " << ren_ec.message() << "\n";
                            try { op_repo.delete_operation(p.intent_id); } catch (...) {}
                            continue;
                        }
                        fo::core::fault_checkpoint("organize.after-rename");
                        moves.push_back({p.f->uri, p.new_path.string()});
                        // Destination identity for undo, filled
                        // into the intent row at completion.
                        if (journal_hasher && p.f->size <= static_cast<std::uintmax_t>(journal_hash_limit_mb) * 1024 * 1024) {
                            try { p.rec.file_hash = journal_hasher->fast64(p.new_path); } catch (...) {}
                        }
                        {
                            std::error_code mec;
                            auto mt = std::filesystem::last_write_time(p.new_path, mec);
                            if (!mec) p.rec.dest_mtime = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::clock_cast<std::chrono::system_clock>(mt).time_since_epoch()).count();
                        }
                        p.rec.dest_file_id = fo::core::OperationRepository::file_identity(p.new_path);
                        done.push_back(&p);
                    }
                    try {
                        engine.database().execute("BEGIN IMMEDIATE;");
                        for (auto* p : done) {
                            op_repo.complete_operation(p->intent_id, p->rec);
                            // Keep the file index pointing at
                            // reality: hash consumers (similar)
                            // answer by repository path.
                            if (p->f->id != 0) {
                                try { engine.file_repository().update_path(p->f->id, p->new_path); } catch (...) {}
                            }
                            try {
                                fo::core::make_audit_logger(engine.database())
                                    ->log("move", p->f->uri, p->new_path.string(), p->f->size, "");
                            } catch (const std::exception& ae) {
                                std::cerr << "Warning: audit write failed for " << p->f->uri
                                          << ": " << ae.what() << "\n";
                            }
                        }
                        engine.database().execute("COMMIT;");
                    } catch (const std::exception& je) {
                        try { engine.database().execute("ROLLBACK;"); } catch (...) {}
                        // Moves stand (rolling them back would
                        // risk more than it saves); their rows
                        // stay pending and reconcile at startup.
                        std::cerr << "Warning: journal completion failed (" << je.what()
                                  << "); moves stand and reconcile on next run\n";
                    }
                    fo::core::fault_checkpoint("organize.after-complete");
                }
            }

            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"dry_run\": " << (applied ? "false" : "true")
                          << ", \"total_files\": " << files.size()
                          << ", \"moved\": " << (applied ? static_cast<int>(moves.size()) : 0)
                          << ", \"failed\": " << failed_moves
                          << ", \"moves\": [\n";
                for (size_t i = 0; i < moves.size(); ++i) {
                    std::cout << "    {\"source\": \"" << fo::core::Exporter::json_escape(moves[i].first) << "\""
                              << ", \"dest\": \"" << fo::core::Exporter::json_escape(moves[i].second) << "\"}"
                              << (i + 1 < moves.size() ? "," : "") << "\n";
                }
                std::cout << "  ]\n}\n";
            } else {
                std::cout << "Organizing " << files.size() << " files...\n";
                if (!applied) std::cout << "(Preview - no files moved; pass --apply to move)\n";
                for (const auto& m : moves) {
                    std::cout << m.first << " -> " << m.second << "\n";
                }
                if (failed_moves > 0) {
                    std::cerr << failed_moves << " move(s) failed; "
                              << moves.size() << " succeeded.\n";
                }
            }
            // A run where moves failed must not report success to
            // scripts or the dashboard bridge.
            if (failed_moves > 0) return 1;
        } else if (command == "delete-duplicates") {
            auto groups = engine.duplicate_repository().get_all_groups();

            // Scope to the given roots: groups in the DB come from the
            // last `duplicates` run, which may have covered a different
            // folder. Acting on them blindly deleted files outside the
            // folder the user pointed at.
            std::vector<std::string> scope_prefixes;
            for (const auto& r : roots) {
                std::error_code ec;
                auto abs_root = std::filesystem::absolute(r, ec).lexically_normal().generic_string();
                if (!ec) scope_prefixes.push_back(abs_root);
            }
            auto in_scope = [&](const std::string& uri) {
                if (scope_prefixes.empty()) return true;
                std::error_code ec;
                auto p = std::filesystem::absolute(uri, ec).lexically_normal().generic_string();
                if (ec) return false;
                for (const auto& pre : scope_prefixes) {
                    if (p == pre || p.rfind(pre + "/", 0) == 0) return true;
                }
                return false;
            };

            fo::core::OperationRepository batch_repo(engine.database());
            const int64_t op_batch_id = batch_repo.allocate_batch_id();
            int deleted_count = 0;
            // Safety pass (2026-12-01 three-model consensus): preview
            // by default. Only --apply acts, and even then nothing is
            // ever hard-deleted — duplicates move into a to-delete/
            // quarantine folder (Bobbi's standing rule) so every    // removal stays recoverable and journaled.
            const bool applied = apply && !dry_run;
            std::filesystem::path qdir;
            if (!to_delete_dir.empty()) qdir = to_delete_dir;
            else if (!roots.empty()) qdir = std::filesystem::path(roots[0]) / "to-delete";
            else qdir = std::filesystem::current_path() / "to-delete";
            std::set<std::string> used_qnames;
            auto unique_qdest = [&](const std::filesystem::path& fname) {
                std::error_code ec;
                auto cand = qdir / fname;
                auto key = cand.string();
                if (!used_qnames.count(key) && !std::filesystem::exists(cand, ec)) {
                    used_qnames.insert(key);
                    return cand;
                }
                auto stem = fname.stem().string();
                auto ext = fname.extension().string();
                for (int n = 1;; ++n) {
                    cand = qdir / (stem + "-" + std::to_string(n) + ext);
                    key = cand.string();
                    if (!used_qnames.count(key) && !std::filesystem::exists(cand, ec)) {
                        used_qnames.insert(key);
                        return cand;
                    }
                }
            };
            int failed_count = 0;
            int skipped_count = 0;
            int kept_count = 0;
            int scoped_groups = 0;
            // Stale-authorization guard: group membership comes from
            // the last `duplicates` run and may be obsolete by delete
            // time. Each candidate is re-hashed against the kept file
            // immediately before quarantining (the guards also run in
            // preview so the listing matches what --apply would do).
            auto recheck_hasher = fo::core::Registry<fo::core::IHasher>::instance().create("fast64");
            std::vector<std::pair<std::string, std::vector<std::string>>> results; // kept, deleted[]

            for (const auto& g : groups) {
                std::vector<fo::core::FileInfo> members;
                auto p = engine.file_repository().get_by_id(g.primary_file_id);
                if (p && in_scope(p->uri) && !fo::core::in_quarantine(p->uri)) members.push_back(*p);
                for (auto mid : g.member_ids) {
                    if (mid == g.primary_file_id) continue;
                    auto m = engine.file_repository().get_by_id(mid);
                    if (m && in_scope(m->uri) && !fo::core::in_quarantine(m->uri)) members.push_back(*m);
                }

                if (members.size() < 2) continue;
                ++scoped_groups;

                std::sort(members.begin(), members.end(), [&](const fo::core::FileInfo& a, const fo::core::FileInfo& b) {
                    // Alias rule beats every strategy: never
                    // keep a link and delete its real target
                    // (the kept path would dangle, bytes lost).
                    bool a_link = fo::core::is_link_like(a.uri);
                    bool b_link = fo::core::is_link_like(b.uri);
                    if (a_link != b_link) return b_link;
                    if (keep_strategy == "newest") return a.mtime > b.mtime;
                    if (keep_strategy == "shortest") return a.uri.length() < b.uri.length();
                    if (keep_strategy == "longest") return a.uri.length() > b.uri.length();
                    return a.mtime < b.mtime;
                });

                const auto& keep = members[0];
                kept_count++;
                std::vector<std::string> deleted_paths;
                std::string keep_hash;
                if (recheck_hasher && std::filesystem::exists(keep.uri)) {
                    keep_hash = recheck_hasher->fast64(keep.uri);
                }
                // Quarantine destinations are computed up front so the
                // intent journal can record where each file will land.
                std::vector<std::filesystem::path> qdests(members.size());
                if (applied) {
                    std::error_code qec;
                    std::filesystem::create_directories(qdir, qec);
                    for (size_t i = 1; i < members.size(); ++i) {
                        qdests[i] = unique_qdest(std::filesystem::path(members[i].uri).filename());
                    }
                }

                // Batched journaling for this group (was one
                // fsync pair per file): intent rows for every
                // candidate commit BEFORE any unlink, removals
                // run, then completions+audit commit together.
                // Crash windows reconcile via the Delete branch
                // of reconcile_pending (source present -> drop
                // intent; source gone -> completed).
                std::vector<int64_t> intent_ids(members.size(), 0);
                bool intent_ok = true; // preview needs no intents; a failed intent txn clears this
                if (applied) {
                    try {
                        fo::core::OperationRepository op_repo(engine.database());
                        engine.database().execute("BEGIN IMMEDIATE;");
                        for (size_t i = 1; i < members.size(); ++i) {
                            fo::core::OperationRecord rec;
                            rec.timestamp = std::chrono::system_clock::now();
                            rec.type = fo::core::OperationType::Delete;
                            rec.source_path = members[i].uri;
                            rec.dest_path = qdests[i].string();
                            rec.file_size = members[i].size;
                            rec.batch_id = op_batch_id;
                            rec.status = "pending";
                            intent_ids[i] = op_repo.log_operation(rec);
                        }
                        engine.database().execute("COMMIT;");
                    } catch (const std::exception& je) {
                        try { engine.database().execute("ROLLBACK;"); } catch (...) {}
                        std::cerr << "Failed to journal delete intents (" << je.what()
                                  << "); this group was not touched\n";
                        failed_count += static_cast<int>(members.size()) - 1;
                        intent_ok = false;
                    }
                    fo::core::fault_checkpoint("delete.after-intent");
                }
                std::vector<size_t> deleted_idx;
                std::vector<size_t> dropped_idx;
                if (intent_ok) {
                    for (size_t i = 1; i < members.size(); ++i) {
                        const auto& del = members[i];
                        {
                            // Read-only is an explicit user
                            // protection mark: moving it would
                            // override the mark. Refuse by name —
                            // never touch it silently.
                            std::error_code pec;
                            auto perms = std::filesystem::status(del.uri, pec).permissions();
                            if (!pec && (perms & std::filesystem::perms::owner_write) ==
                                             std::filesystem::perms::none) {
                                ++skipped_count;
                                std::cerr << "Skipped (read-only): " << del.uri << "\n";
                                dropped_idx.push_back(i);
                                continue;
                            }
                        }
                        if (keep_hash.empty() || !recheck_hasher ||
                            recheck_hasher->fast64(del.uri) != keep_hash) {
                            ++skipped_count;
                            std::cerr << "Skipped (content changed since duplicates run): "
                                      << del.uri << "\n";
                            dropped_idx.push_back(i);
                            continue;
                        }
                        if (!applied) {
                            // Preview: the guards above still ran so
                            // the listing reflects what --apply would
                            // actually do.
                            deleted_paths.push_back(del.uri);
                            deleted_count++;
                            continue;
                        }
                        // Quarantine, never hard-delete: the
                        // duplicate moves into the to-delete folder
                        // (no-replace; cross-volume falls back to a
                        // verified copy then source removal), so the
                        // bytes survive for manual recovery.
                        std::error_code rec_ec;
                        if (!fo::core::move_file_no_replace(del.uri, qdests[i], rec_ec)) {
                            ++failed_count;
                            std::cerr << "Failed to quarantine " << del.uri
                                      << ": " << rec_ec.message() << "\n";
                            dropped_idx.push_back(i);
                            continue;
                        }
                        deleted_paths.push_back(del.uri);
                        deleted_count++;
                        deleted_idx.push_back(i);
                        fo::core::fault_checkpoint("delete.after-remove");
                    }
                }
                if (applied && intent_ok) {
                    try {
                        fo::core::OperationRepository op_repo(engine.database());
                        engine.database().execute("BEGIN IMMEDIATE;");
                        for (size_t i : dropped_idx) op_repo.delete_operation(intent_ids[i]);
                        {
                            // Repository hygiene: deleted files
                            // leave the index in the same txn, or
                            // hash consumers keep reporting them.
                            std::vector<int64_t> gone_ids;
                            for (size_t i : deleted_idx) {
                                if (members[i].id != 0) {
                                    gone_ids.push_back(members[i].id);
                                } else if (auto row = engine.file_repository().get_by_path(members[i].uri)) {
                                    gone_ids.push_back(row->id);
                                }
                            }
                            if (!gone_ids.empty()) {
                                try { engine.file_repository().delete_files(gone_ids); } catch (...) {}
                            }
                        }
                        for (size_t i : deleted_idx) {
                            op_repo.set_status(intent_ids[i], "completed");
                            try {
                                fo::core::make_audit_logger(engine.database())
                                    ->log("delete", members[i].uri, qdests[i].string(), members[i].size, "");
                            } catch (const std::exception& ae) {
                                std::cerr << "Warning: audit write failed for " << members[i].uri
                                          << ": " << ae.what() << "\n";
                            }
                        }
                        engine.database().execute("COMMIT;");
                    } catch (const std::exception& je) {
                        try { engine.database().execute("ROLLBACK;"); } catch (...) {}
                        // Deletions stand; their rows stay
                        // pending and reconcile at startup.
                        std::cerr << "Warning: delete journal completion failed (" << je.what()
                                  << "); deletions stand and reconcile on next run\n";
                    }
                }
                results.push_back({keep.uri, deleted_paths});
            }

            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"dry_run\": " << (applied ? "false" : "true")
                          << ", \"strategy\": \"" << keep_strategy << "\""
                          << ", \"to_delete\": \"" << fo::core::Exporter::json_escape(qdir.string()) << "\""
                          << ", \"groups\": " << scoped_groups
                          << ", \"kept\": " << kept_count
                          << ", \"deleted\": " << deleted_count
                          << ", \"failed\": " << failed_count
                          << ", \"skipped\": " << skipped_count
                          << ", \"results\": [\n";
                for (size_t i = 0; i < results.size(); ++i) {
                    const auto& [kept_path, deleted_paths] = results[i];
                    std::cout << "    {\"kept\": \"" << fo::core::Exporter::json_escape(kept_path) << "\""
                              << ", \"deleted\": [";
                    for (size_t j = 0; j < deleted_paths.size(); ++j) {
                        std::cout << "\"" << fo::core::Exporter::json_escape(deleted_paths[j]) << "\"";
                        if (j + 1 < deleted_paths.size()) std::cout << ", ";
                    }
                    std::cout << "]}" << (i + 1 < results.size() ? "," : "") << "\n";
                }
                std::cout << "  ]\n}\n";
            } else {
                std::cout << "Found " << scoped_groups << " duplicate groups.\n";
                if (!applied) {
                    std::cout << "(Preview - no files touched. Re-run with --apply to move "
                                 "duplicates into " << qdir.string() << ")\n";
                } else {
                    std::cout << "(Quarantine - duplicates moved into " << qdir.string()
                              << "; nothing is hard-deleted)\n";
                }
                for (const auto& [kept_path, deleted_paths] : results) {
                    std::cout << "Keeping: " << kept_path << "\n";
                    for (const auto& dp : deleted_paths) {
                        std::cout << (applied ? "  Quarantined: " : "  Would quarantine: ") << dp << "\n";
                    }
                }
                std::cout << (applied ? "Quarantined " : "Would quarantine ")
                          << deleted_count << " file(s) into " << qdir.string()
                          << ". Kept " << kept_count << " files.\n";
                if (skipped_count > 0) {
                    std::cout << "Skipped " << skipped_count
                              << " file(s) whose content changed since the duplicates run.\n";
                }
                if (failed_count > 0) {
                    std::cerr << failed_count << " quarantine move(s) failed.\n";
                }
            }
            if (failed_count > 0) return 1;

        } else if (command == "rename") {
            if (rename_pattern.empty()) {
                std::cerr << "Error: --pattern argument is required for rename command.\n";
                return 1;
            }
            // Preview by default (safety standard, same as
            // organize/delete-duplicates): renames act only with
            // --apply.
            const bool applied = apply && !dry_run;

            if (rename_pattern.find("{parent}") == std::string::npos &&
                rename_pattern.find("/") == std::string::npos &&
                rename_pattern.find("\\") == std::string::npos) {
                rename_pattern = "{parent}/" + rename_pattern;
            }

            auto files = engine.scan(roots, exts, follow_symlinks, prune);
            // Never rename our own live database files (see organize).
            {
                const auto db_abs = std::filesystem::absolute(engine.database().db_path());
                auto is_own_db = [&](const std::string& uri) {
                    std::error_code ec;
                    auto p = std::filesystem::absolute(uri, ec);
                    if (ec) return false;
                    return p == db_abs || p == db_abs.string() + "-wal" ||
                           p == db_abs.string() + "-shm" || p == db_abs.string() + "-journal";
                };
                files.erase(std::remove_if(files.begin(), files.end(),
                                           [&](const fo::core::FileInfo& fi) { return is_own_db(fi.uri); }),
                            files.end());
            }
            if (auto bad = fo::core::RuleEngine::validate_template(rename_pattern)) {
                std::cerr << "Invalid rename pattern \"" << rename_pattern << "\": " << *bad << "\n";
                return 2;
            }
            fo::core::RuleEngine rule_engine;
            rule_engine.add_rule({"rename_rule", "", rename_pattern});

            std::vector<std::pair<std::string, std::string>> renames;
            fo::core::OperationRepository batch_repo(engine.database());
            const int64_t op_batch_id = batch_repo.allocate_batch_id();
            auto journal_hasher = fo::core::Registry<fo::core::IHasher>::instance().create("fast64");
            int failed_renames = 0;

            struct RenamePlan {
                const fo::core::FileInfo* f;
                std::filesystem::path new_path;
                int64_t intent_id = 0;
                fo::core::OperationRecord rec;
            };
            auto make_rename_plan = [&](const fo::core::FileInfo& f) -> std::optional<RenamePlan> {
                std::vector<std::string> tags;
                if (f.id != 0) {
                    auto tag_pairs = engine.file_repository().get_tags(f.id);
                    for (const auto& p : tag_pairs) tags.push_back(p.first);
                }
                auto new_path_opt = rule_engine.apply_rules(f, tags);
                if (!new_path_opt || new_path_opt->string() == f.uri) return std::nullopt;
                if (destination_string_is_unsafe(new_path_opt->string())) {
                    ++failed_renames;
                    std::cerr << "Failed to rename " << f.uri
                              << ": unsafe destination name in " << *new_path_opt << "\n";
                    return std::nullopt;
                }
                auto new_path = *new_path_opt;
                // Absolute destination for the journal, as in organize.
                if (new_path.is_relative()) {
                    std::error_code aec;
                    auto abs_path = std::filesystem::absolute(new_path, aec);
                    if (!aec) new_path = abs_path;
                }
                if (destination_name_is_unsafe(new_path)) {
                    ++failed_renames;
                    std::cerr << "Failed to rename " << f.uri
                              << ": unsafe destination name " << new_path.filename() << "\n";
                    return std::nullopt;
                }
                if (applied && std::filesystem::exists(new_path)) {
                    ++failed_renames;
                    std::cerr << "Failed to rename " << f.uri
                              << ": destination exists: " << new_path.string() << "\n";
                    return std::nullopt;
                }
                RenamePlan p;
                p.f = &f;
                p.new_path = new_path;
                if (journal_hasher && f.size <= static_cast<std::uintmax_t>(journal_hash_limit_mb) * 1024 * 1024) {
                    try { p.rec.file_hash = journal_hasher->fast64(f.uri); } catch (...) {}
                }
                p.rec.timestamp = std::chrono::system_clock::now();
                p.rec.type = fo::core::OperationType::Rename;
                p.rec.source_path = std::filesystem::path(f.uri).is_relative()
                    ? std::filesystem::absolute(f.uri).string() : f.uri;
                p.rec.dest_path = new_path.string();
                p.rec.file_size = f.size;
                p.rec.batch_id = op_batch_id;
                p.rec.status = "pending";
                return p;
            };

            if (!applied) {
                for (const auto& f : files) {
                    if (auto p = make_rename_plan(f)) renames.push_back({f.uri, p->new_path.string()});
                }
            } else {
                // Chunked like organize (v6.5.109): one intent
                // transaction per 128-file chunk commits BEFORE
                // its renames; completions+audit follow in a
                // second transaction. Crash windows reconcile
                // exactly as organize's do.
                fo::core::OperationRepository op_repo(engine.database());
                constexpr size_t kChunk = 128;
                for (size_t base = 0; base < files.size(); base += kChunk) {
                    std::vector<RenamePlan> plans;
                    size_t chunk_end = std::min(base + kChunk, files.size());
                    for (size_t i = base; i < chunk_end; ++i) {
                        if (auto p = make_rename_plan(files[i])) plans.push_back(std::move(*p));
                    }
                    if (plans.empty()) continue;
                    try {
                        engine.database().execute("BEGIN IMMEDIATE;");
                        for (auto& p : plans) p.intent_id = op_repo.log_operation(p.rec);
                        engine.database().execute("COMMIT;");
                    } catch (const std::exception& je) {
                        try { engine.database().execute("ROLLBACK;"); } catch (...) {}
                        for (auto& p : plans) {
                            ++failed_renames;
                            std::cerr << "Failed to rename " << p.f->uri
                                      << ": journal intent write failed (" << je.what()
                                      << "); rename not attempted\n";
                        }
                        continue;
                    }
                    fo::core::fault_checkpoint("organize.after-intent");
                    std::vector<RenamePlan*> done;
                    for (auto& p : plans) {
                        std::error_code ren_ec;
                        if (!fo::core::rename_no_replace(p.f->uri, p.new_path, ren_ec)) {
                            ++failed_renames;
                            std::cerr << "Failed to rename " << p.f->uri << ": " << ren_ec.message() << "\n";
                            try { op_repo.delete_operation(p.intent_id); } catch (...) {}
                            continue;
                        }
                        fo::core::fault_checkpoint("organize.after-rename");
                        renames.push_back({p.f->uri, p.new_path.string()});
                        if (journal_hasher && p.f->size <= static_cast<std::uintmax_t>(journal_hash_limit_mb) * 1024 * 1024) {
                            try { p.rec.file_hash = journal_hasher->fast64(p.new_path); } catch (...) {}
                        }
                        {
                            std::error_code mec;
                            auto mt = std::filesystem::last_write_time(p.new_path, mec);
                            if (!mec) p.rec.dest_mtime = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::clock_cast<std::chrono::system_clock>(mt).time_since_epoch()).count();
                        }
                        p.rec.dest_file_id = fo::core::OperationRepository::file_identity(p.new_path);
                        done.push_back(&p);
                    }
                    try {
                        engine.database().execute("BEGIN IMMEDIATE;");
                        for (auto* p : done) {
                            op_repo.complete_operation(p->intent_id, p->rec);
                            if (p->f->id != 0) {
                                try { engine.file_repository().update_path(p->f->id, p->new_path); } catch (...) {}
                            }
                            try {
                                fo::core::make_audit_logger(engine.database())
                                    ->log("rename", p->f->uri, p->new_path.string(), p->f->size, "");
                            } catch (const std::exception& ae) {
                                std::cerr << "Warning: audit write failed for " << p->f->uri
                                          << ": " << ae.what() << "\n";
                            }
                        }
                        engine.database().execute("COMMIT;");
                    } catch (const std::exception& je) {
                        try { engine.database().execute("ROLLBACK;"); } catch (...) {}
                        std::cerr << "Warning: journal completion failed (" << je.what()
                                  << "); renames stand and reconcile on next run\n";
                    }
                    fo::core::fault_checkpoint("organize.after-complete");
                }
            }

            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"dry_run\": " << (applied ? "false" : "true")
                          << ", \"pattern\": \"" << fo::core::Exporter::json_escape(rename_pattern) << "\""
                          << ", \"total_files\": " << files.size()
                          << ", \"renamed\": " << (applied ? static_cast<int>(renames.size()) : 0)
                          << ", \"failed\": " << failed_renames
                          << ", \"renames\": [\n";
                for (size_t i = 0; i < renames.size(); ++i) {
                    std::cout << "    {\"source\": \"" << fo::core::Exporter::json_escape(renames[i].first) << "\""
                              << ", \"dest\": \"" << fo::core::Exporter::json_escape(renames[i].second) << "\"}"
                              << (i + 1 < renames.size() ? "," : "") << "\n";
                }
                std::cout << "  ]\n}\n";
            } else {
                std::cout << "Renaming " << files.size() << " files using pattern: " << rename_pattern << "\n";
                if (!applied) std::cout << "(Preview - no files renamed; pass --apply to rename)\n";
                for (const auto& r : renames) {
                    std::cout << r.first << " -> " << r.second << "\n";
                }
                if (failed_renames > 0) {
                    std::cerr << failed_renames << " rename(s) failed; "
                              << renames.size() << " succeeded.\n";
                }
            }
            if (failed_renames > 0) return 1;

        } else if (command == "stats") {
            auto files = engine.scan(roots, exts, follow_symlinks, prune);
            apply_filters(files);

            // Compute statistics
            std::uintmax_t total_size = 0;
            int dir_count = 0, file_count = 0;
            std::map<std::string, int> ext_counts;
            std::map<std::string, std::uintmax_t> ext_sizes;
            // Size buckets: 0-1KB, 1KB-1MB, 1MB-100MB, 100MB-1GB, 1GB+
            int buckets[5] = {0, 0, 0, 0, 0};
            const char* bucket_names[] = {"0-1KB", "1KB-1MB", "1MB-100MB", "100MB-1GB", "1GB+"};
            std::chrono::file_clock::time_point oldest_time = std::chrono::file_clock::time_point::max();
            std::chrono::file_clock::time_point newest_time = std::chrono::file_clock::time_point::min();
            std::string oldest_file, newest_file;

            for (const auto& f : files) {
                if (f.is_dir) { dir_count++; continue; }
                file_count++;
                total_size += f.size;

                // Extension
                auto dot = f.uri.find_last_of('.');
                auto slash = f.uri.find_last_of("/\\");
                std::string ext = (dot != std::string::npos && (slash == std::string::npos || dot > slash))
                    ? f.uri.substr(dot) : "(none)";
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                ext_counts[ext]++;
                ext_sizes[ext] += f.size;

                // Size buckets
                if (f.size < 1024ULL) buckets[0]++;
                else if (f.size < 1024ULL * 1024) buckets[1]++;
                else if (f.size < 100ULL * 1024 * 1024) buckets[2]++;
                else if (f.size < 1024ULL * 1024 * 1024) buckets[3]++;
                else buckets[4]++;

                // Oldest/newest
                if (f.mtime < oldest_time) { oldest_time = f.mtime; oldest_file = f.uri; }
                if (f.mtime > newest_time) { newest_time = f.mtime; newest_file = f.uri; }
            }

            if (format == "json") {
                std::cout << "{\n"
                          << "  \"schema_version\": 2,\n"
                          << "  \"total_files\": " << file_count << ",\n"
                          << "  \"total_directories\": " << dir_count << ",\n"
                          << "  \"total_size\": " << total_size << ",\n"
                          << "  \"total_size_human\": \"" << format_human_size(total_size) << "\",\n";

                // Extensions
                std::vector<std::pair<std::string, int>> sorted_exts(ext_counts.begin(), ext_counts.end());
                std::sort(sorted_exts.begin(), sorted_exts.end(), [](auto& a, auto& b) { return a.second > b.second; });
                std::cout << "  \"extensions\": [\n";
                int ext_limit = std::min(static_cast<int>(sorted_exts.size()), 20);
                for (int i = 0; i < ext_limit; ++i) {
                    std::cout << "    {\"ext\": \"" << fo::core::Exporter::json_escape(sorted_exts[i].first)
                              << "\", \"count\": " << sorted_exts[i].second
                              << ", \"size\": " << ext_sizes[sorted_exts[i].first] << "}"
                              << (i + 1 < ext_limit ? "," : "") << "\n";
                }
                std::cout << "  ],\n";

                // Buckets
                std::cout << "  \"size_distribution\": {\n";
                for (int i = 0; i < 5; ++i) {
                    std::cout << "    \"" << bucket_names[i] << "\": " << buckets[i]
                              << (i < 4 ? "," : "") << "\n";
                }
                std::cout << "  }\n}\n";
            } else {
                std::cout << "File Statistics\n" << std::string(50, '=') << "\n\n";
                std::cout << "  Files:       " << file_count << "\n";
                std::cout << "  Directories: " << dir_count << "\n";
                std::cout << "  Total Size:  " << format_human_size(total_size) << "\n\n";

                if (!oldest_file.empty()) {
                    std::cout << "  Oldest: " << oldest_file << "\n";
                    std::cout << "  Newest: " << newest_file << "\n\n";
                }

                // Extension breakdown
                std::vector<std::pair<std::string, int>> sorted_exts(ext_counts.begin(), ext_counts.end());
                std::sort(sorted_exts.begin(), sorted_exts.end(), [](auto& a, auto& b) { return a.second > b.second; });
                std::cout << "Extension Breakdown (top 20)\n" << std::string(50, '-') << "\n";
                int ext_limit = std::min(static_cast<int>(sorted_exts.size()), 20);
                for (int i = 0; i < ext_limit; ++i) {
                    std::cout << "  " << std::setw(10) << std::left << sorted_exts[i].first
                              << " " << std::setw(6) << std::right << sorted_exts[i].second << " files"
                              << "  (" << format_human_size(ext_sizes[sorted_exts[i].first]) << ")\n";
                }

                // Size distribution
                std::cout << "\nSize Distribution\n" << std::string(50, '-') << "\n";
                for (int i = 0; i < 5; ++i) {
                    std::cout << "  " << std::setw(12) << std::left << bucket_names[i]
                              << " " << std::setw(6) << std::right << buckets[i] << " files\n";
                }
            }

        } else if (command == "export") {
            // Scan and find duplicates to get data for export
            auto files = engine.scan(roots, exts, follow_symlinks, prune);
            auto groups = engine.find_duplicates(files);
            auto stats = fo::core::Exporter::compute_stats(files, groups);

            // Determine format (unknown formats are a usage error,
            // not a silent JSON fallback)
            fo::core::ExportFormat exp_format = fo::core::ExportFormat::JSON;
            if (format == "csv") exp_format = fo::core::ExportFormat::CSV;
            else if (format == "html") exp_format = fo::core::ExportFormat::HTML;
            else if (format != "json" && !format.empty()) {
                std::cerr << "Unknown export format: " << format << " (use json, csv, or html)\n";
                return 2;
            }

            if (output_path.empty()) {
                // Output to stdout
                if (exp_format == fo::core::ExportFormat::JSON) {
                    fo::core::Exporter::to_json(std::cout, files, groups, stats);
                } else if (exp_format == fo::core::ExportFormat::CSV) {
                    fo::core::Exporter::to_csv(std::cout, files);
                } else if (exp_format == fo::core::ExportFormat::HTML) {
                    fo::core::Exporter::to_html(std::cout, files, groups, stats, include_thumbnails);
                }
            } else {
                // Output to file
                if (fo::core::Exporter::export_to_file(output_path, files, groups, stats, exp_format, include_thumbnails)) {
                    std::cout << "Exported to " << output_path << "\n";
                } else {
                    std::cerr << "Failed to export to " << output_path << "\n";
                    return 1;
                }
            }

        } else if (command == "undo") {
            fo::core::OperationRepository op_repo(engine.database());

            // `fo undo --dismiss`: acknowledge the newest batch
            // (e.g. an irreversible delete batch) without reversing
            // it, so older batches become undoable again.
            // `fo undo --restore`: reverse the newest batch even when
            // it quarantined files — delete-duplicates never
            // hard-deletes, so the bytes sit in to-delete/ and go
            // back to their original paths (identity-verified,
            // no-replace) instead of being refused.
            bool dismiss = false;
            bool restore = false;
            for (const auto& a : args) {
                if (a == "--dismiss") dismiss = true;
                if (a == "--restore") restore = true;
            }
            if (dismiss) {
                int n = op_repo.dismiss_newest_batch();
                if (format == "json") {
                    std::cout << "{\"schema_version\": 2, \"success\": true, \"dismissed\": " << n << "}\n";
                } else if (n > 0) {
                    std::cout << "Dismissed the last operation batch (" << n
                              << " record(s) marked acknowledged; nothing was restored).\n";
                } else {
                    std::cout << "Nothing to dismiss.\n";
                }
                return 0;
            }

            // Undo restores the most recent command's whole batch
            // (one rename/organize invocation = one undo), not just
            // its newest file. --restore extends that to delete
            // batches (quarantine -> original path).
            auto outcome = restore ? op_repo.restore_last_batch()
                                   : op_repo.undo_last_batch();
            const auto& undone = outcome.undone;

            // Re-point the file index at the restored paths so
            // hash consumers never answer with pre-move (or
            // post-move, after undo) locations.
            for (const auto& rec : undone) {
                try {
                    if (auto row = engine.file_repository().get_by_path(rec.dest_path)) {
                        engine.file_repository().update_path(row->id, rec.source_path);
                    }
                } catch (...) {}
            }

            auto type_name = [](fo::core::OperationType t) {
                switch (t) {
                    case fo::core::OperationType::Move: return "move";
                    case fo::core::OperationType::Copy: return "copy";
                    case fo::core::OperationType::Rename: return "rename";
                    case fo::core::OperationType::Delete: return "delete";
                }
                return "unknown";
            };

            if (outcome.refused_delete_batch) {
                std::string msg = "The last operation quarantined " +
                    std::to_string(outcome.delete_batch_records) +
                    " file(s) into the to-delete folder. This batch cannot be undone "
                    "through a plain undo, but nothing is lost: run `fo undo --restore` "
                    "to put the files back on their original paths, or `fo undo --dismiss` "
                    "to acknowledge the batch and make older operations undoable again.";
                if (format == "json") {
                    std::cout << "{\"schema_version\": 2, \"success\": false, \"message\": \"" << msg << "\"}\n";
                } else {
                    std::cerr << "Error: " << msg << "\n";
                }
                return 1;
            }

            if (format == "json") {
                if (!undone.empty()) {
                    std::cout << "{\"schema_version\": 2, \"success\": true"
                              << ", \"message\": \"Restored " << undone.size()
                              << " operation(s)\""
                              << ", \"count\": " << undone.size()
                              << ", \"type\": \"" << type_name(undone[0].type) << "\""
                              << ", \"source\": \"" << fo::core::Exporter::json_escape(undone[0].source_path) << "\""
                              << ", \"dest\": \"" << fo::core::Exporter::json_escape(undone[0].dest_path) << "\""
                              << ", \"operations\": [";
                    for (size_t i = 0; i < undone.size(); ++i) {
                        if (i) std::cout << ", ";
                        std::cout << "{\"type\": \"" << type_name(undone[i].type) << "\""
                                  << ", \"source\": \"" << fo::core::Exporter::json_escape(undone[i].source_path) << "\""
                                  << ", \"dest\": \"" << fo::core::Exporter::json_escape(undone[i].dest_path) << "\"}";
                    }
                    std::cout << "], \"skipped\": [";
                    for (size_t i = 0; i < outcome.skipped.size(); ++i) {
                        if (i) std::cout << ", ";
                        std::cout << "{\"dest\": \"" << fo::core::Exporter::json_escape(outcome.skipped[i].first.dest_path)
                                  << "\", \"reason\": \"" << fo::core::Exporter::json_escape(outcome.skipped[i].second) << "\"}";
                    }
                    std::cout << "]}\n";
                } else {
                    // Name every skipped record and its reason:
                    // a generic "nothing to undo" hid refused
                    // records (changed files, recreated sources)
                    // from scripts and the dashboard.
                    std::cout << "{\"schema_version\": 2, \"success\": false, \"message\": \"No operations to undo\""
                              << ", \"skipped\": [";
                    for (size_t i = 0; i < outcome.skipped.size(); ++i) {
                        if (i) std::cout << ", ";
                        std::cout << "{\"dest\": \"" << fo::core::Exporter::json_escape(outcome.skipped[i].first.dest_path)
                                  << "\", \"reason\": \"" << fo::core::Exporter::json_escape(outcome.skipped[i].second) << "\"}";
                    }
                    std::cout << "]}\n";
                }
            } else if (!undone.empty() || !outcome.skipped.empty()) {
                for (const auto& rec : undone) {
                    std::cout << "Undone: ";
                    switch (rec.type) {
                        case fo::core::OperationType::Move:
                            std::cout << "move " << rec.dest_path << " -> " << rec.source_path;
                            break;
                        case fo::core::OperationType::Copy:
                            std::cout << "copy (deleted " << rec.dest_path << ")";
                            break;
                        case fo::core::OperationType::Rename:
                            std::cout << "rename " << rec.dest_path << " -> " << rec.source_path;
                            break;
                        case fo::core::OperationType::Delete:
                            std::cout << "restore " << rec.source_path
                                      << " (from quarantine: " << rec.dest_path << ")";
                            break;
                    }
                    std::cout << "\n";
                }
                if (undone.size() > 1) {
                    std::cout << "Undone " << undone.size() << " operations (last command batch).\n";
                }
                for (const auto& [rec, reason] : outcome.skipped) {
                    std::cout << "Skipped: " << rec.dest_path << " (" << reason << ")\n";
                }
                if (outcome.skipped_batches > 0) {
                    std::cout << "Note: " << outcome.skipped_batches
                              << " newer batch(es) could not be restored and were skipped.\n";
                }
                // Skipped-only still exits 0: undo is a reported
                // best-effort (the pre-batch contract), and every
                // skip above names its reason.
            } else {
                std::cout << "No operations to undo.\n";
            }

        } else if (command == "audit") {
            // ─── Forensic Audit Ledger (persistent, Migration 5 table) ──
            int limit = 50;
            for (const auto& a : args) {
                if (a.rfind("--limit=", 0) == 0) {
                    try { limit = std::stoi(a.substr(8)); } catch (...) {
                        std::cerr << "Invalid --limit value: " << a << "\n";
                        return 2;
                    }
                    if (limit < 1 || limit > 1000) {
                        std::cerr << "--limit must be between 1 and 1000\n";
                        return 2;
                    }
                }
            }
            auto audit = fo::core::make_audit_logger(engine.database());
            auto entries = audit->get_history(limit);
            bool verified = audit->verify_ledger();
            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"verified\": " << (verified ? "true" : "false")
                          << ", \"count\": " << entries.size() << ", \"entries\": [";
                for (size_t i = 0; i < entries.size(); ++i) {
                    const auto& e = entries[i];
                    if (i) std::cout << ",";
                    std::cout << "{\"id\": " << e.id
                              << ", \"timestamp\": " << e.timestamp
                              << ", \"operation\": \"" << fo::core::Exporter::json_escape(e.operation) << "\""
                              << ", \"source\": \"" << fo::core::Exporter::json_escape(e.src.string()) << "\""
                              << ", \"dest\": \"" << fo::core::Exporter::json_escape(e.dst.string()) << "\""
                              << ", \"size\": " << e.size
                              << ", \"checksum\": \"" << fo::core::Exporter::json_escape(e.checksum) << "\""
                              << ", \"user\": \"" << fo::core::Exporter::json_escape(e.user) << "\""
                              << ", \"hash\": \"" << fo::core::Exporter::json_escape(e.hash) << "\"}";
                }
                std::cout << "]}";
            } else if (entries.empty()) {
                std::cout << "Audit ledger is empty (no audited operations recorded yet).\n";
                std::cout << "Ledger verification: " << (verified ? "OK" : "FAILED") << "\n";
            } else {
                std::cout << "Forensic Audit Ledger (most recent first):\n";
                for (const auto& e : entries) {
                    std::cout << "  #" << e.id << " " << e.operation << " " << e.src.string();
                    if (!e.dst.empty()) std::cout << " -> " << e.dst.string();
                    std::cout << " (" << e.size << " bytes)\n";
                }
                std::cout << "Ledger verification: " << (verified ? "OK" : "FAILED") << "\n";
            }

        } else if (command == "history") {
            fo::core::OperationRepository op_repo(engine.database());
            auto ops = op_repo.get_all(50);

            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"items\": [\n";
                for (size_t i = 0; i < ops.size(); ++i) {
                    const auto& op = ops[i];
                    auto t = std::chrono::system_clock::to_time_t(op.timestamp);
                    std::string type_str;
                    switch (op.type) {
                        case fo::core::OperationType::Move: type_str = "move"; break;
                        case fo::core::OperationType::Copy: type_str = "copy"; break;
                        case fo::core::OperationType::Rename: type_str = "rename"; break;
                        case fo::core::OperationType::Delete: type_str = "delete"; break;
                    }
                    std::ostringstream ts;
#ifdef _WIN32
                    std::tm tm_buf;
                    localtime_s(&tm_buf, &t);
                    ts << std::put_time(&tm_buf, "%Y-%m-%dT%H:%M:%S");
#else
                    { std::tm tm_s{}; localtime_s(&tm_s, &t); ts << std::put_time(&tm_s, "%Y-%m-%dT%H:%M:%S"); }
#endif
                    std::cout << "  {\"id\": " << op.id
                              << ", \"type\": \"" << type_str << "\""
                              << ", \"source\": \"" << fo::core::Exporter::json_escape(op.source_path) << "\""
                              << ", \"dest\": \"" << fo::core::Exporter::json_escape(op.dest_path) << "\""
                              << ", \"timestamp\": \"" << ts.str() << "\""
                              << ", \"status\": \"" << op.status << "\""
                              << ", \"undone\": " << (op.undone ? "true" : "false")
                              << "}" << (i + 1 < ops.size() ? "," : "") << "\n";
                }
                std::cout << "]}\n";
            } else if (ops.empty()) {
                std::cout << "No operation history.\n";
            } else {
                std::cout << "Operation History (most recent first):\n";
                std::cout << std::string(80, '-') << "\n";
                for (const auto& op : ops) {
                    auto t = std::chrono::system_clock::to_time_t(op.timestamp);
                    std::string type_str;
                    switch (op.type) {
                        case fo::core::OperationType::Move: type_str = "MOVE"; break;
                        case fo::core::OperationType::Copy: type_str = "COPY"; break;
                        case fo::core::OperationType::Rename: type_str = "RENAME"; break;
                        case fo::core::OperationType::Delete: type_str = "DELETE"; break;
                    }
#ifdef _WIN32
                    std::tm tm_buf2;
                    localtime_s(&tm_buf2, &t);
                    std::cout << std::put_time(&tm_buf2, "%Y-%m-%d %H:%M:%S") << " "
#else
                    { std::tm tm_s{}; localtime_s(&tm_s, &t); std::cout << std::put_time(&tm_s, "%Y-%m-%d %H:%M:%S") << " "
#endif
                              << std::setw(8) << type_str << " "
                              << (op.undone ? "[UNDONE] " : "")
                              << op.source_path;
                    if (!op.dest_path.empty()) {
                        std::cout << " -> " << op.dest_path;
                    }
                    std::cout << "\n";
                }
            }

        } else if (command == "ignore") {
            if (roots.empty()) {
                // List all ignore rules
                auto rules = engine.ignore_repository().get_all();
                if (format == "json") {
                    std::cout << "{\"schema_version\": 2, \"items\": [\n";
                    for (size_t i = 0; i < rules.size(); ++i) {
                        std::cout << "  {\"id\": " << rules[i].id
                                  << ", \"pattern\": \"" << fo::core::Exporter::json_escape(rules[i].pattern) << "\""
                                  << ", \"reason\": \"" << fo::core::Exporter::json_escape(rules[i].reason) << "\"}"
                                  << (i + 1 < rules.size() ? "," : "") << "\n";
                    }
                    std::cout << "]}\n";
                } else {
                    if (rules.empty()) {
                        std::cout << "No ignore rules configured.\n";
                    } else {
                        std::cout << "Ignore rules (" << rules.size() << "):\n";
                        for (const auto& r : rules) {
                            std::cout << "  " << r.pattern;
                            if (!r.reason.empty()) std::cout << "  (" << r.reason << ")";
                            std::cout << "\n";
                        }
                    }
                }
            } else {
                std::string sub = roots[0].string();
                if (sub == "add" && roots.size() >= 2) {
                    std::string pattern = roots[1].string();
                    std::string reason = roots.size() >= 3 ? roots[2].string() : "";
                    if (!engine.ignore_repository().add(pattern, reason)) {
                        std::cerr << "Ignore rule already exists: " << pattern << "\n";
                        return 1;
                    }
                    std::cout << "Added ignore rule: " << pattern << "\n";
                } else if (sub == "remove" && roots.size() >= 2) {
                    std::string pattern = roots[1].string();
                    if (!engine.ignore_repository().remove(pattern)) {
                        std::cerr << "No ignore rule matches: " << pattern << "\n";
                        return 1;
                    }
                    std::cout << "Removed ignore rule: " << pattern << "\n";
                } else if (sub == "list") {
                    auto rules = engine.ignore_repository().get_all();
                    if (rules.empty()) {
                        std::cout << "No ignore rules configured.\n";
                    } else {
                        for (const auto& r : rules) {
                            std::cout << r.pattern;
                            if (!r.reason.empty()) std::cout << "  # " << r.reason;
                            std::cout << "\n";
                        }
                    }
                } else {
                    std::cerr << "Usage: fo ignore [add|remove|list] [pattern] [reason]\n";
                    return 1;
                }
            }

        } else if (command == "convert") {
            // ─── Convert Command ─────────────────────────────────────────────
            // Usage: fo_cli convert <input> [--to=<format>] [--output=<path>] [--quality=<N>]
            // Wraps FFmpeg/ImageMagick/Pandoc/Ghostscript/Calibre backends.
            if (paths.empty()) {
                std::cerr << "Usage: fo convert <input-file> --to=<format> [--output=<path>]\n";
                return 1;
            }

            std::string target_format;
            std::string requested_output_path;
            int quality = -1;

            for (auto& a : args) {
                if (a.rfind("--to=", 0) == 0) target_format = a.substr(5);
                else if (a.rfind("--output=", 0) == 0) requested_output_path = a.substr(9);
                else if (a.rfind("--quality=", 0) == 0) {
                    auto qv = parse_int_strict(a.substr(10));
                    if (!qv) { std::cerr << "Invalid --quality value: " << a.substr(10) << " (expected a number)\n"; return 2; }
                    quality = *qv;
                }
            }

            if (target_format.empty()) {
                std::cerr << "Error: --to=<format> is required (e.g., --to=mp4, --to=png, --to=pdf)\n";
                return 1;
            }

            // The backend command is built as a shell string; a
            // double quote in --output would break out of the
            // quoted argument under cmd.exe. Windows filenames
            // cannot contain quotes, so one here is never legit.
            if (requested_output_path.find('"') != std::string::npos) {
                std::cerr << "Invalid --output path (contains a double quote; refusing to build a shell command): "
                          << requested_output_path << "\n";
                return 2;
            }

            int failed_conversions = 0;
            for (auto& input_file : paths) {
                std::filesystem::path inp(input_file);
                std::filesystem::path outp;
                if (!requested_output_path.empty()) {
                    outp = requested_output_path;
                } else {
                    outp = inp;
                    outp.replace_extension("." + target_format);
                }

                std::string ext_lower = target_format;
                std::transform(ext_lower.begin(), ext_lower.end(), ext_lower.begin(), ::tolower);

                // Never silently overwrite an existing output
                // (the house rule for vault/organize/rename);
                // ffmpeg's -y made convert the exception.
                if (std::filesystem::exists(outp)) {
                    ++failed_conversions;
                    std::cerr << "Conversion failed for: " << inp.string()
                              << " (output already exists: " << outp.string() << ")\n";
                    continue;
                }

                std::string cmd;
                if (ext_lower == "mp4" || ext_lower == "webm" || ext_lower == "mkv" ||
                    ext_lower == "avi" || ext_lower == "mov" || ext_lower == "mp3" ||
                    ext_lower == "flac" || ext_lower == "wav" || ext_lower == "ogg" ||
                    ext_lower == "aac" || ext_lower == "gif") {
                    cmd = "ffmpeg -i \"" + inp.string() + "\"";
                    if (quality >= 0) cmd += " -crf " + std::to_string(quality);
                    cmd += " \"" + outp.string() + "\"";
                } else if (ext_lower == "png" || ext_lower == "jpg" || ext_lower == "jpeg" ||
                           ext_lower == "bmp" || ext_lower == "tiff" || ext_lower == "webp" ||
                           ext_lower == "ico" || ext_lower == "svg") {
                    cmd = "magick \"" + inp.string() + "\"";
                    if (quality >= 0) cmd += " -quality " + std::to_string(quality);
                    cmd += " \"" + outp.string() + "\"";
                } else if (ext_lower == "pdf" || ext_lower == "docx" || ext_lower == "html" ||
                           ext_lower == "md" || ext_lower == "rst" || ext_lower == "rtf" ||
                           ext_lower == "epub" || ext_lower == "odt" || ext_lower == "tex" ||
                           ext_lower == "pptx") {
                    cmd = "pandoc \"" + inp.string() + "\" -o \"" + outp.string() + "\"";
                } else {
                    std::cerr << "Unknown format: " << target_format << "\n";
                    return 1;
                }

                if (verbose) std::cerr << "[convert] " << cmd << "\n";
                int rc = std::system(cmd.c_str());
                if (rc == 0) {
                    std::cout << inp.string() << " -> " << outp.string() << " [OK]\n";
                } else {
                    ++failed_conversions;
                    std::cerr << "Conversion failed for: " << inp.string()
                              << " (exit code " << rc << ")\n";
                }
            }
            if (failed_conversions > 0) {
                std::cerr << "Error: failed to convert " << failed_conversions << " of "
                          << paths.size() << " file(s).\n";
                return 1;
            }

        } else if (command == "search") {
            // ─── Search Command ──────────────────────────────────────────────
            // Routed through SearchEngine with proper SearchOptions.
            // Usage: fo_cli search <query> [paths...] [--content] [--regex] [--case-sensitive]
            //        [--wildcard] [--whole-word] [--invert] [--max-results=<N>]
            //        [--ext=<.txt,.log>] [--min-size=<N>] [--max-size=<N>]
            //        [--no-recursive]
            if (pargs.size() < 2) {
                std::cerr << "Usage: fo search <query> [path...] [--content] [--regex] [--case-sensitive]\n"
                             "              [--wildcard] [--whole-word] [--invert] [--max-results=<N>]\n"
                             "              [--ext=<.txt,.log>] [--min-size=<N>] [--max-size=<N>]\n"
                             "              [--no-recursive]\n";
                return 1;
            }

            std::string query = pargs[1];
            bool search_content = false;
            bool use_regex = false;
            bool use_wildcard = false;
            bool case_sensitive = false;
            bool whole_word = false;
            bool invert_match = false;
            int max_results = 0;

            std::vector<std::string> search_paths;
            // Scan every arg for flags, not just those after the
            // query slot: `search --content needle <dir>` used to
            // miss --content entirely and degrade to filename search.
            for (size_t i = 1; i < args.size(); ++i) {
                auto& a = args[i];
                if (a == "--content") search_content = true;
                else if (a == "--regex") use_regex = true;
                else if (a == "--wildcard") use_wildcard = true;
                else if (a == "--case-sensitive") case_sensitive = true;
                else if (a == "--whole-word") whole_word = true;
                else if (a == "--invert") invert_match = true;
                else if (a.rfind("--max-results=", 0) == 0) {
                    auto mv = parse_int_strict(a.substr(14));
                    if (!mv) { std::cerr << "Invalid --max-results value: " << a.substr(14) << " (expected a number)\n"; return 2; }
                    max_results = *mv;
                }
            }
            for (size_t i = 2; i < pargs.size(); ++i) search_paths.push_back(pargs[i]);
            {
                // Search validates its own roots (the generic path
                // guard exempts it: the first positional is a query).
                size_t existing = 0;
                for (const auto& sp : search_paths) {
                    std::error_code ec;
                    if (std::filesystem::exists(sp, ec)) ++existing;
                    else std::cerr << "Warning: path does not exist: " << sp << "\n";
                }
                if (!search_paths.empty() && existing == 0) {
                    std::cerr << "Error: no existing paths to search.\n";
                    return 1;
                }
            }
            if (search_paths.empty()) search_paths.push_back(".");

            fo::core::SearchOptions opts;
            opts.query = query;
            opts.case_sensitive = case_sensitive;
            opts.whole_word = whole_word;
            opts.invert_match = invert_match;
            opts.max_results = max_results;
            opts.recursive = !no_recursive;

            if (use_regex) {
                opts.match_mode = fo::core::SearchOptions::MatchMode::Regex;
            } else if (use_wildcard) {
                opts.match_mode = fo::core::SearchOptions::MatchMode::Wildcard;
            } else {
                opts.match_mode = fo::core::SearchOptions::MatchMode::Literal;
            }

            // Extension filter
            if (!exts.empty()) {
                for (const auto& e : exts) {
                    std::string clean = e;
                    if (!clean.empty() && clean[0] == '.') clean = clean.substr(1);
                    opts.include_extensions.push_back(clean);
                }
            }

            // Size filter
            if (min_size > 0 || max_size < std::numeric_limits<std::uintmax_t>::max()) {
                opts.size_filter.enabled = true;
                opts.size_filter.min_bytes = min_size;
                opts.size_filter.max_bytes = max_size;
            }

            // Content search
            if (search_content) {
                opts.search_content = true;
                opts.content_query = query;
                opts.content_match_mode = opts.match_mode;
                opts.content_case_sensitive = case_sensitive;
                opts.content_whole_word = whole_word;
                // When content search is active, match all filenames so content
                // matching drives the results (filename acts as an additional
                // filter only if the user didn't explicitly set --content).
                opts.query = "";
            }

            // Search roots
            for (const auto& sp : search_paths) {
                opts.search_roots.emplace_back(sp);
            }

            auto results = engine.search_engine().search(opts);

            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"items\": [\n";
                for (size_t i = 0; i < results.size(); ++i) {
                    const auto& r = results[i];
                    std::cout << "  {\"path\": \"" << fo::core::Exporter::json_escape(r.path.string())
                              << "\", \"size\": " << r.size;
                    if (r.match_count > 0) {
                        std::cout << ", \"content_matches\": " << r.match_count;
                    }
                    std::cout << "}";
                    if (i + 1 < results.size()) std::cout << ",";
                    std::cout << "\n";
                }
                std::cout << "]}\n";
            } else {
                for (const auto& r : results) {
                    std::cout << r.path.string();
                    if (r.match_count > 0) {
                        std::cout << "  (" << r.match_count << " content match" << (r.match_count > 1 ? "es" : "") << ")";
                    }
                    std::cout << "\n";
                }
            }
            if (verbose) std::cerr << "\n" << results.size() << " file(s) found\n";
            else std::cerr << "\n" << results.size() << " file(s) found\n";

        } else if (command == "replace") {
            // ─── Content Find & Replace (grepWin / dnGrep parity) ────────────
            // Usage: fo_cli replace <path...> --find=<str> --replace=<str>
            //        [--regex] [--case-sensitive] [--whole-word] [--first-only]
            //        [--ext=<.txt,.log>] [--format=json] [--apply]
            //
            // Safety contract (same family as organize/rename/delete):
            // PREVIEW by default — --apply rewrites contents. Backups
            // (.bak) are ALWAYS taken before a real replacement so the
            // change is reversible by hand even without the journal.
            std::string find_pat, replace_with;
            bool replace_regex = false;
            bool replace_case = false;
            bool replace_word = false;
            bool replace_first_only = false;
            for (const auto& a : args) {
                if (a.rfind("--find=", 0) == 0) find_pat = a.substr(7);
                else if (a.rfind("--replace=", 0) == 0) replace_with = a.substr(10);
                else if (a == "--regex") replace_regex = true;
                else if (a == "--case-sensitive") replace_case = true;
                else if (a == "--whole-word") replace_word = true;
                else if (a == "--first-only") replace_first_only = true;
            }
            if (find_pat.empty()) {
                std::cerr << "Error: --find=<str> is required for replace command.\n";
                return 1;
            }
            const bool applied = apply && !dry_run;

            // Locate candidate files with the SAME match semantics
            // the replacement will use, so the preview's file list
            // and counts can never disagree with what --apply does.
            fo::core::SearchOptions sopts;
            for (const auto& r : roots) sopts.search_roots.emplace_back(r);
            sopts.recursive = !no_recursive;
            sopts.query = ""; // filenames: match all; content drives the filter
            sopts.search_content = true;
            sopts.content_query = find_pat;
            sopts.content_match_mode = replace_regex
                ? fo::core::SearchOptions::MatchMode::Regex
                : fo::core::SearchOptions::MatchMode::Literal;
            sopts.content_case_sensitive = replace_case;
            sopts.content_whole_word = replace_word;
            if (!exts.empty()) {
                for (const auto& e : exts) {
                    std::string clean = e;
                    if (!clean.empty() && clean[0] == '.') clean = clean.substr(1);
                    sopts.include_extensions.push_back(clean);
                }
            }

            fo::core::SearchEngine search_engine;
            const auto files = search_engine.search(sopts);

            fo::core::ReplaceOptions ro;
            ro.find_pattern = find_pat;
            ro.replace_with = replace_with;
            ro.match_mode = sopts.content_match_mode;
            ro.case_sensitive = replace_case;
            ro.whole_word = replace_word;
            ro.replace_all_in_file = !replace_first_only;
            ro.backup_files = true; // reversible by construction
            ro.dry_run = !applied;

            const auto results = search_engine.replace_in_files(files, ro);

            int total_replacements = 0;
            int failures = 0;
            for (const auto& r : results) {
                total_replacements += r.replacements_made;
                if (!r.success) ++failures;
            }

            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"dry_run\": "
                          << (applied ? "false" : "true")
                          << ", \"find\": \"" << fo::core::Exporter::json_escape(find_pat) << "\""
                          << ", \"replace\": \"" << fo::core::Exporter::json_escape(replace_with) << "\""
                          << ", \"files\": " << results.size()
                          << ", \"replacements\": " << total_replacements
                          << ", \"failed\": " << failures
                          << ", \"results\": [\n";
                for (size_t i = 0; i < results.size(); ++i) {
                    const auto& r = results[i];
                    std::cout << "    {\"path\": \"" << fo::core::Exporter::json_escape(r.path.string())
                              << "\", \"replacements\": " << r.replacements_made
                              << ", \"success\": " << (r.success ? "true" : "false")
                              << ", \"backup\": \"" << fo::core::Exporter::json_escape(r.backup_path.string()) << "\"";
                    if (!r.error.empty()) {
                        std::cout << ", \"error\": \"" << fo::core::Exporter::json_escape(r.error) << "\"";
                    }
                    std::cout << "}" << (i + 1 < results.size() ? "," : "") << "\n";
                }
                std::cout << "  ]\n}\n";
            } else {
                std::cout << (applied ? "Replacing" : "Previewing replacement of")
                          << " \"" << find_pat << "\" -> \"" << replace_with << "\""
                          << " in " << results.size() << " file(s)\n";
                for (const auto& r : results) {
                    std::cout << "  " << r.path.string() << ": " << r.replacements_made
                              << " replacement(s)";
                    if (applied && !r.backup_path.empty()) {
                        std::cout << " (backup: " << r.backup_path.string() << ")";
                    }
                    if (!r.success) std::cout << " [FAILED: " << r.error << "]";
                    std::cout << "\n";
                }
                std::cout << total_replacements << " replacement(s) "
                          << (applied ? "made" : "would be made (preview; pass --apply to write)") << "\n";
            }
            if (failures > 0) return 1;

        } else if (command == "rename-batch") {
            // ─── Batch Rename Command ────────────────────────────────────────
            // Usage: fo_cli rename-batch <path> --find=<str> --replace=<str> [--regex] [--apply]
            if (paths.empty()) {
                std::cerr << "Usage: fo rename-batch <path> --find=<str> --replace=<str> [--regex] [--apply]\n";
                return 1;
            }

            std::string find_str, replace_str;
            bool use_regex_rb = false;

            for (auto& a : args) {
                if (a.rfind("--find=", 0) == 0) find_str = a.substr(7);
                else if (a.rfind("--replace=", 0) == 0) replace_str = a.substr(10);
                else if (a == "--regex") use_regex_rb = true;
            }

            if (find_str.empty()) {
                std::cerr << "Error: --find=<str> is required\n";
                return 1;
            }
            // Preview by default (safety standard, same as
            // organize/rename/delete-duplicates): batch renames
            // act only with --apply.
            const bool applied = apply && !dry_run;

            // Validate the regex once, up front: an invalid one
            // used to be swallowed per file ("0 file(s) renamed",
            // exit 0).
            if (use_regex_rb) {
                try {
                    std::regex probe(find_str);
                    (void)probe;
                } catch (const std::regex_error& e) {
                    std::cerr << "Invalid regex \"" << find_str << "\": " << e.what() << "\n";
                    return 2;
                }
            }

            int renamed_count = 0;
            int failed_count = 0;
            // Never rename our own live database files (see organize).
            const auto db_abs = std::filesystem::absolute(engine.database().db_path());
            auto is_own_db = [&](const std::filesystem::path& p) {
                std::error_code ec2;
                auto ap = std::filesystem::absolute(p, ec2);
                if (ec2) return false;
                return ap == db_abs || ap == db_abs.string() + "-wal" ||
                       ap == db_abs.string() + "-shm" || ap == db_abs.string() + "-journal";
            };

            // Collect every planned rename first (stack DFS per
            // root): renaming entries inside a live iteration is
            // unspecified, and a snapshot means a name produced
            // by this pass is never re-matched.
            struct RBPlan {
                std::filesystem::path src;
                std::filesystem::path dst;
                int64_t intent_id = 0;
                fo::core::OperationRecord rec;
            };
            std::vector<RBPlan> plans;
            auto journal_hasher = fo::core::Registry<fo::core::IHasher>::instance().create("fast64");
            for (auto& sp : paths) {
                for (const auto& file_path : fo::core::collect_regular_files(sp)) {
                    if (is_own_db(file_path)) continue;

                    if (!exts.empty()) {
                        auto e = file_path.extension().string();
                        if (std::find(exts.begin(), exts.end(), e) == exts.end()) continue;
                    }

                    auto old_name = file_path.filename().string();
                    std::string new_name;

                    if (use_regex_rb) {
                        try {
                            std::regex pat(find_str);
                            new_name = std::regex_replace(old_name, pat, replace_str);
                        } catch (...) {
                            new_name = old_name;
                        }
                    } else {
                        new_name = old_name;
                        size_t pos = 0;
                        while ((pos = new_name.find(find_str, pos)) != std::string::npos) {
                            new_name.replace(pos, find_str.length(), replace_str);
                            pos += replace_str.length();
                        }
                    }

                    if (new_name == old_name) continue;
                    RBPlan p;
                    p.src = file_path;
                    p.dst = file_path.parent_path() / new_name;
                    if (destination_string_is_unsafe(new_name) || destination_name_is_unsafe(p.dst)) {
                        ++failed_count;
                        std::cerr << "Failed: " << old_name
                                  << ": unsafe destination name " << new_name << "\n";
                        continue;
                    }
                    std::error_code sec;
                    p.rec.file_size = std::filesystem::file_size(file_path, sec);
                    if (sec) p.rec.file_size = 0;
                    if (journal_hasher && static_cast<std::uintmax_t>(p.rec.file_size) <= static_cast<std::uintmax_t>(journal_hash_limit_mb) * 1024 * 1024) {
                        try { p.rec.file_hash = journal_hasher->fast64(file_path); } catch (...) {}
                    }
                    p.rec.timestamp = std::chrono::system_clock::now();
                    p.rec.type = fo::core::OperationType::Rename;
                    p.rec.source_path = std::filesystem::absolute(file_path).string();
                    p.rec.dest_path = std::filesystem::absolute(p.dst).string();
                    p.rec.status = "pending";
                    plans.push_back(std::move(p));
                }
            }

            std::vector<std::pair<std::string, std::string>> applied_renames;
            if (!applied) {
                for (const auto& p : plans) applied_renames.push_back({p.src.string(), p.dst.string()});
            } else if (!plans.empty()) {
                // Journal exactly like rename (chunked intents ->
                // moves -> completions+audit). This command used
                // to rename with no journal at all, so Undo
                // reported "No operations to undo" and the
                // history promise was false for batch renames.
                fo::core::OperationRepository op_repo(engine.database());
                const int64_t op_batch_id = op_repo.allocate_batch_id();
                for (auto& p : plans) p.rec.batch_id = op_batch_id;
                constexpr size_t kChunk = 128;
                for (size_t base = 0; base < plans.size(); base += kChunk) {
                    size_t chunk_end = std::min(base + kChunk, plans.size());
                    try {
                        engine.database().execute("BEGIN IMMEDIATE;");
                        for (size_t i = base; i < chunk_end; ++i)
                            plans[i].intent_id = op_repo.log_operation(plans[i].rec);
                        engine.database().execute("COMMIT;");
                    } catch (const std::exception& je) {
                        try { engine.database().execute("ROLLBACK;"); } catch (...) {}
                        for (size_t i = base; i < chunk_end; ++i) {
                            ++failed_count;
                            std::cerr << "Failed: " << plans[i].src.filename().string()
                                      << ": journal intent write failed (" << je.what()
                                      << "); rename not attempted\n";
                        }
                        continue;
                    }
                    fo::core::fault_checkpoint("organize.after-intent");
                    std::vector<RBPlan*> done;
                    for (size_t i = base; i < chunk_end; ++i) {
                        auto& p = plans[i];
                        std::error_code xec;
                        if (std::filesystem::exists(p.dst, xec)) {
                            // MSVC's rename replaces existing
                            // files: never silently overwrite.
                            ++failed_count;
                            std::cerr << "Failed: " << p.src.filename().string()
                                      << ": destination exists: " << p.dst.filename().string() << "\n";
                            try { op_repo.delete_operation(p.intent_id); } catch (...) {}
                            continue;
                        }
                        std::error_code ren_ec;
                        if (!fo::core::rename_no_replace(p.src, p.dst, ren_ec)) {
                            ++failed_count;
                            std::cerr << "Failed: " << p.src.filename().string() << ": " << ren_ec.message() << "\n";
                            try { op_repo.delete_operation(p.intent_id); } catch (...) {}
                            continue;
                        }
                        fo::core::fault_checkpoint("organize.after-rename");
                        applied_renames.push_back({p.src.string(), p.dst.string()});
                        if (journal_hasher && static_cast<std::uintmax_t>(p.rec.file_size) <= static_cast<std::uintmax_t>(journal_hash_limit_mb) * 1024 * 1024) {
                            try { p.rec.file_hash = journal_hasher->fast64(p.dst); } catch (...) {}
                        }
                        {
                            std::error_code mec;
                            auto mt = std::filesystem::last_write_time(p.dst, mec);
                            if (!mec) p.rec.dest_mtime = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::clock_cast<std::chrono::system_clock>(mt).time_since_epoch()).count();
                        }
                        p.rec.dest_file_id = fo::core::OperationRepository::file_identity(p.dst);
                        done.push_back(&p);
                    }
                    try {
                        engine.database().execute("BEGIN IMMEDIATE;");
                        for (auto* p : done) {
                            op_repo.complete_operation(p->intent_id, p->rec);
                            if (auto fi = engine.file_repository().get_by_path(p->src)) {
                                try { engine.file_repository().update_path(fi->id, p->dst); } catch (...) {}
                            }
                            try {
                                fo::core::make_audit_logger(engine.database())
                                    ->log("rename", p->src.string(), p->dst.string(), p->rec.file_size, "");
                            } catch (const std::exception& ae) {
                                std::cerr << "Warning: audit write failed for " << p->src.string()
                                          << ": " << ae.what() << "\n";
                            }
                        }
                        engine.database().execute("COMMIT;");
                    } catch (const std::exception& je) {
                        try { engine.database().execute("ROLLBACK;"); } catch (...) {}
                        std::cerr << "Warning: journal completion failed (" << je.what()
                                  << "); renames stand and reconcile on next run\n";
                    }
                    fo::core::fault_checkpoint("organize.after-complete");
                }
                renamed_count = static_cast<int>(applied_renames.size());
            }

            if (format == "json") {
                std::cout << "{\"schema_version\": 2, \"dry_run\": " << (applied ? "false" : "true")
                          << ", \"renamed\": " << (applied ? renamed_count : 0)
                          << ", \"failed\": " << failed_count
                          << ", \"renames\": [\n";
                for (size_t i = 0; i < applied_renames.size(); ++i) {
                    std::cout << "    {\"source\": \"" << fo::core::Exporter::json_escape(applied_renames[i].first) << "\""
                              << ", \"dest\": \"" << fo::core::Exporter::json_escape(applied_renames[i].second) << "\"}"
                              << (i + 1 < applied_renames.size() ? "," : "") << "\n";
                }
                std::cout << "  ]\n}\n";
            } else {
                for (const auto& a : applied_renames) {
                    std::cout << (applied ? "" : "[PREVIEW] ") << a.first << " -> " << a.second << "\n";
                }
            }
            std::cerr << "\n" << renamed_count << " file(s) " << (applied ? "renamed" : "would rename (preview; pass --apply to rename)") << "\n";
            if (failed_count > 0) {
                std::cerr << failed_count << " file(s) failed to rename\n";
                return 1;
            }

        } else if (command == "watch") {
            // ─── Watch Command (Shadow Sorter) ──────────────────────────────
            // Usage: fo_cli watch <path...> [--debounce=<ms>] [--full-scan-every=<ticks>]
            if (paths.empty()) {
                std::cerr << "Usage: fo watch <path...> [--debounce=<ms>] [--full-scan-every=<ticks>]\n";
                return 1;
            }

            int debounce_ms = 500;
            int full_scan_every = 20;
            for (auto& a : args) {
                if (a.rfind("--debounce=", 0) == 0) {
                    auto dv = parse_int_strict(a.substr(11));
                    if (!dv) { std::cerr << "Invalid --debounce value: " << a.substr(11) << " (expected a number)\n"; return 2; }
                    debounce_ms = *dv;
                } else if (a.rfind("--full-scan-every=", 0) == 0) {
                    auto fv = parse_int_strict(a.substr(18));
                    if (!fv || *fv < 1) { std::cerr << "Invalid --full-scan-every value: " << a.substr(18) << " (expected >= 1)\n"; return 2; }
                    full_scan_every = *fv;
                }
            }

            std::cout << "Watching " << paths.size() << " path(s) for changes (Ctrl+C to stop)...\n";
            std::cout << "Debounce: " << debounce_ms << "ms\n";
            std::cout << "Index: pruned polling (full rescan every " << full_scan_every << " ticks)\n\n";

            std::unordered_map<std::string, std::filesystem::file_time_type> file_times;
            std::unordered_map<std::string, std::filesystem::file_time_type> dir_times;

            // Snapshot one poll: stack-DFS collect, then stat
            // with error codes. The old live recursive walk
            // threw (or faulted) whenever a file vanished
            // mid-tick or a subtree crossed MAX_PATH — the
            // likeliest crash in the whole tool, every tick.
            auto scan_times = [&]() {
                std::unordered_map<std::string, std::filesystem::file_time_type> times;
                for (auto& sp : paths) {
                    for (const auto& p : fo::core::collect_regular_files(sp)) {
                        std::error_code fec;
                        auto ft = std::filesystem::last_write_time(p, fec);
                        if (!fec) times[p.string()] = ft;
                    }
                }
                return times;
            };
            auto scan_dirs = [&]() {
                std::unordered_map<std::string, std::filesystem::file_time_type> dirs;
                for (auto& sp : paths) {
                    std::error_code ec;
                    if (!std::filesystem::is_directory(sp, ec)) continue;
                    std::vector<std::filesystem::path> stack{sp};
                    while (!stack.empty()) {
                        auto cur = stack.back();
                        stack.pop_back();
                        std::error_code fec;
                        auto ft = std::filesystem::last_write_time(cur, fec);
                        if (!fec) dirs[cur.string()] = ft;
                        std::error_code dec;
                        for (std::filesystem::directory_iterator it(cur, dec), end;
                             it != end; it.increment(dec)) {
                            if (dec) { dec.clear(); break; }
                            std::error_code xec;
                            if (it->is_directory(xec) && !xec && !fo::core::is_link_like(it->path())) {
                                stack.push_back(it->path());
                            }
                        }
                    }
                }
                return dirs;
            };

            // Initial scan to establish baseline
            file_times = scan_times();
            dir_times = scan_dirs();

            std::cout << "Baseline: " << file_times.size() << " files indexed\n" << std::flush;

            // Publish heartbeat so `watch-status` / dashboard can query us.
            const long long watch_started = unix_now();
            long long watch_events = 0;
            std::string watch_last = "baseline " + std::to_string(file_times.size()) + " files";
            write_watch_status(watch_started, paths, watch_events, watch_last);

            auto report_diff = [&](const std::unordered_map<std::string, std::filesystem::file_time_type>& current) {
                for (auto& [path, mtime] : current) {
                    auto it = file_times.find(path);
                    if (it == file_times.end()) {
                        std::cout << "[NEW]      " << path << "\n";
                        ++watch_events; watch_last = "NEW " + path;
                    } else if (it->second != mtime) {
                        std::cout << "[MODIFIED] " << path << "\n";
                        ++watch_events; watch_last = "MODIFIED " + path;
                    }
                }
                for (auto& [path, mtime] : file_times) {
                    if (current.find(path) == current.end()) {
                        std::cout << "[DELETED]  " << path << "\n";
                        ++watch_events; watch_last = "DELETED " + path;
                    }
                }
            };

            // Continuous poll loop. Most ticks are pruned: only
            // directories are enumerated (cheap stats), and files
            // are re-stat'ed solely inside directories whose
            // mtime changed (create/delete/rename show up there).
            // A content-only edit does not move its directory's
            // mtime, so every full_scan_every-th tick does the
            // old full rescan to catch those — bounded staleness
            // instead of an O(files) stat storm per tick.
            long long tick = 0;
            while (true) {
                std::this_thread::sleep_for(std::chrono::milliseconds(debounce_ms));
                ++tick;

                if (tick % full_scan_every == 0) {
                    auto current = scan_times();
                    report_diff(current);
                    file_times = std::move(current);
                    dir_times = scan_dirs();
                } else {
                    auto now_dirs = scan_dirs();
                    // Dirty = changed, brand-new, or vanished dirs.
                    std::vector<std::string> dirty;
                    for (auto& [d, mt] : now_dirs) {
                        auto it = dir_times.find(d);
                        if (it == dir_times.end() || it->second != mt) dirty.push_back(d);
                    }
                    for (auto& [d, mt] : dir_times) {
                        if (now_dirs.find(d) == now_dirs.end()) dirty.push_back(d);
                    }
                    if (!dirty.empty()) {
                        // Re-stat only files directly inside dirty
                        // dirs, then diff just that slice: build
                        // the candidate set from the refreshed
                        // files plus baseline files under a dirty
                        // dir (so deletions surface too).
                        std::unordered_map<std::string, std::filesystem::file_time_type> slice;
                        for (auto& d : dirty) {
                            std::error_code dec;
                            for (std::filesystem::directory_iterator it(d, dec), end;
                                 it != end; it.increment(dec)) {
                                if (dec) { dec.clear(); break; }
                                std::error_code fec;
                                if (!it->is_regular_file(fec) || fec) continue;
                                auto ft = std::filesystem::last_write_time(it->path(), fec);
                                if (!fec) slice[it->path().string()] = ft;
                            }
                        }
                        for (auto& [path, mtime] : file_times) {
                            auto parent = std::filesystem::path(path).parent_path().string();
                            bool in_dirty = std::find(dirty.begin(), dirty.end(), parent) != dirty.end();
                            if (in_dirty && slice.find(path) == slice.end()) {
                                std::cout << "[DELETED]  " << path << "\n";
                                ++watch_events; watch_last = "DELETED " + path;
                            }
                        }
                        for (auto& [path, mtime] : slice) {
                            auto it = file_times.find(path);
                            if (it == file_times.end()) {
                                std::cout << "[NEW]      " << path << "\n";
                                ++watch_events; watch_last = "NEW " + path;
                            } else if (it->second != mtime) {
                                std::cout << "[MODIFIED] " << path << "\n";
                                ++watch_events; watch_last = "MODIFIED " + path;
                            }
                        }
                        // Apply the slice; drop deleted entries.
                        for (auto& d : dirty) {
                            std::erase_if(file_times, [&](const auto& kv) {
                                return std::filesystem::path(kv.first).parent_path().string() == d &&
                                       slice.find(kv.first) == slice.end();
                            });
                        }
                        for (auto& [path, mtime] : slice) file_times[path] = mtime;
                    }
                    dir_times = std::move(now_dirs);
                }
                write_watch_status(watch_started, paths, watch_events, watch_last);
                // Redirected watch output is fully buffered: a
                // daemon whose events sit in a 4KB buffer looks
                // dead to anything tailing the log.
                std::cout << std::flush;
            }

        } else if (command == "watch-status") {
            // ─── Watch Status (non-blocking heartbeat read) ─────────────
            auto path = watch_status_path();
            std::ifstream in(path);
            // A watch process killed between truncating the
            // heartbeat and writing it leaves an empty file:
            // that is "not running", not an empty response.
            bool empty_file = false;
            if (in) {
                in.seekg(0, std::ios::end);
                empty_file = in.tellg() == 0;
                in.seekg(0);
            }
            if (!in || empty_file) {
                if (format == "json") std::cout << "{\"schema_version\":2,\"watching\":false,\"reason\":\"no watcher heartbeat found\"}";
                else std::cout << "Watcher: not running (no heartbeat found)\n";
            } else {
                std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                auto num = [&](const char* key) -> long long {
                    auto pos = raw.find(key);
                    if (pos == std::string::npos) return 0;
                    try { return std::stoll(raw.substr(pos + std::string(key).size())); } catch (...) { return 0; }
                };
                long long heartbeat = num("\"heartbeat\":");
                long long age = unix_now() - heartbeat;
                bool fresh = heartbeat > 0 && age <= kWatchStaleSec;
                if (format == "json") {
                    // Re-emit with freshness applied (stored watching:true
                    // is only believable while the heartbeat is fresh).
                    auto out = raw;
                    // Heartbeats written before schema_version
                    // existed are normalized on the way out.
                    if (out.find("\"schema_version\"") == std::string::npos) {
                        auto brace = out.find('{');
                        if (brace != std::string::npos) out.insert(brace + 1, "\"schema_version\":2,");
                    }
                    if (!fresh) {
                        auto p = out.find("\"watching\":true");
                        if (p != std::string::npos) out.replace(p, 15, "\"watching\":false,\"stale\":true");
                    }
                    std::cout << out;
                } else if (fresh) {
                    std::cout << "Watcher: running (heartbeat " << age << "s ago, "
                              << num("\"events\":") << " events)\n";
                } else {
                    std::cout << "Watcher: not running (stale heartbeat, " << age << "s old)\n";
                }
            }

        } else if (command == "flow") {
            // ─── Flow Command (OmniFlow Automation) ──────────────────────────
            // Usage: fo_cli flow list | run <id> <path> | save  [--db=<path>]
            // Persistence: workflows live in the SQLite db (default fo.db,
            // --db= to override — same convention as `history`/`undo`).
            // list/run auto-load from it (merging over the seeded demo),
            // `save` persists the current in-memory set. Before this wiring
            // the engine's save/load were implemented but unreachable from
            // any surface — dead code a user could never trigger.
            // NOTE: flags are consumed into cfg before dispatch and never
            // reach pargs — a first cut scanned pargs for --db= and silently
            // fell back to fo.db. engine.database().db_path() is canonical.
            std::string flow_db = engine.database().db_path().string();
            auto flow_engine = fo::core::Registry<fo::core::IOmniFlowEngine>::instance().create("default");
            if (!flow_engine) {
                std::cerr << "Error: OmniFlow engine not available.\n";
                return 1;
            }
            if (std::filesystem::exists(flow_db)) {
                flow_engine->load_workflows(flow_db);
            }

            if (pargs.size() < 2 || pargs[1] == "list") {
                auto workflows = flow_engine->get_workflows();
                if (format == "json") {
                    std::cout << "{\"schema_version\": 2, \"workflows\": [";
                    for (size_t i = 0; i < workflows.size(); ++i) {
                        const auto& wf = workflows[i];
                        if (i > 0) std::cout << ",";
                        std::cout << "{\"id\":\"" << fo::core::Exporter::json_escape(wf.id) << "\",";
                        std::cout << "\"name\":\"" << fo::core::Exporter::json_escape(wf.name) << "\",";
                        std::cout << "\"active\":" << (wf.is_active ? "true" : "false") << ",";
                        std::cout << "\"nodes\":" << wf.nodes.size() << ",";
                        std::cout << "\"connections\":" << wf.connections.size() << "}";
                    }
                    std::cout << "]}";
                } else {
                    std::cout << "OmniFlow Workflows:\n";
                    std::cout << "───────────────────\n";
                    for (const auto& wf : workflows) {
                        std::cout << "  [" << (wf.is_active ? "●" : "○") << "] " << wf.id << ": " << wf.name;
                        std::cout << " (" << wf.nodes.size() << " nodes, " << wf.connections.size() << " connections)\n";
                    }
                    if (workflows.empty()) std::cout << "  (no workflows registered)\n";
                }
            } else if (pargs[1] == "run" && pargs.size() >= 4) {
                const auto& workflow_id = pargs[2];
                const auto& payload = pargs[3];
                bool ok = flow_engine->execute_workflow(workflow_id, payload);
                if (format == "json") {
                    std::cout << "{\"schema_version\": 2, \"workflow_id\":\"" << fo::core::Exporter::json_escape(workflow_id) << "\",";
                    std::cout << "\"payload\":\"" << fo::core::Exporter::json_escape(payload) << "\",";
                    std::cout << "\"success\":" << (ok ? "true" : "false") << "}";
                    // Same exit contract as text mode: a failed
                    // run is a failure even when reported as JSON
                    // (bridges map exit 1 to HTTP 422).
                    if (!ok) return 1;
                } else {
                    if (ok) {
                        std::cout << "✓ Workflow '" << workflow_id << "' executed successfully on '" << payload << "'\n";
                    } else {
                        std::cerr << "✗ Workflow '" << workflow_id << "' execution failed.\n";
                        return 1;
                    }
                }
            } else if (pargs[1] == "save") {
                bool ok = flow_engine->save_workflows(flow_db);
                if (format == "json") {
                    std::cout << "{\"schema_version\": 2, \"db\":\"" << fo::core::Exporter::json_escape(flow_db) << "\",";
                    std::cout << "\"success\":" << (ok ? "true" : "false") << "}";
                    if (!ok) return 1;
                } else {
                    if (ok) {
                        std::cout << "✓ Workflows saved to '" << flow_db << "'\n";
                    } else {
                        std::cerr << "✗ Failed to save workflows to '" << flow_db << "'\n";
                        return 1;
                    }
                }
            } else {
                std::cerr << "Usage: fo flow [list|run <id> <path>|save] [--db=<path>] [--format=json]\n";
                return 1;
            }

        } else if (command == "autodev") {
            // ─── Autonomous Dev Protocol Command ────────────────────────────
            if (pargs.size() < 2 || (pargs[1] != "start" && pargs[1] != "stop" && pargs[1] != "status")) {
                std::cerr << "Usage: fo autodev [start|stop|status] [repo_root]\n";
                return 1;
            }
            auto& ad = engine.autodev_protocol();
            if (pargs[1] == "start" && pargs.size() >= 3) {
                ad.start_autodev_loop(pargs[2]);
                std::cout << "Autonomous Development Loop started for " << pargs[2] << "\n";
                // Block if it's the main command, or return if it's a daemonized concept
                // For CLI simplicity, we'll keep it alive in this thread for now
                while (true) std::this_thread::sleep_for(std::chrono::seconds(1));
            } else if (pargs[1] == "stop") {
                ad.stop_autodev_loop();
            } else if (pargs[1] == "status") {
                auto status = ad.get_dev_status();
                std::cout << "Loop Active: " << (status.is_loop_active ? "Yes" : "No") << "\n";
                for (auto const& [id, res] : status.last_results) {
                    std::cout << "  Task " << id << ": " << res << "\n";
                }
            }
        } else if (command == "sync") {
            // ─── Autonomous Sync Protocol Command ───────────────────────────
            if (pargs.size() < 2 || (pargs[1] != "start" && pargs[1] != "history" && pargs[1] != "status")) {
                std::cerr << "Usage: fo sync [start|history|status] [path]\n";
                return 1;
            }
            auto& sync = engine.sync_service();
            if (pargs[1] == "start" && pargs.size() >= 3) {
                sync.start_sync_daemon(pargs[2]);
                std::cout << "Autonomous Sync Daemon started for " << pargs[2] << "\n";
                while (true) std::this_thread::sleep_for(std::chrono::seconds(1));
            } else if (pargs[1] == "history" && pargs.size() >= 3) {
                auto history = sync.get_version_history(pargs[2]);
                std::cout << "Sync History for " << pargs[2] << ":\n";
                for (const auto& v : history) {
                    auto t = std::chrono::system_clock::to_time_t(v.timestamp);
                    char tbuf[26]; ctime_s(tbuf, sizeof(tbuf), &t); tbuf[24] = 0;
                    std::cout << "  " << v.version_id << " | " << tbuf << " | " << v.checksum << " | " << v.author << "\n";
                }
            } else if (pargs[1] == "status") {
                auto status = sync.check_sync_status();
                if (!status.last_error.empty()) {
                    std::cout << "In Sync: unknown (" << status.last_error << ")\n";
                } else {
                    std::cout << "In Sync: " << (status.is_in_sync ? "Yes" : "No") << "\n";
                }
            }
        } else if (command == "vault-init" || command == "vault-lock" ||
                   command == "vault-unlock" || command == "vault-list") {
            // ─── Vault Commands (AES-256-GCM, needs FO_HAVE_OPENSSL) ───
            // Grammar: vault-<op> <vaultPath> <password> [op args...]
            // Without OpenSSL, VaultManager stubs return false and every
            // op fails honestly below instead of pretending to encrypt.
            if (pargs.size() < 3) {
                std::cerr << "Usage: fo " << command << " <vaultPath> <password> [args...]\n";
                return 1;
            }
            // Password via "-" reads FO_VAULT_PASSWORD instead:
            // argv passwords are visible to every local user in
            // process listings and shell history (roast V-16).
            std::string vault_password = pargs[2];
            if (vault_password == "-") {
                std::string env_pw;
#ifdef _WIN32
                char* pw_buf = nullptr;
                size_t pw_len = 0;
                if (_dupenv_s(&pw_buf, &pw_len, "FO_VAULT_PASSWORD") == 0 && pw_buf) {
                    env_pw = pw_buf;
                    free(pw_buf);
                }
#else
                if (const char* e = std::getenv("FO_VAULT_PASSWORD")) env_pw = e;
#endif
                if (env_pw.empty()) {
                    std::cerr << "Error: FO_VAULT_PASSWORD is not set (required when password is '-').\n";
                    return 1;
                }
                vault_password = env_pw;
            }
            fo::core::VaultManager vault;
            if (!vault.initialize(pargs[1], vault_password)) {
                // Failed access (wrong password, missing OpenSSL,
                // corrupt vault) is exactly what a forensic trail
                // exists to record. Paths only — never passwords.
                if (auto audit = fo::core::make_audit_logger(engine.database())) {
                    audit->log("vault-initialize-failed", pargs[1]);
                }
                std::cerr << "Error: vault unavailable (built without OpenSSL, wrong password, or corrupted vault).\n";
                return 1;
            }
            if (command == "vault-init") {
                std::cout << "Vault initialized at " << pargs[1] << "\n";
            } else if (command == "vault-lock") {
                if (pargs.size() < 4) { std::cerr << "Usage: fo vault-lock <vaultPath> <password> <file>\n"; return 1; }
                if (!vault.lock_file(pargs[3])) {
                    if (auto audit = fo::core::make_audit_logger(engine.database())) {
                        audit->log("vault-lock-failed", pargs[3]);
                    }
                    std::cerr << "Error: failed to lock file into vault.\n"; return 1;
                }
                // Lock consumes the source file; the forensic ledger
                // must show it like every other destructive op.
                if (auto audit = fo::core::make_audit_logger(engine.database())) {
                    audit->log("vault-lock", pargs[3] + " -> vault:" + pargs[1]);
                }
                std::cout << "Locked " << pargs[3] << " into vault.\n";
            } else if (command == "vault-unlock") {
                if (pargs.size() < 5) { std::cerr << "Usage: fo vault-unlock <vaultPath> <password> <vaultId> <dest>\n"; return 1; }
                if (!vault.unlock_file(pargs[3], pargs[4])) {
                    if (auto audit = fo::core::make_audit_logger(engine.database())) {
                        audit->log("vault-unlock-failed", pargs[3] + " -> " + pargs[4]);
                    }
                    std::cerr << "Error: failed to unlock vault entry.\n"; return 1;
                }
                if (auto audit = fo::core::make_audit_logger(engine.database())) {
                    audit->log("vault-unlock", pargs[3] + " -> " + pargs[4]);
                }
                std::cout << "Unlocked " << pargs[3] << " to " << pargs[4] << "\n";
            } else { // vault-list
                auto entries = vault.list_contents();
                std::cout << "Vault contents (" << entries.size() << " entries):\n";
                for (const auto& e : entries) {
                    std::cout << "  " << e.id << " | " << e.original_name << " | " << e.size << " bytes\n";
                }
            }
        } else if (command == "clerk") {
            // ─── OmniClerk Command ───────────────────────────
            if (pargs.size() < 2 || (pargs[1] != "start" && pargs[1] != "status")) {
                std::cerr << "Usage: fo clerk [start|status] [inbox] [archive]\n";
                return 1;
            }
            auto& clerk = engine.omniclerk_engine();
            if (pargs[1] == "start" && pargs.size() >= 4) {
                clerk.start_listener(pargs[2], pargs[3]);
                std::cout << "OmniClerk Autonomous Secretary started.\n";
                std::cout << "Inbox:   " << pargs[2] << "\n";
                std::cout << "Archive: " << pargs[3] << "\n";
                while (true) std::this_thread::sleep_for(std::chrono::seconds(1));
            } else if (pargs[1] == "status") {
                auto history = clerk.get_processing_history();
                std::cout << "OmniClerk Status:\n";
                std::cout << "  Processed documents: " << history.size() << "\n";
                for (const auto& rec : history) {
                    std::cout << "  - " << rec.original_path.filename() << " -> " << rec.filed_path.filename() 
                              << " (" << rec.document_type << ")\n";
                }
            }
        } else if (command == "oracle") {
            // ─── OmniOracle Command ───────────────────────────
            if (pargs.size() < 2) {
                std::cerr << "Usage: fo oracle <query|summarize> [path]\n";
                return 1;
            }
            auto& oracle = engine.omni_oracle();
            if (pargs[1] == "summarize" && pargs.size() >= 3) {
                auto res = oracle.summarize(pargs[2]);
                std::cout << "Summary of " << pargs[2] << ":\n";
                std::cout << res.answer_text << "\n";
            } else {
                std::string query;
                if (pargs[1] == "ask" && pargs.size() >= 3) {
                    query = pargs[2];
                } else {
                    query = pargs[1];
                }
                auto res = oracle.ask(query);
                std::cout << "Oracle: " << res.answer_text << "\n";
                if (!res.citations.empty()) {
                    std::cout << "\nCitations:\n";
                    for (const auto& c : res.citations) {
                        std::cout << "  - " << c.file_path << " (" << (int)(c.relevance_score * 100) << "%)\n";
                        std::cout << "    \"" << c.snippet << "\"\n";
                    }
                }
                if (!res.suggested_actions.empty()) {
                    std::cout << "\nActions:\n";
                    for (const auto& a : res.suggested_actions) {
                        std::cout << "  [ ] " << a.label << " (" << a.action_id << ")\n";
                    }
                }
            }
        } else if (command == "scrub") {
            // ─── Scrub Command (Integrity Verification) ─────────
            // Usage: fo_cli scrub <path...>
            // Baselines persist in the database (file_hashes, algo
            // 'fast64'): the first run records them, later runs compare
            // and report files whose content changed. The previous
            // implementation kept baselines only in an in-memory engine,
            // so every run re-baselined and could never detect anything.
            if (paths.empty()) {
                std::cerr << "Usage: fo scrub <path...> [--format=json]\n";
                return 1;
            }

            auto hasher = fo::core::Registry<fo::core::IHasher>::instance().create("fast64");
            if (!hasher) {
                std::cerr << "Error: No hasher available.\n";
                return 1;
            }

            auto& repo = engine.file_repository();
            int total_files = 0;
            int corrupted = 0;
            int baselined = 0;
            std::vector<std::string> corrupted_files;
            for (const auto& root : paths) {
                std::error_code ec;
                // Stack-DFS collect (shared walker): the live
                // recursive iterator died on deep trees here too.
                for (const auto& file_path : fo::core::collect_regular_files(root)) {
                    auto current = hasher->fast64(file_path);
                    if (current.empty()) continue;
                    ++total_files;

                    int64_t file_id = 0;
                    if (auto existing = repo.get_by_path(file_path.string())) {
                        file_id = existing->id;
                    } else {
                        fo::core::FileInfo fi;
                        fi.uri = file_path.string();
                        fi.size = std::filesystem::file_size(file_path, ec);
                        fi.mtime = std::filesystem::last_write_time(file_path, ec);
                        repo.upsert(fi);
                        file_id = fi.id;
                    }
                    if (file_id == 0) continue;

                    std::string stored;
                    for (const auto& [algo, value] : repo.get_hashes(file_id)) {
                        if (algo == "fast64") stored = value;
                    }
                    if (stored.empty()) {
                        repo.add_hash(file_id, "fast64", current);
                        ++baselined;
                    } else if (stored != current) {
                        ++corrupted;
                        corrupted_files.push_back(file_path.string());
                    }
                }
            }

            const char* status = corrupted > 0 ? "corruption-detected"
                : (total_files > 0 && baselined == total_files) ? "baseline-established" : "ok";
            if (format == "json") {
                std::cout << "{\"schema_version\":2,\"scanned\":" << total_files
                          << ",\"corrupted\":" << corrupted
                          << ",\"baselined\":" << baselined
                          << ",\"status\":\"" << status << "\""
                          << ",\"corrupted_files\":[";
                for (size_t i = 0; i < corrupted_files.size(); ++i) {
                    if (i) std::cout << ",";
                    std::cout << "\"" << fo::core::Exporter::json_escape(corrupted_files[i]) << "\"";
                }
                std::cout << "]}";
            } else {
                std::cout << "Scanned " << total_files << " files: "
                          << baselined << " baselined, " << corrupted << " corrupted.\n";
                for (const auto& f : corrupted_files) {
                    std::cout << "  CORRUPTED: " << f << "\n";
                }
                if (corrupted == 0 && baselined > 0) {
                    std::cout << "Baselines stored in the database (--db). "
                                 "Run 'fo scrub <path>' again after changes to detect corruption.\n";
                }
            }

        } else if (command == "lint") {
            lint_command(paths, format == "json");
        } else {
            std::cerr << "Unknown command: " << command << "\n";
            return 1;
        }

        if (show_time) {
            auto timer_end = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(timer_end - timer_start).count();
            if (elapsed < 1000) {
                std::cerr << "\nElapsed: " << elapsed << "ms\n";
            } else {
                double secs = elapsed / 1000.0;
                std::cerr << "\nElapsed: " << std::fixed << std::setprecision(2) << secs << "s\n";
            }
        }

        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 3;
    }
}
