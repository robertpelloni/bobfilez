#include "fo/core/duplicate_finders.hpp"
#include "fo/core/ads_cache.hpp"
#include "fo/core/operation_repository.hpp"
#include "fo/core/registry.hpp"
#include <algorithm>
#include <atomic>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace fo::core {

namespace {

// Bounded worker pool over an index range. Hashing is I/O-bound
// (sampled reads), so more than ~8 workers just thrash the disk —
// same cap as scanner_std and the search engine. fn(i) must be
// self-contained; write results to preallocated slots by index so
// output order never depends on completion order.
template <class Fn>
void parallel_for(size_t n, Fn&& fn) {
    if (n == 0) return;
    unsigned hw = std::thread::hardware_concurrency();
    if (hw == 0) hw = 2;
    size_t workers = std::min<size_t>({n, hw, 8});
    if (workers <= 1) {
        for (size_t i = 0; i < n; ++i) fn(i);
        return;
    }
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    pool.reserve(workers);
    for (size_t w = 0; w < workers; ++w) {
        pool.emplace_back([&] {
            for (;;) {
                size_t i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= n) break;
                fn(i);
            }
        });
    }
    for (auto& t : pool) t.join();
}

// Per-worker IHasher clones (the --threads precedent): the IHasher
// contract is stateless-per-call for shipped hashers, but a custom
// hasher may keep state, so each worker gets its own instance from the
// registry keyed by name(). If the hasher is not registry-registered
// (a hand-rolled test double), fall back to the shared instance behind
// a mutex so semantics never silently change.
class HasherPool {
public:
    explicit HasherPool(IHasher& shared) : shared_(shared) {}

    template <class Fn>
    void with_hasher(size_t worker, Fn&& fn) {
        std::unique_ptr<IHasher> local;
        {
            std::lock_guard<std::mutex> lk(m_);
            auto it = locals_.find(worker);
            if (it != locals_.end()) {
                local = std::move(it->second);
            } else {
                local = Registry<IHasher>::instance().create(shared_.name());
                if (!local) use_shared_ = true;
            }
        }
        if (local) {
            fn(*local);
            std::lock_guard<std::mutex> lk(m_);
            locals_[worker] = std::move(local);
            return;
        }
        // Unregistered hasher: serialize shared access.
        std::lock_guard<std::mutex> lk(shared_m_);
        fn(shared_);
    }

private:
    IHasher& shared_;
    std::mutex m_;
    std::mutex shared_m_;
    std::unordered_map<size_t, std::unique_ptr<IHasher>> locals_;
    bool use_shared_ = false;
};

} // namespace

