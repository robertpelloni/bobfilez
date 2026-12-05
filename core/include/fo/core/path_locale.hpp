#pragma once

#include <locale>
#include <mutex>

namespace fo::core {

// FileInfo paths travel as std::string. On Windows the default
// ANSI code page cannot represent names outside it (CJK, emoji):
// path.string() then throws "No mapping for the Unicode
// character exists", taking down whole commands for one file.
// Opt the process into the UTF-8 locale so narrow path
// conversions are UTF-8 (SQLite's native encoding) instead.
// Idempotent; failures keep the platform default. Called by
// Engine's constructor and by the C API's one-time provider
// registration (its scan/lint/search entries never construct
// an Engine, so without this they inherited the ANSI page).
inline void ensure_utf8_path_locale() {
    static std::once_flag once;
    std::call_once(once, []() {
        try { std::locale::global(std::locale(".UTF-8")); } catch (...) {}
    });
}

} // namespace fo::core
