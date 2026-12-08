#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include "fo/core/rule_engine.hpp"

// libFuzzer entry point — RuleEngine surface coverage (v6.5.159).
//
// The original target only fed apply_rules' template expansion, which
// kept the corpus at ~4 units / 43 features: mutations could not reach
// the interesting parsers. This target splits one input across the
// engine's four real surfaces so the mutator can discover syntax the
// validators and YAML loader actually parse:
//
//   1. validate_template   — the template grammar validator itself
//   2. expand_template     — direct expansion on a fuzzed template
//   3. apply_rules x N     — multi-rule tag matching (fuzzed tag sets)
//   4. load_rules_from_yaml— the YAML rule loader (highest crash yield:
//                            a full parser on raw fuzzed bytes)
//
// Exceptions are expected and safe (malformed templates are rejected
// by design); sanitizer failures are the bug signal.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *Data, size_t Size) {
    if (Size < 2) return 0;

    // Deterministic split: first byte = which surface gets the rest.
    const uint8_t selector = Data[0];
    const std::string payload(reinterpret_cast<const char*>(Data + 1), Size - 1);

    try {
        fo::core::RuleEngine engine;

        fo::core::FileInfo file;
        file.uri = "C:/dummy/test/image.jpg";
        file.size = 1048576;

        switch (selector % 4) {
        case 0: {
            // 1. Validator on raw fuzzed bytes.
            (void)fo::core::RuleEngine::validate_template(payload);
            break;
        }
        case 1: {
            // 2. Expansion via the public path: apply_rules invokes the
            // (private) expand_template internally, so a single rule
            // with a fuzzed template reaches the same code. Tags split
            // on NUL bytes embedded in the payload so the mutator
            // controls both the template and the tag set.
            std::vector<std::string> tags;
            size_t start = 0;
            while (start <= payload.size()) {
                size_t nul = payload.find('\0', start);
                if (nul == std::string::npos) {
                    tags.push_back(payload.substr(start));
                    break;
                }
                tags.push_back(payload.substr(start, nul - start));
                start = nul + 1;
            }
            fo::core::OrganizationRule r{"FuzzExpand", "FUZZ_TAG", payload};
            engine.add_rule(r);
            (void)engine.apply_rules(file, tags);
            break;
        }
        case 2: {
            // 3. Multi-rule matching: two rules whose tags come from the
            // fuzzed payload, exercised through the real dispatch path.
            std::vector<std::string> tags = {payload, payload.substr(0, payload.size() / 2)};
            fo::core::OrganizationRule r1{"FuzzRuleA", payload, payload};
            fo::core::OrganizationRule r2{"FuzzRuleB", payload.substr(0, 8), payload};
            engine.add_rule(r1);
            engine.add_rule(r2);
            (void)engine.apply_rules(file, tags);
            break;
        }
        case 3: {
            // 4. YAML loader: write the fuzzed bytes to a temp file and
            // let the real parser chew on them. Fixed name + truncate:
            // the harness runs one input at a time per process.
            auto tmp = std::filesystem::temp_directory_path() / "fo_fuzz_rules.yaml";
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
            }
            (void)engine.load_rules_from_yaml(tmp);
            std::error_code ec;
            std::filesystem::remove(tmp, ec);
            break;
        }
        }
    } catch (...) {
        // Malformed-input exceptions are the documented contract.
    }

    return 0;
}
