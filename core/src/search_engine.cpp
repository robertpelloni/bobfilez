/// @file search_engine.cpp
/// @brief Implementation of the comprehensive filename and content search engine.
///
/// Handles multi-threaded recursive directory scanning, PCRE2/std::regex content
/// matching, attribute filtering, and live progress reporting.

#include "fo/core/search_interface.hpp"
#include "fo/core/database.hpp"
// Crash-window checkpoints for the replace path (Phase A fault harness):
// same mechanism as organize.* / delete.* / vault.* — FO_FAULT_AT=<name>
// _Exit(70)s at the named point so tests can kill mid-operation.
#include "fo/core/fault_injection.hpp"
#include <fstream>
#include <algorithm>
#include <thread>
#include <mutex>
#include <atomic>
#include <optional>
#include <queue>
#include <iostream>

namespace fo::core {

struct SearchEngine::Impl {
    std::atomic<bool> cancelled_{false};
    std::mutex mtx_;
    std::vector<SearchResult> all_results_;
    int files_scanned_ = 0;

    // Filters
    std::regex filename_regex_;
    std::regex content_regex_;
    
    void compile_regexes(const SearchOptions& opts) {
        if (!opts.query.empty() && opts.match_mode == SearchOptions::MatchMode::Regex) {
            auto flags = std::regex_constants::ECMAScript;
            if (!opts.case_sensitive) flags |= std::regex_constants::icase;
            std::string q = opts.whole_word ? ("\\b" + opts.query + "\\b") : opts.query;
            filename_regex_ = std::regex(q, flags);
        }
        
        if (opts.search_content && !opts.content_query.empty() && opts.content_match_mode == SearchOptions::MatchMode::Regex) {
            auto flags = std::regex_constants::ECMAScript;
            if (!opts.content_case_sensitive) flags |= std::regex_constants::icase;
            std::string q = opts.content_whole_word ? ("\\b" + opts.content_query + "\\b") : opts.content_query;
            content_regex_ = std::regex(q, flags);
        }
    }
    
