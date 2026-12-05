#pragma once

// Portable CRT shims — one place for the MSVC-secure-CRT quirks
// (C4996 deprecations) so call sites stay warning-free and portable.

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

namespace fo::core {

// Drop-in `getenv` replacement. MSVC deprecates getenv ("use
// _dupenv_s"), but _dupenv_s is Windows-only. Same contract:
// nullptr when unset, result valid until the next env_lookup
// call on the same thread.
inline const char* env_lookup(const char* name) {
#ifdef _WIN32
    thread_local std::string buf;
    char* value = nullptr;
    std::size_t len = 0;
    if (_dupenv_s(&value, &len, name) == 0 && value != nullptr) {
        // _dupenv_s mallocs the buffer and the caller owns it; wrap
        // in a free-deleter unique_ptr so the ownership is RAII even
        // though the allocation contract is the CRT's.
        std::unique_ptr<char, decltype(&std::free)> owned(value, &std::free);
        buf = owned.get();
        return buf.c_str();
    }
    return nullptr;
#else
    return std::getenv(name);
#endif
}

} // namespace fo::core

// Drop-in `sscanf` replacement. sscanf_s is a safe alias for the
// numeric-only formats this codebase parses (dates, versions); it
// would need per-buffer sizes for %s, so do NOT extend this alias
// to string-scan formats — rewrite those sites with counted APIs.
#ifdef _WIN32
#define fo_sscanf sscanf_s
#else
#define fo_sscanf sscanf
#endif