std::vector<DuplicateGroup> SizeHashDuplicateFinder::group(const std::vector<FileInfo>& files, IHasher& hasher) {
    // Hardlink collapse (alias-boundary class): two names for one inode
    // are one file. Grouping them claims reclaimable bytes that unlinking
    // cannot free, so keep a single representative per file identity.
    std::vector<const FileInfo*> distinct;
    distinct.reserve(files.size());
    {
        std::unordered_map<std::string, bool> seen_ids;
        for (const auto& f : files) {
            auto id = OperationRepository::file_identity(std::filesystem::path(f.uri));
            if (!id.empty() && seen_ids.count(id)) continue;
            if (!id.empty()) seen_ids[id] = true;
            distinct.push_back(&f);
        }
    }

    // Size-first bucketing (the dupe_size_fast.cpp algorithm): only
    // same-size files can be duplicates, so only same-size candidates
    // pay for a hash read. Unknown sizes (UINTMAX_MAX sentinel) are not
    // groupable — skip them rather than bucketing garbage.
    std::map<std::uintmax_t, std::vector<const FileInfo*>> by_size;
    for (const auto* fp : distinct) {
        if (fp->size == static_cast<std::uintmax_t>(-1)) continue;
        by_size[fp->size].push_back(fp);
    }

    // Flatten candidates (buckets with >= 2 members) and hash them in
    // parallel. Results land in a slot per candidate so the grouping
    // below reads them back in input order: deterministic output.
    struct Candidate {
        std::uintmax_t size;
        const FileInfo* fi;
    };
    std::vector<Candidate> candidates;
    for (const auto& [size, bucket] : by_size) {
        if (bucket.size() < 2) continue;
        for (const auto* fi : bucket) candidates.push_back({size, fi});
    }

    std::vector<std::string> hashes(candidates.size());
    HasherPool pool(hasher);
    parallel_for(candidates.size(), [&](size_t i) {
        std::string h;
        if (use_ads_) {
            // ADS cache lookups are per-file NTFS stream I/O; safe to
            // run concurrently on distinct files.
            auto cached = ADSCache::get_hash(candidates[i].fi->uri, "fast64");
            if (cached) {
                h = *cached;
            } else {
                pool.with_hasher(i, [&](IHasher& hh) {
                    h = hh.fast64(std::filesystem::path(candidates[i].fi->uri));
                });
                ADSCache::set_hash(candidates[i].fi->uri, "fast64", h);
            }
        } else {
            pool.with_hasher(i, [&](IHasher& hh) {
                h = hh.fast64(std::filesystem::path(candidates[i].fi->uri));
            });
        }
        hashes[i] = std::move(h);
    });

    // Group by (size, fast64). std::map keeps emission order sorted by
    // (size, hash); within a group, candidates keep input order because
    // the parallel pass only wrote hash strings, never reordered.
    std::map<std::pair<std::uintmax_t, std::string>, std::vector<FileInfo>> grouped;
    for (size_t i = 0; i < candidates.size(); ++i) {
        grouped[{candidates[i].size, hashes[i]}].push_back(*candidates[i].fi);
    }

    std::vector<DuplicateGroup> result;
    for (const auto& [key, val] : grouped) {
        if (val.size() > 1) {
            result.push_back({key.first, key.second, val});
        }
    }

    return result;
}

namespace {

bool compare_files(const std::filesystem::path& p1, const std::filesystem::path& p2) {
    std::ifstream f1(p1, std::ifstream::binary | std::ifstream::ate);
    std::ifstream f2(p2, std::ifstream::binary | std::ifstream::ate);

    if (f1.fail() || f2.fail()) {
        return false; // File could not be opened
    }

    if (f1.tellg() != f2.tellg()) {
        return false; // File sizes differ
    }

    f1.seekg(0, std::ifstream::beg);
    f2.seekg(0, std::ifstream::beg);

    std::istreambuf_iterator<char> begin1(f1);
    std::istreambuf_iterator<char> begin2(f2);

    std::istreambuf_iterator<char> end;

    return std::equal(begin1, end, begin2, end);
}

} // namespace

std::vector<DuplicateGroup> SizeHashByteDuplicateFinder::group(const std::vector<FileInfo>& files, IHasher& hasher) {
    auto initial_groups = SizeHashDuplicateFinder().group(files, hasher);
    std::vector<DuplicateGroup> result;

    for (auto& group : initial_groups) {
        if (group.files.size() <= 1) continue;

        // Byte-verify each member against the group's first file.
        // Comparisons are independent I/O, so run them in parallel and
        // mark matches by index; membership order stays input order.
        std::vector<char> match(group.files.size(), 0);
        match[0] = 1;
        parallel_for(group.files.size() - 1, [&](size_t i) {
            const auto& ref = group.files[0];
            const auto& cand = group.files[i + 1];
            if (compare_files(std::filesystem::path(ref.uri), std::filesystem::path(cand.uri))) {
                match[i + 1] = 1;
            }
        });

        std::vector<FileInfo> verified_files;
        for (size_t i = 0; i < group.files.size(); ++i) {
            if (match[i]) verified_files.push_back(group.files[i]);
        }

        if (verified_files.size() > 1) {
            result.push_back({group.size, group.fast64, verified_files});
        }
    }

    return result;
}

}
