/// @file omni_oracle.cpp
/// @brief Implementation of the Local LLM RAG Copilot.
///
/// Phase 1 implementation: file-system-aware Q&A using the existing
/// search engine, file metadata, and content scanning. Answers are
/// grounded in real file data with citations. Phase 2 (future) swaps
/// the rule-based generator for a local LLM (llama.cpp / ONNX).

#include "fo/core/omni_oracle_interface.hpp"
#include "fo/core/registry.hpp"
#include <iostream>
#include <chrono>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <map>

namespace fo::core {

namespace {

// Extract meaningful terms from a query (lowercase, strip common words).
std::vector<std::string> extract_terms(const std::string& query) {
    std::vector<std::string> terms;
    std::istringstream ss(query);
    std::string word;
    static const std::map<std::string, bool> stopwords = {
        {"the",true},{"a",true},{"an",true},{"is",true},{"are",true},
        {"was",true},{"were",true},{"where",true},{"what",true},{"how",true},
        {"do",true},{"does",true},{"did",true},{"can",true},{"could",true},
        {"find",true},{"show",true},{"me",true},{"my",true},{"i",true},
        {"in",true},{"on",true},{"at",true},{"to",true},{"for",true},
        {"of",true},{"and",true},{"or",true},{"with",true},{"about",true},
    };
    while (ss >> word) {
        std::transform(word.begin(), word.end(), word.begin(), ::tolower);
        if (word.size() > 1 && stopwords.find(word) == stopwords.end()) {
            terms.push_back(word);
        }
    }
    return terms;
}

// Score a file against query terms (filename match + content match).
double score_file(const std::string& filename, const std::string& content,
                  const std::vector<std::string>& terms) {
    double score = 0.0;
    std::string lower_fn = filename;
    std::transform(lower_fn.begin(), lower_fn.end(), lower_fn.begin(), ::tolower);
    std::string lower_content = content;
    std::transform(lower_content.begin(), lower_content.end(), lower_content.begin(), ::tolower);

    for (const auto& term : terms) {
        // Filename match is weighted higher
        if (lower_fn.find(term) != std::string::npos) score += 3.0;
        // Content match
        size_t pos = lower_content.find(term);
        while (pos != std::string::npos) {
            score += 1.0;
            pos = lower_content.find(term, pos + 1);
        }
    }
    return score;
}

// Read first N bytes of a file for content matching.
std::string read_file_preview(const std::filesystem::path& p, size_t max_bytes = 4096) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return "";
    std::string buf(max_bytes, '\0');
    f.read(buf.data(), max_bytes);
    buf.resize(static_cast<size_t>(f.gcount()));
    return buf;
}

} // anonymous namespace

class OmniOracleImpl : public IOmniOracle {
    bool is_ready_ = false;

public:
    OmniOracleImpl() = default;

    bool initialize(const std::filesystem::path& model_path) override {
        (void)model_path;
        std::cerr << "[OmniOracle] Initializing RAG search backend\n";
        is_ready_ = true;
        return true;
    }

    bool is_ready() const override { return is_ready_; }

