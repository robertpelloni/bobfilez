#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>
#include <memory>
#include <map>
#include <filesystem>
#include "fo/core/batch_rename_interface.hpp"

// libFuzzer entry point — BatchRenameEngine rule-chain surface (v6.5.162).
//
// The 15-rule rename chain is the second pure in-process parser surface
// in the engine: ReplaceRule (optionally regex) and RegexGroupsRule run
// std::regex on the rule text, InsertRule/TruncateRule do position math
// on fuzzed indices, CharacterMapRule rewrites multibyte strings. This
// target feeds fuzzed bytes into a 3-rule chain and pushes a fuzzed stem
// through the real `BatchRenameEngine::apply_rules` dispatch:
//
//   byte 0 bit 0-1 → ReplaceRule flavour (literal / regex / regex+whole-word)
//   byte 0 bit 2   → include RegexGroupsRule (pattern = payload)
//   byte 0 bit 3   → include TruncateRule (length = payload byte)
//   byte 1         → InsertRule position selector + index base
//   rest           → NUL-split into: stem, find, replace, pattern, template
//
// std::regex_error on malformed patterns is the documented contract
// (caught); sanitizer failures are the bug signal.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *Data, size_t Size) {
    if (Size < 3) return 0;

    const uint8_t flags = Data[0];
    const uint8_t pos_sel = Data[1];
    std::string payload(reinterpret_cast<const char*>(Data + 2), Size - 2);

    // NUL-split the payload into named parts (missing parts fall back
    // to slices so the mutator always feeds every field).
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= payload.size()) {
        size_t nul = payload.find('\0', start);
        if (nul == std::string::npos) {
            parts.push_back(payload.substr(start));
            break;
        }
        parts.push_back(payload.substr(start, nul - start));
        start = nul + 1;
    }
    auto part = [&](size_t i) -> std::string {
        if (i < parts.size()) return parts[i];
        // Deterministic fallback slice of the raw payload.
        return payload.substr((i * 7) % (payload.size() + 1));
    };

    try {
        std::vector<std::shared_ptr<fo::core::IRenameRule>> rules;

        auto repl = std::make_shared<fo::core::ReplaceRule>();
        repl->find = part(1);
        repl->replace = part(2);
        repl->use_regex = (flags & 0x03) != 0;
        repl->whole_word = (flags & 0x02) != 0;
        rules.push_back(repl);

        if (flags & 0x04) {
            auto groups = std::make_shared<fo::core::RegexGroupsRule>();
            groups->pattern = part(3);
            groups->output_template = part(4);
            rules.push_back(groups);
        }

        if (flags & 0x08) {
            auto trunc = std::make_shared<fo::core::TruncateRule>();
            // Field name checked against the header; length from a
            // payload byte keeps it in a sane range without an early
            // return (oversized lengths must stay reachable).
            trunc->max_length = static_cast<int>(Data[1] % 64);
            rules.push_back(trunc);
        }

        auto ins = std::make_shared<fo::core::InsertRule>();
        ins->text = part(2);
        switch (pos_sel % 5) {
        case 0: ins->position = fo::core::InsertRule::Position::Start; break;
        case 1: ins->position = fo::core::InsertRule::Position::End; break;
        case 2:
            ins->position = fo::core::InsertRule::Position::AtIndex;
            ins->index = static_cast<int>(pos_sel) - 128;  // negative spans count_from_end paths
            break;
        case 3: ins->position = fo::core::InsertRule::Position::BeforePattern; ins->pattern = part(3); break;
        case 4: ins->position = fo::core::InsertRule::Position::AfterPattern; ins->pattern = part(3); break;
        }
        rules.push_back(ins);

        (void)fo::core::BatchRenameEngine::apply_rules(
            part(0), rules, 0, std::filesystem::path("C:/dummy/") / part(0));
    } catch (...) {
        // Malformed-pattern exceptions are the documented contract.
    }

    return 0;
}
