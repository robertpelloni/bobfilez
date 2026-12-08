#pragma once

#include "types.hpp"
#include <string>
#include <vector>
#include <optional>

namespace fo::core {

enum class LintType {
    EmptyFile,
    EmptyDirectory,
    BrokenSymlink,
    TemporaryFile,
    HiddenFile,         // Files starting with '.' or '$' that may be system artifacts
    DuplicateName,      // Same filename exists in multiple directories
    LargeFile,          // Files exceeding a configurable size threshold
    DeepNesting,        // Directories nested beyond a threshold
    // Windows filename hazards (v6.5.156): the same classes organize
    // REFUSES to write (see OrganizeRefuses* tests) are detectable on
    // existing trees. A lint finding here is a file that some tools can
    // read but Win32 itself mishandles — exactly the class where a move
    // "goes somewhere the journal does not say".
    ReservedName,       // DOS device names (CON, PRN, AUX, NUL, COM1-9, LPT1-9)
    TrailingDotSpace,   // Path segment ends in '.' or ' ' — Win32 strips it silently
    LongPath,           // Absolute path past the MAX_PATH-era 259-char class
};

// Pure predicates, exposed for direct unit testing: the filesystem
// cannot faithfully CREATE these hazards through normal APIs (Win32
// normalizes "bad." to "bad" and refuses CON.txt outright), so the
// rules must be provable without fixture files.
inline bool is_reserved_windows_name(const std::string& segment) {
    // The reservation applies to the base name up to the first dot:
    // "CON" and "CON.txt" both collide with the console device.
    std::string base = segment.substr(0, segment.find('.'));
    std::string upper;
    upper.reserve(base.size());
    for (char c : base) upper.push_back(static_cast<char>(::toupper(static_cast<unsigned char>(c))));
    if (upper == "CON" || upper == "PRN" || upper == "AUX" || upper == "NUL") return true;
    if (upper.size() == 4 && (upper.rfind("COM", 0) == 0 || upper.rfind("LPT", 0) == 0) &&
        upper[3] >= '1' && upper[3] <= '9') {
        return true;
    }
    return false;
}

inline bool has_trailing_dot_or_space(const std::string& segment) {
    return !segment.empty() && (segment.back() == '.' || segment.back() == ' ');
}

inline bool exceeds_max_path(const std::filesystem::path& p) {
    // 259 is the classic MAX_PATH ceiling excluding the terminating NUL.
    return p.string().size() > 259;
}

struct LintResult {
    std::filesystem::path path;
    LintType type;
    std::string details;
};

class ILinter {
public:
    virtual ~ILinter() = default;
    virtual std::string name() const = 0;
    virtual std::vector<LintResult> lint(const std::vector<std::filesystem::path>& roots) = 0;
};

} // namespace fo::core
