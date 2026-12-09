#include "fo/core/engine.hpp"
#include "fo/core/path_locale.hpp"
#include "fo/core/duplicate_finders.hpp"
#include "fo/core/operation_repository.hpp"
#include "fo/core/ads_cache.hpp"
#include "fo/core/search_interface.hpp"
#include "fo/core/nexus_interface.hpp"
#include "fo/core/swarm_engine_interface.hpp"
#include <unordered_map>
#include <algorithm>
#include <iostream>
#include <locale>
#include <mutex>

namespace fo::core {

Engine::Engine(EngineConfig cfg)
    : cfg_(std::move(cfg))
    , scanner_(Registry<IFileScanner>::instance().create(cfg_.scanner))
    , hasher_(Registry<IHasher>::instance().create(cfg_.hasher))
    , file_repo_(db_manager_)
    , duplicate_repo_(db_manager_)
    , ignore_repo_(db_manager_)
    , session_repo_(db_manager_)
    , search_engine_(new SearchEngine())
{
    ensure_utf8_path_locale();
    db_manager_.open(cfg_.db_path);
    db_manager_.migrate();
}

Engine::~Engine() { delete search_engine_; }

SearchEngine& Engine::search_engine() { return *search_engine_; }

IHasher& Engine::hasher() {
    if (!hasher_) throw std::runtime_error("hasher not found: " + cfg_.hasher);
    return *hasher_;
}

// Lazy coordination services: constructed (and cross-wired) only
// when a caller actually asks for them, so plain file commands stay
// quiet and fast. Cross-wiring matches the old constructor order:
// sync gets the swarm + its "<db>_sync.db" storage path, autodev
// gets the sync service.
IOmniFlowEngine& Engine::omniflow_engine() {
    if (!omniflow_) omniflow_ = Registry<IOmniFlowEngine>::instance().get_shared("default");
    return *omniflow_;
}

IOmniClerkEngine& Engine::omniclerk_engine() {
    if (!omniclerk_) omniclerk_ = Registry<IOmniClerkEngine>::instance().create("default");
    return *omniclerk_;
}

IOmniOracle& Engine::omni_oracle() {
    if (!oracle_) oracle_ = Registry<IOmniOracle>::instance().create("default");
    return *oracle_;
}

ISwarmEngine& Engine::swarm_engine() {
    if (!swarm_) swarm_ = Registry<ISwarmEngine>::instance().create("default");
    return *swarm_;
}

IAutonomousSyncService& Engine::sync_service() {
    if (!sync_) {
        sync_ = Registry<IAutonomousSyncService>::instance().create("default");
        if (sync_) {
            (void)swarm_engine();
            sync_->set_swarm_engine(swarm_);
            std::filesystem::path main_db(cfg_.db_path);
            auto sync_db = main_db.parent_path() / (main_db.stem().string() + "_sync.db");
            sync_->set_storage_path(sync_db);
        }
    }
    return *sync_;
}

IAutonomousDevProtocol& Engine::autodev_protocol() {
    if (!autodev_) {
        autodev_ = Registry<IAutonomousDevProtocol>::instance().get_shared("default");
        if (autodev_) {
            (void)sync_service();
            autodev_->set_sync_service(sync_);
        }
    }
    return *autodev_;
}

INexus& Engine::nexus() {
    if (!nexus_) nexus_ = Registry<INexus>::instance().get_shared("default");
    return *nexus_;
}

Engine::AutonomousHealth Engine::get_autonomous_health() {
    AutonomousHealth health = {0, 0.0, 0, false, 0};
    // Read the Nexus metric hub (cheap, silent) but never construct
    // scaffold services just to report health: swarm node count only
    // reflects a swarm that some earlier caller already started.
    auto metrics = nexus().get_performance_snapshot();
    
    if (metrics.count("OmniFlow.ExecutionCount")) {
        health.total_workflows_executed = static_cast<uint64_t>(metrics["OmniFlow.ExecutionCount"]);
    }
    if (metrics.count("OmniFlow.LastExecutionDuration")) {
        health.avg_workflow_duration = metrics["OmniFlow.LastExecutionDuration"];
    }
    if (metrics.count("SyncService.UploadCount")) {
        health.total_sync_uploads = static_cast<uint64_t>(metrics["SyncService.UploadCount"]);
    }
    if (metrics.count("SyncService.LiveValidationSuccess")) {
        health.last_live_validation_success = (metrics["SyncService.LiveValidationSuccess"] > 0.5);
    }

    if (swarm_) {
        health.active_swarm_nodes = static_cast<int>(swarm_->get_active_nodes().size());
    }

    return health;
}

std::vector<FileInfo> Engine::scan(const std::vector<std::filesystem::path>& roots,
                                   const std::vector<std::string>& include_exts,
                                   bool follow_symlinks,
                                   bool prune) {
    if (!scanner_) throw std::runtime_error("scanner not found: " + cfg_.scanner);
    
    int64_t session_id = session_repo_.start_session();
    std::vector<FileInfo> files;
    
    try {
        files = scanner_->scan(roots, include_exts, follow_symlinks);
        
        // Filter ignored files
        auto ignore_rules = ignore_repo_.get_all();
        if (!ignore_rules.empty()) {
            std::erase_if(files, [&](const FileInfo& f) {
                return ignore_repo_.is_ignored(f.uri);
            });
        }

        // IMMEDIATE, not deferred: a deferred transaction that
        // read first gets SQLITE_BUSY instantly on the write
        // upgrade (deadlock avoidance bypasses busy_timeout), so
        // concurrent scans on one DB failed at the first insert.
        db_manager_.execute("BEGIN IMMEDIATE;");

        // 1. Identify existing vs new files
        std::vector<FileInfo*> new_files;
        std::vector<int64_t> present_ids;
        present_ids.reserve(files.size());

        for (auto& f : files) {
            auto existing = file_repo_.get_by_path(f.uri);
            if (existing) {
                f.id = existing->id;
                present_ids.push_back(f.id);
                // Update metadata if changed
                file_repo_.upsert(f); 
            } else {
                new_files.push_back(&f);
            }
        }

        // 2. Detect moves (if we have new files)
        if (!new_files.empty()) {
            auto missing_candidates = file_repo_.get_missing_files(roots, present_ids);
            
            // Optimization: build a map of missing files by size
            std::unordered_map<std::uintmax_t, std::vector<FileInfo>> missing_by_size;
            for (const auto& m : missing_candidates) {
                missing_by_size[m.size].push_back(m);
            }

            for (auto* new_f : new_files) {
                auto it = missing_by_size.find(new_f->size);
                bool found_move = false;
                
                if (it != missing_by_size.end()) {
                    auto& candidates = it->second;
                    // Find match by mtime
                    auto match_it = std::find_if(candidates.begin(), candidates.end(), [&](const FileInfo& c) {
                        return c.mtime == new_f->mtime;
                    });

                    if (match_it != candidates.end()) {
                        // Found a move!
                        file_repo_.update_path(match_it->id, new_f->uri);
                        new_f->id = match_it->id;
                        present_ids.push_back(new_f->id);
                        
                        // Update metadata just in case
                        file_repo_.upsert(*new_f);

                        // Remove from candidates
                        candidates.erase(match_it);
                        if (candidates.empty()) missing_by_size.erase(it);
                        found_move = true;
                    }
                }
                
                if (!found_move) {
                    // Truly new
                    file_repo_.upsert(*new_f);
                    present_ids.push_back(new_f->id);
                }
            }
        }

        // 3. Prune if requested
        if (prune) {
            file_repo_.prune_missing(present_ids, roots);
        }

        db_manager_.execute("COMMIT;");
        
        session_repo_.end_session(session_id, "completed", static_cast<int>(files.size()));
    } catch (...) {
        try { db_manager_.execute("ROLLBACK;"); } catch(...) {}
        session_repo_.end_session(session_id, "failed", 0);
        throw;
    }
    
    return files;
}

std::vector<DuplicateGroup> Engine::find_duplicates(const std::vector<FileInfo>& files) {
    if (!hasher_) throw std::runtime_error("hasher not found: " + cfg_.hasher);
    // Canonical consolidated finder (size+fast64, parallel, ADS-cache aware).
    SizeHashDuplicateFinder local(cfg_.use_ads_cache);
    auto groups = local.group(files, *hasher_);

    // Persist duplicates (IMMEDIATE: see Engine::scan)
    db_manager_.execute("BEGIN IMMEDIATE;");
    try {
        duplicate_repo_.clear_all();
        for (auto& g : groups) {
            if (g.files.empty()) continue;
            // Use first file as primary for now
            int64_t primary_id = g.files[0].id;
            // Ensure primary_id is valid (it should be if scan ran)
            if (primary_id == 0) continue; 

            int64_t gid = duplicate_repo_.create_group(primary_id);
            for (auto& f : g.files) {
                if (f.id != 0) {
                    duplicate_repo_.add_member(gid, f.id);
                }
            }
        }
        db_manager_.execute("COMMIT;");
    } catch (...) {
        db_manager_.execute("ROLLBACK;");
        throw;
    }

    return groups;
}

} // namespace fo::core
