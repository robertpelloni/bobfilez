#pragma once

#include "fo/core/interfaces.hpp"

namespace fo::core {

// Size + fast64 duplicate finder. This is the canonical, consolidated
// implementation (2026-12-09): it absorbed the size-first bucketing and
// unknown-size filtering of the retired dupe_size_fast.cpp copy and the
// ADS-cache support of the former Engine::SizeHashDuplicateFinder nested
// class, and hashes same-size candidates on a bounded worker pool.
//
// Output is deterministic: groups are ordered by (size, fast64) and keep
// input order within each group, independent of hash completion order.
class SizeHashDuplicateFinder : public IDuplicateFinder {
public:
    // use_ads: serve fast64 values from the NTFS ADS hash cache when
    // present, and populate it on miss (Engine::find_duplicates passes
    // EngineConfig::use_ads_cache here).
    explicit SizeHashDuplicateFinder(bool use_ads = false) : use_ads_(use_ads) {}
    std::string name() const override { return "size_hash"; }
    std::vector<DuplicateGroup> group(const std::vector<FileInfo>& files, IHasher& hasher) override;

private:
    bool use_ads_ = false;
};

// Size + fast64 + byte-by-byte verification: candidate groups from
// SizeHashDuplicateFinder are confirmed by full-content comparison
// against each group's first file, weeding out fast64 hash collisions.
class SizeHashByteDuplicateFinder : public IDuplicateFinder {
public:
    std::string name() const override { return "size_hash_byte"; }
    std::vector<DuplicateGroup> group(const std::vector<FileInfo>& files, IHasher& hasher) override;
};

}