    // Glob match helper
    static bool glob_match(const std::string& pattern, const std::string& text, bool case_sensitive = false) {
        std::string p = pattern;
        std::string t = text;
        if (!case_sensitive) {
            std::transform(p.begin(), p.end(), p.begin(), ::tolower);
            std::transform(t.begin(), t.end(), t.begin(), ::tolower);
        }

        size_t n = t.size();
        size_t m = p.size();
        std::vector<std::vector<bool>> dp(n + 1, std::vector<bool>(m + 1, false));
        dp[0][0] = true;
        for (size_t j = 1; j <= m; j++) {
            if (p[j-1] == '*') dp[0][j] = dp[0][j-1];
        }
        for (size_t i = 1; i <= n; i++) {
            for (size_t j = 1; j <= m; j++) {
                if (p[j-1] == t[i-1] || p[j-1] == '?') dp[i][j] = dp[i-1][j-1];
                else if (p[j-1] == '*') dp[i][j] = dp[i-1][j] || dp[i][j-1];
            }
        }
        return dp[n][m];
    }
};

bool SearchEngine::matches_filename(const std::filesystem::path& path, const SearchOptions& opts) const {
    std::string name = opts.match_path ? path.string() : path.filename().string();
    
    if (!opts.case_sensitive) {
        std::transform(name.begin(), name.end(), name.begin(), ::tolower);
    }
    
    bool matched = false;
    
    if (opts.query.empty()) {
        matched = true; // Match all if empty
    } else if (opts.match_mode == SearchOptions::MatchMode::Literal) {
        std::string q = opts.case_sensitive ? opts.query : opts.query;
        if (!opts.case_sensitive) std::transform(q.begin(), q.end(), q.begin(), ::tolower);
        
        if (opts.whole_word) {
            // Rough whole-word literal
            size_t pos = name.find(q);
            if (pos != std::string::npos) {
                bool left_ok = (pos == 0 || !std::isalnum(name[pos - 1]));
                bool right_ok = (pos + q.length() == name.length() || !std::isalnum(name[pos + q.length()]));
                matched = left_ok && right_ok;
            }
        } else {
            matched = name.find(q) != std::string::npos;
        }
    } else if (opts.match_mode == SearchOptions::MatchMode::Regex) {
        matched = std::regex_search(name, impl_->filename_regex_);
    } else if (opts.match_mode == SearchOptions::MatchMode::Wildcard) {
        std::string q = opts.case_sensitive ? opts.query : opts.query;
        if (!opts.case_sensitive) std::transform(q.begin(), q.end(), q.begin(), ::tolower);
        matched = Impl::glob_match(q, name, opts.case_sensitive);
    }
    
    return opts.invert_match ? !matched : matched;
}

bool SearchEngine::matches_attributes(const std::filesystem::path& path, const SearchOptions& opts) const {
    std::error_code ec;
    
    // Extensions
    if (!opts.include_extensions.empty()) {
        std::string ext = path.extension().string();
        if (!ext.empty() && ext[0] == '.') ext = ext.substr(1);
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        
        if (std::find(opts.include_extensions.begin(), opts.include_extensions.end(), ext) == opts.include_extensions.end())
            return false;
    }
    
    // Size
    if (opts.size_filter.enabled && std::filesystem::is_regular_file(path, ec)) {
        auto sz = std::filesystem::file_size(path, ec);
        if (ec || sz < opts.size_filter.min_bytes || sz > opts.size_filter.max_bytes) return false;
    }
    
    // Date
    if (opts.date_filter.enabled) {
        auto mtime = std::filesystem::last_write_time(path, ec);
        if (ec) return false;
        auto sys_tp = std::chrono::clock_cast<std::chrono::system_clock>(mtime);
        if (sys_tp < opts.date_filter.from || sys_tp > opts.date_filter.to) return false;
    }
    
    return true;
}

std::vector<ContentMatch> SearchEngine::search_content(const std::filesystem::path& path, const SearchOptions& opts) const {
    std::vector<ContentMatch> matches;
    std::ifstream file(path, std::ios::binary);
    if (!file) return matches;

    std::string line;
    int64_t line_num = 1;
    int64_t byte_offset = 0;
    
    std::string q = opts.content_case_sensitive ? opts.content_query : opts.content_query;
    if (!opts.content_case_sensitive && opts.content_match_mode != SearchOptions::MatchMode::Regex) {
        std::transform(q.begin(), q.end(), q.begin(), ::tolower);
    }

    while (std::getline(file, line)) {
        if (impl_->cancelled_) break;
        
        std::string search_line = line;
        if (!opts.content_case_sensitive && opts.content_match_mode != SearchOptions::MatchMode::Regex) {
            std::transform(search_line.begin(), search_line.end(), search_line.begin(), ::tolower);
        }

        bool matched = false;
        size_t match_pos = 0;
        size_t match_len = 0;

        if (opts.content_match_mode == SearchOptions::MatchMode::Literal) {
            // Honor content_whole_word in literal mode too (only the
            // regex path embedded \b, so --whole-word was silently
            // ignored for the default literal content search). Scan
            // occurrences until one sits on word boundaries.
            auto is_word_char = [](char c) {
                return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
            };
            size_t search_from = 0;
            while (search_from <= search_line.size()) {
                size_t pos = search_line.find(q, search_from);
                if (pos == std::string::npos) break;
                bool boundary_ok = true;
                if (opts.content_whole_word) {
                    bool left_ok = (pos == 0 || !is_word_char(search_line[pos - 1]));
                    bool right_ok = (pos + q.length() == search_line.length() ||
                                     !is_word_char(search_line[pos + q.length()]));
                    boundary_ok = left_ok && right_ok;
                }
                if (boundary_ok) {
                    matched = true;
                    match_pos = pos;
                    match_len = q.length();
                    break;
                }
                search_from = pos + 1;
            }
        } else if (opts.content_match_mode == SearchOptions::MatchMode::Regex) {
            std::smatch sm;
            if (std::regex_search(search_line, sm, impl_->content_regex_)) {
                matched = true;
                match_pos = sm.position();
                match_len = sm.length();
            }
        }

        if (matched) {
            ContentMatch cm;
            cm.line_number = line_num;
            cm.column = match_pos + 1;
            cm.byte_offset = byte_offset + match_pos;
            cm.line_text = line; // original case
            cm.match_text = line.substr(match_pos, match_len);
            matches.push_back(std::move(cm));
            
            if (opts.first_match_only) break;
        }

        byte_offset += line.length() + 1; // +1 for newline
        line_num++;
    }

    return matches;
}

bool SearchEngine::should_ignore(const std::filesystem::path& path, const SearchOptions& opts) const {
    // One chokepoint for the exclusion family (grepWin/dnGrep
    // parity): exclude_patterns glob the entry NAME, exclude_dirs
    // match any path component (pruning whole subtrees at the dir
    // level), exclude_extensions match the extension, and
    // include_dirs keeps only subtrees containing one of the listed
    // directory names. Comparisons are case-insensitive so Windows
    // paths behave like the rest of the engine.
    const std::string name = path.filename().string();
    std::string name_lc = name;
    std::transform(name_lc.begin(), name_lc.end(), name_lc.begin(), ::tolower);

    for (const auto& pat : opts.exclude_patterns) {
        if (Impl::glob_match(pat, name_lc, false)) return true;
    }

    if (!opts.exclude_extensions.empty()) {
        std::string ext = path.extension().string();
        if (!ext.empty() && ext[0] == '.') ext = ext.substr(1);
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        for (const auto& e : opts.exclude_extensions) {
            std::string ee = e;
            if (!ee.empty() && ee[0] == '.') ee = ee.substr(1);
            std::transform(ee.begin(), ee.end(), ee.begin(), ::tolower);
            if (ext == ee) return true;
        }
    }

    auto any_component = [](const std::filesystem::path& p,
                            const std::vector<std::string>& names) {
        for (const auto& comp : p) {
            std::string c = comp.string();
            std::transform(c.begin(), c.end(), c.begin(), ::tolower);
            for (const auto& n : names) {
                std::string nn = n;
                std::transform(nn.begin(), nn.end(), nn.begin(), ::tolower);
                if (c == nn) return true;
            }
        }
        return false;
    };

    if (!opts.exclude_dirs.empty() && any_component(path, opts.exclude_dirs))
        return true;

    if (!opts.include_dirs.empty() && !any_component(path, opts.include_dirs))
        return true;

    return false;
}

std::vector<SearchResult> SearchEngine::search(const SearchOptions& opts, SearchProgressCb progress_cb) {
    impl_ = std::make_unique<Impl>();
    impl_->compile_regexes(opts);

    if (opts.use_index && !opts.search_content) {
        // Try searching SQLite index for "Everything"-style speed
        try {
            // Placeholder: real implementation query 'files' table with LIKE or FTS5
            // std::string sql = "SELECT path, size, mtime FROM files WHERE path LIKE ...";
        } catch (...) {}
    }

    // Queue for BFS directory traversal (fall back to disk scan or
    // if content search needed). Entries carry their depth below
    // the search root: contents of a root sit at depth 0, so
    // max_depth=0 scans root-level entries only (find -maxdepth 1).
    std::queue<std::pair<std::filesystem::path, int>> dirs;
    for (const auto& root : opts.search_roots) {
        std::error_code rec;
        if (std::filesystem::exists(root, rec) && !rec) {
            if (std::filesystem::is_directory(root, rec)) {
                dirs.push({root, 0});
            } else if (matches_filename(root, opts) && matches_attributes(root, opts) &&
                       !should_ignore(root, opts)) {
                SearchResult sr;
                sr.path = root;
                sr.size = std::filesystem::file_size(root, rec);
                if (rec) continue;
                if (opts.search_content) {
                    sr.matches = search_content(root, opts);
                    sr.match_count = static_cast<int>(sr.matches.size());
                    if (!sr.matches.empty()) impl_->all_results_.push_back(std::move(sr));
                } else {
                    impl_->all_results_.push_back(std::move(sr));
                }
                impl_->files_scanned_++;
            }
        }
    }

    // Attribute-filter shorthand: when the caller pinned
    // is_directory, only directories become results (and files are
    // skipped entirely); when pinned false, only non-directories.
    // Unset keeps the historical behavior (regular files only).
    const bool want_dirs =
        opts.attr_filter.is_directory.has_value() && *opts.attr_filter.is_directory;
    const bool want_files =
        !opts.attr_filter.is_directory.has_value() || !*opts.attr_filter.is_directory;

    // Phase 1 (serial walk): enumerate and classify entries. Only
    // traversal-affecting decisions live here (symlink policy,
    // should_ignore subtree pruning, depth gate); everything pure —
    // filename matching, attribute filters, content grep — is deferred
    // to the parallel phase. The walk itself was measured at 76s over
    // 33k dirs / 20k files and the inline content grep added 360s
    // (v6.5.165 baseline): both were serial, and num_threads existed in
    // SearchOptions but nothing read it.
    struct Candidate {
        std::filesystem::path path;
        std::uintmax_t size = 0;
        bool is_dir = false;
    };
    std::vector<Candidate> cands;
    std::vector<std::optional<SearchResult>> slots;

    while (!dirs.empty() && !impl_->cancelled_) {
        auto [current_dir, dir_depth] = dirs.front();
        dirs.pop();
        
        // Manual iterator with error codes: the range-for
        // form throws on increment when an entry vanishes or a
        // subtree denies access mid-walk.
        std::error_code ec;
        for (std::filesystem::directory_iterator it(current_dir, ec), end;
             it != end; it.increment(ec)) {
            if (ec) { ec.clear(); break; }
            const auto& entry = *it;
            if (impl_->cancelled_) break;

            impl_->files_scanned_++;
            if (progress_cb && impl_->files_scanned_ % 100 == 0) {
                progress_cb(impl_->files_scanned_, static_cast<int>(impl_->all_results_.size()), entry.path());
            }

            // Symlink policy: unless follow_symlinks is set, a
            // symlinked entry is neither a result nor a recursion
            // target (prevents cycles and double counting).
            std::error_code sec;
            const bool is_link = entry.is_symlink(sec) && !sec;
            if (is_link && !opts.follow_symlinks) continue;
            // attr_filter.is_symlink pins the attribute when set.
            if (opts.attr_filter.is_symlink.has_value() &&
                *opts.attr_filter.is_symlink != is_link) continue;

            std::error_code fec;
            if (entry.is_directory(fec) && !fec) {
                if (should_ignore(entry.path(), opts)) continue; // prunes the subtree
                cands.push_back({entry.path(), 0, true});
                // Depth gate: a directory one level below the
                // current one is reachable only within max_depth.
                if (opts.recursive &&
                    (opts.max_depth < 0 || dir_depth + 1 <= opts.max_depth)) {
                    dirs.push({entry.path(), dir_depth + 1});
                }
            } else if (entry.is_regular_file(fec) && !fec) {
                if (should_ignore(entry.path(), opts)) continue;
                std::error_code zec;
                const auto sz = entry.file_size(zec);
                if (zec) continue;
                cands.push_back({entry.path(), sz, false});
            }
        }
    }
    slots.resize(cands.size());

    // Phase 2 (parallel match + grep): per-candidate work is pure
    // (const regexes + local state), so workers need no locks; each
    // writes only its own slot, which keeps the walk's result order
    // when flattened below. `accepted` gives lock-free early skip once
    // max_results is reached (the old walk broke early on the same cap).
    const int workers = std::max(1, opts.num_threads > 0
                                        ? opts.num_threads
                                        : static_cast<int>(std::thread::hardware_concurrency()));
    std::atomic<size_t> next{0};
    std::atomic<int> accepted{0};
    const auto worker_fn = [&] {
        while (!impl_->cancelled_) {
            if (opts.max_results > 0 && accepted.load(std::memory_order_relaxed) >= opts.max_results) return;
            const size_t i = next.fetch_add(1, std::memory_order_relaxed);
            if (i >= cands.size()) return;
            const auto& c = cands[i];
            SearchResult sr;
            sr.path = c.path;
            if (c.is_dir) {
                if (!want_dirs || !matches_filename(c.path, opts) || !matches_attributes(c.path, opts)) continue;
                sr.is_directory = true;
                sr.size = 0;
                slots[i] = std::move(sr);
                accepted.fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            if (!want_files) continue;
            if (!matches_filename(c.path, opts) || !matches_attributes(c.path, opts)) continue;
            sr.size = c.size;
            if (opts.search_content) {
                sr.matches = search_content(c.path, opts);
                sr.match_count = static_cast<int>(sr.matches.size());
                if (sr.matches.empty()) continue; // content mode: no match, no result
            }
            slots[i] = std::move(sr);
            accepted.fetch_add(1, std::memory_order_relaxed);
        }
    };
    {
        std::vector<std::thread> pool;
        pool.reserve(static_cast<size_t>(workers));
        for (int w = 0; w < workers; ++w) pool.emplace_back(worker_fn);
        for (auto& t : pool) t.join();
    }

    // Merge in walk order (deterministic output regardless of which
    // worker finished first), honoring the cap exactly.
    for (auto& slot : slots) {
        if (!slot) continue;
        if (opts.max_results > 0 &&
            impl_->all_results_.size() >= static_cast<size_t>(opts.max_results)) break;
        impl_->all_results_.push_back(std::move(*slot));
    }

    return impl_->all_results_;
}

SearchEngine::SearchEngine() = default;
SearchEngine::~SearchEngine() = default;

void SearchEngine::cancel() {
    if (impl_) impl_->cancelled_ = true;
}

bool SearchEngine::is_running() const {
    return impl_ && !impl_->cancelled_;
}

// ───────────────────────────── Find and replace ────────────────────────────//

namespace {

/// Apply find/replace to an in-memory buffer, honoring the same
/// match-mode semantics as search (literal substring, regex, and
/// whole-word boundaries; case-insensitive by default).
///
/// Whole-word uses the same alnum-boundary rule as
/// SearchEngine::matches_filename so search hits and replace hits
/// can never disagree on what "the same match" means.
///
/// @return number of replacements made (would be made in dry-run).
int apply_replacements(std::string& text, const ReplaceOptions& opts) {
    if (opts.find_pattern.empty()) return 0;

    const bool replace_all = opts.replace_all_in_file;

    if (opts.match_mode == SearchOptions::MatchMode::Regex) {
        auto flags = std::regex_constants::ECMAScript;
        if (!opts.case_sensitive) flags |= std::regex_constants::icase;
        std::regex re(opts.find_pattern, flags);
        if (replace_all) {
            auto begin = std::sregex_iterator(text.begin(), text.end(), re);
            auto end = std::sregex_iterator();
            int count = static_cast<int>(std::distance(begin, end));
            if (count > 0) {
                text = std::regex_replace(text, re, opts.replace_with,
                                          std::regex_constants::format_default);
            }
            return count;
        }
        std::smatch m;
        if (std::regex_search(text, m, re)) {
            text = m.prefix().str() + m.format(opts.replace_with) + m.suffix().str();
            return 1;
        }
        return 0;
    }

    // Literal (Wildcard has no meaning for content matching — treat
    // the pattern as a literal, same as search_content does).
    std::string hay = text;
    std::string needle = opts.find_pattern;
    if (!opts.case_sensitive) {
        std::transform(hay.begin(), hay.end(), hay.begin(), ::tolower);
        std::transform(needle.begin(), needle.end(), needle.begin(), ::tolower);
    }
    if (needle.empty()) return 0;

    std::string out;
    out.reserve(text.size());
    size_t pos = 0, last = 0;
    int count = 0;
    while ((pos = hay.find(needle, pos)) != std::string::npos) {
        if (opts.whole_word) {
            const bool left_ok =
                (pos == 0 || !std::isalnum(static_cast<unsigned char>(hay[pos - 1])));
            const bool right_ok =
                (pos + needle.size() == hay.size() ||
                 !std::isalnum(static_cast<unsigned char>(hay[pos + needle.size()])));
            if (!(left_ok && right_ok)) {
                pos += needle.size();
                continue;
            }
        }
        out.append(text, last, pos - last);
        out.append(opts.replace_with);
        pos += needle.size();
        last = pos;
        ++count;
        if (!replace_all) break;
    }
    out.append(text, last, std::string::npos);
    text.swap(out);
    return count;
}

} // namespace

std::vector<ReplaceResult> SearchEngine::replace_in_files(
    const std::vector<SearchResult>& files,
    const ReplaceOptions& opts,
    std::function<void(int, int)> progress_cb)
{
    std::vector<ReplaceResult> results;
    results.reserve(files.size());
    const int total = static_cast<int>(files.size());
    int done = 0;

    for (const auto& f : files) {
        ReplaceResult rr;
        rr.path = f.path;

        std::ifstream in(f.path, std::ios::binary);
        if (!in) {
            rr.error = "cannot open for reading";
            results.push_back(std::move(rr));
            if (progress_cb) progress_cb(++done, total);
            continue;
        }
        std::string text((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
        in.close();

        rr.replacements_made = apply_replacements(text, opts);

        // Preview only: report the count but never touch disk —
        // no backup, no write. Same dry-run promise as the rest of
        // the engine.
        if (opts.dry_run) {
            rr.success = true;
            results.push_back(std::move(rr));
            if (progress_cb) progress_cb(++done, total);
            continue;
        }

        if (rr.replacements_made == 0) {
            rr.success = true; // nothing to do is not a failure
            results.push_back(std::move(rr));
            if (progress_cb) progress_cb(++done, total);
            continue;
        }

        // Backup BEFORE modifying: undo_replace must be able to
        // restore the exact original bytes even if the write below
        // is interrupted.
        if (opts.backup_files) {
            std::filesystem::path bak = f.path;
            bak += opts.backup_extension;
            std::error_code ec;
            std::filesystem::copy_file(
                f.path, bak,
                std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                rr.error = "backup failed: " + ec.message();
                results.push_back(std::move(rr));
                if (progress_cb) progress_cb(++done, total);
                continue;
            }
            rr.backup_path = bak;
        }

        // Crash window 1: backup exists, content untouched. A kill here
        // must leave the original byte-identical (the .bak is redundant
        // but harmless) — replace is the last mutation family without
        // crash coverage until these checkpoints landed.
        fo::core::fault_checkpoint("replace.after-backup");

        std::ofstream out(f.path, std::ios::binary | std::ios::trunc);
        if (!out) {
            rr.error = "cannot open for writing";
        } else {
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
            rr.success = out.good();
            if (!rr.success) rr.error = "write failed";
        }

        // Crash window 2: content replaced, backup still on disk. A kill
        // here must leave the change recoverable via undo_replace from
        // the .bak — nothing may be lost in either window.
        fo::core::fault_checkpoint("replace.after-write");
        results.push_back(std::move(rr));
        if (progress_cb) progress_cb(++done, total);
    }
    return results;
}

bool SearchEngine::undo_replace(const std::vector<ReplaceResult>& results) {
    bool all_ok = true;
    for (const auto& r : results) {
        // Files with no backup were never modified (dry-run, zero
        // matches, or backup disabled) — nothing to restore.
        if (r.backup_path.empty()) continue;
        std::error_code ec;
        std::filesystem::copy_file(
            r.backup_path, r.path,
            std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            all_ok = false;
            continue; // keep the backup so a retry can still restore
        }
        std::filesystem::remove(r.backup_path, ec);
        if (ec) all_ok = false;
    }
    return all_ok;
}

} // namespace fo::core
