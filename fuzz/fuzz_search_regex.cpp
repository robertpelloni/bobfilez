#include <stdint.h>
#include <stddef.h>
#include <string>
#include <filesystem>
#include <fstream>
#include "fo/core/search_interface.hpp"

// libFuzzer entry point — SearchEngine surface (v6.5.161).
//
// The regex/wildcard/fuzzy matcher is the highest-yield crash surface in
// the engine (std::regex on attacker-controlled patterns is the classic
// stack-overflow / pathological-backtracking hunter). This target drives
// the real `SearchEngine::search()` walk over a tiny deterministic tree
// with the query, match mode, and flags all derived from the fuzz bytes:
//
//   byte 0        → MatchMode (Literal / Wildcard / Regex / FuzzyPath)
//   byte 1 bit 0  → search_content (exercises content_query parsing too)
//   byte 1 bit 1  → case_sensitive
//   byte 1 bit 2  → whole_word
//   byte 1 bit 3  → match_path
//   byte 1 bit 4  → invert_match
//   byte 1 bit 5  → content_multiline
//   rest          → query (also used as content_query)
//
// std::regex_error on malformed patterns is the documented contract
// (caught); sanitizer failures are the bug signal. The tree is built
// once per process — libFuzzer runs single-threaded per worker.
static const std::filesystem::path& fuzz_tree() {
    static const std::filesystem::path root = [] {
        auto dir = std::filesystem::temp_directory_path() / "fo_fuzz_search_tree";
        std::filesystem::create_directories(dir / "sub");
        std::ofstream(dir / "alpha.txt") << "alpha beta gamma\nneedle in a haystack\n";
        std::ofstream(dir / "sub" / "beta.cpp") << "int main() { return 0; }\nneedle line\n";
        std::ofstream(dir / "gamma.log") << "log line with needle\nsecond line\n";
        return dir;
    }();
    return root;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *Data, size_t Size) {
    if (Size < 2) return 0;

    const uint8_t mode_byte = Data[0];
    const uint8_t flags = Data[1];
    const std::string query(reinterpret_cast<const char*>(Data + 2), Size - 2);

    try {
        fo::core::SearchOptions opts;
        opts.search_roots = {fuzz_tree()};
        opts.recursive = true;
        opts.use_index = false;      // stay on the in-memory walk
        opts.respect_gitignore = false;
        opts.max_results = 32;       // bound output, not coverage

        switch (mode_byte % 4) {
        case 0: opts.match_mode = fo::core::SearchOptions::MatchMode::Literal; break;
        case 1: opts.match_mode = fo::core::SearchOptions::MatchMode::Wildcard; break;
        case 2: opts.match_mode = fo::core::SearchOptions::MatchMode::Regex; break;
        case 3: opts.match_mode = fo::core::SearchOptions::MatchMode::FuzzyPath; break;
        }
        opts.query = query;
        opts.search_content = (flags & 0x01) != 0;
        opts.content_query = query;
        opts.case_sensitive = (flags & 0x02) != 0;
        opts.whole_word = (flags & 0x04) != 0;
        opts.match_path = (flags & 0x08) != 0;
        opts.invert_match = (flags & 0x10) != 0;
        opts.content_multiline = (flags & 0x20) != 0;

        fo::core::SearchEngine engine;
        (void)engine.search(opts);
    } catch (...) {
        // Malformed-pattern exceptions are the documented contract.
    }

    return 0;
}