    OracleResponse ask(const std::string& query) override {
        std::cerr << "[OmniOracle] Received Query: " << query << "\n";
        auto t0 = std::chrono::steady_clock::now();

        OracleResponse res;
        auto terms = extract_terms(query);

        if (terms.empty()) {
            res.answer_text =
                "I need some keywords to search your files. Try asking "
                "with specific terms like filenames, extensions, or content snippets.";
            return res;
        }

        // Phase 1: Search-based RAG — scan the current directory tree
        // for files matching query terms, then synthesize an answer.
        // Uses stack-based DFS (recursive_directory_iterator is banned:
        // it crashed on deep trees in scanner after scanner).
        std::vector<std::pair<double, std::filesystem::path>> scored;
        std::error_code ec;
        int scanned = 0;
        const int MAX_SCAN = 2000;

        std::vector<std::filesystem::path> stack;
        stack.push_back(std::filesystem::current_path());
        while (!stack.empty() && scanned < MAX_SCAN) {
            auto dir = stack.back();
            stack.pop_back();
            std::vector<std::filesystem::path> entries;
            for (std::filesystem::directory_iterator it(dir, std::filesystem::directory_options::skip_permission_denied, ec), end;
                 it != end && !ec; it.increment(ec)) {
                if (it->is_directory(ec)) {
                    stack.push_back(it->path());
                } else if (it->is_regular_file(ec)) {
                    entries.push_back(it->path());
                }
            }
            for (const auto& entry : entries) {
                if (scanned >= MAX_SCAN) break;
                ++scanned;
                auto fn = entry.filename().string();
                auto content = read_file_preview(entry);
                double s = score_file(fn, content, terms);
                if (s > 0) {
                    scored.emplace_back(s, entry);
                }
            }
        }

        // Sort by score descending
        std::sort(scored.begin(), scored.end(),
                  [](const auto& a, const auto& b) { return a.first > b.first; });

        // Build response with citations
        if (scored.empty()) {
            res.answer_text =
                "I searched " + std::to_string(scanned) + " files but couldn't find "
                "anything matching \"" + query + "\". Try different keywords or "
                "navigate to a different folder.";
        } else {
            std::ostringstream ss;
            ss << "Found " << scored.size() << " relevant file"
               << (scored.size() > 1 ? "s" : "")
               << " for \"" << query << "\" (searched " << scanned << " files):\n\n";

            int shown = 0;
            for (const auto& [score, path] : scored) {
                if (shown >= 5) break;
                auto preview = read_file_preview(path, 200);
                std::string snippet;
                for (char c : preview) {
                    if (c == '\n' || c == '\r') snippet += ' ';
                    else if (c >= 32 && c < 127) snippet += c;
                    if (snippet.size() >= 120) break;
                }

                ss << (shown + 1) << ". " << path.filename().string()
                   << " (score: " << std::fixed << score << ")\n"
                   << "   " << path.parent_path().string() << "\n"
                   << "   \"" << snippet << "...\"\n\n";

                res.citations.push_back({path, snippet, score});
                ++shown;
            }

            if (scored.size() > 5) {
                ss << "And " << (scored.size() - 5) << " more files...\n";
            }

            res.answer_text = ss.str();
        }

        auto t1 = std::chrono::steady_clock::now();
        res.generation_time_sec = std::chrono::duration<double>(t1 - t0).count();
        return res;
    }

    OracleResponse summarize(const std::filesystem::path& file) override {
        std::cerr << "[OmniOracle] Summarizing file: " << file.string() << "\n";
        OracleResponse res;

        std::error_code ec;
        if (!std::filesystem::exists(file, ec)) {
            res.answer_text = "File not found: " + file.string();
            return res;
        }

        auto size = std::filesystem::file_size(file, ec);
        auto content = read_file_preview(file, 2048);

        // Extract lines and count
        std::istringstream ss(content);
        std::string line;
        int line_count = 0;
        std::map<std::string, int> word_freq;
        while (std::getline(ss, line)) {
            ++line_count;
            std::istringstream ls(line);
            std::string word;
            while (ls >> word) {
                std::transform(word.begin(), word.end(), word.begin(), ::tolower);
                if (word.size() > 3) word_freq[word]++;
            }
        }

        // Top words
        std::vector<std::pair<int, std::string>> top_words;
        for (const auto& [w, c] : word_freq) top_words.emplace_back(c, w);
        std::sort(top_words.begin(), top_words.end(), std::greater<>());

        std::ostringstream out;
        out << "Summary of " << file.filename().string() << ":\n"
            << "  Size: " << size << " bytes\n"
            << "  Lines (preview): " << line_count << "\n";

        if (!top_words.empty()) {
            out << "  Key terms: ";
            for (int i = 0; i < std::min(5, (int)top_words.size()); ++i) {
                out << top_words[i].second << " (" << top_words[i].first << "x)";
                if (i < 4 && i + 1 < (int)top_words.size()) out << ", ";
            }
            out << "\n";
        }

        // First few lines
        out << "\n  Preview:\n";
        std::istringstream ps(content);
        for (int i = 0; i < 5 && std::getline(ps, line); ++i) {
            out << "    " << line.substr(0, 100) << "\n";
        }

        res.answer_text = out.str();
        return res;
    }
};

static bool register_omni_oracle_guard = []() {
    Registry<IOmniOracle>::instance().add("default", []() {
        return std::make_unique<OmniOracleImpl>();
    });
    return true;
}();

void register_omni_oracle() { (void)register_omni_oracle_guard; }

} // namespace fo::core
