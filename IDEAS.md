# Ideas for Improvement: Bobfilez (File Organizer)

Bobfilez is a high-performance C++20 file organization engine with a CLI and
a web-first dashboard (the native GUI lanes are archived; Qt6 is a frozen
paper successor). To move from "Local Organizer" to "Universal Data
Custodian," here are several innovative ideas.

> **Status pass (2026-12-07):** several ideas below predate the 2026-12-01
> product verdict and are now shipped/partial/frozen — annotated inline.
> Frozen Omni*-class ambitions stay listed as *aspirations*, not work.

## 1. Architectural & Language Perspectives
*   **The "Zero-Copy" Sorter:** Ensure the core movement engine uses **OS-level reflink/cloning (io_uring on Linux, ReFS Block Cloning on Windows)**. This allows the sorter to "move" multi-gigabyte files instantly without actual data copying, even across different directories on the same volume.
    *Status: PARTIAL — `shadow_sorter_service` probes reflink/FSCTL_DUPLICATE_EXTENTS; cross-volume falls back to copy+verify.*
*   **WASM Web-Interface:** Port the core sorting engine to **WebAssembly**. Users could then use Bobfilez to organize their **Cloud Storage (Google Drive, Dropbox)** directly through a web browser, applying the same high-performance rules to remote files.
*   **SQLite as the single source of truth, everywhere:** the DB layer already journals operations; push further so scan sessions, ignore rules, and vault metadata all live in one portable `fo.db` a user can copy between machines and the CLI/dashboard both trust.
*   **Deterministic organize rules as a data format:** rule chains (like the 15-rule batch rename) serialized as versioned YAML/JSON — shareable, diffable, testable, and the same engine drives CLI flags, dashboard forms, and future automation.

## 2. AI & Intelligence Perspectives
*   **Vector-Semantic Organization:** Beyond extension-based sorting, implement a **Local Embedding Agent (using Clip or BERT)**. Bobfilez could "see" the content of images and "read" the context of documents, sorting them into semantic folders (e.g., "Invoices from 2024", "Pictures of Cats", "Rust Project Boilerplate") regardless of filenames.
    *Status: PARTIAL — `document_embedder`/`clip_search_engine` + Oracle RAG (Phase-1 search/score/citations) are real; no local-LLM synthesis yet.*
*   **Autonomous "Data Pruning" Agent:** Introduce an AI agent that identifies **"Digital Rot."** It scans for duplicated downloads, obsolete installers, and blurry screenshots, proactively suggesting what can be deleted or archived to cold storage (e.g., "You have 5 versions of the Chrome installer, shall I keep only the newest?").
    *Status: PARTIAL — `data_pruner` + `auto_cleanup_manager` exist with tests; UX surfacing is thin.*

## 3. UX & Platform Perspectives
*   **The "Shadow" Sorter (Real-time Watcher):** Instead of a manual sort, implement a **Kernel-level File Watcher (ReadDirectoryChangesW on Windows)**. Bobfilez runs as a background service; the moment a file lands in "Downloads," it is instantly whisked away to its semantic home based on the AI's confidence score.
    *Status: PARTIAL — `file_watcher` + Clerk daemon exist (start/stop + heartbeat); not production-hardened.*
*   **Visual "Data Topology" Map:** Create a **D3.js or OpenGL tree-map** of the user's drive. Instead of just a list of files, users see a "Living Forest" where folder sizes represent disk usage and colors represent data types, with the AI agent highlighting "Organized vs. Chaotic" zones.
    *Status: SHIPPED core — `treemap_engine` + `/api` treemap data; the web surface could show it (candidate for dashboard group A).*

## 4. Security & Compliance Perspectives
*   **PII Sentinel:** Add a "Compliance Mode" where Bobfilez identifies files containing **Personally Identifiable Information (SSNs, API keys, Passwords)** and automatically moves them to an encrypted "Vault" folder or warns the user before uploading them to unsynced cloud zones.
    *Status: SHIPPED core — PII scanner + AES-256-GCM `VaultManager` (init/lock/unlock/list) are real and tested end-to-end.*
*   **Immutable Indexing:** Mirror the file movement logs to an **immutable ledger (e.g., Stone.Ledger)**. This provides a "Forensic Audit Trail" of every file move, which is a critical feature for corporate data management and legal discovery.
    *Status: SHIPPED core — append-only audit ledger with tamper-detection hashes + `/api/audit` chain verification.*

## 5. Media & Ecosystem Perspectives
*   **Universal Media Asset Manager:** Beyond simple deduplication, create a full-featured asset manager that handles versioning, transcodes (via FFmpeg integration), and cross-platform tagging for video, audio, and images.
    *Status: PARTIAL — frame-hash video hasher + chromaprint audio fingerprinter are real (media-analysis feature); the asset-manager shell is aspiration.*
*   **AI-driven Automated Folder Structure Generation:** An agent that analyzes your entire file collection and proposes a "Perfect Hierarchy" based on your usage patterns and semantic content, then offers to "Re-Home" everything with one click.
- **Shadow Deduplication**: Automatically detect and propose file deduplication in the background without user intervention.
  *Status: PARTIAL — `shadow_dedup_worker` exists (Nexus-managed); proposal UX missing.*
- **Privacy-Preserving Hashing**: Explore techniques for deduplication that don't require full file content exposure, perhaps for cloud environments.

## 6. Product & Distribution (new 2026-12-07)
*   **"Trust surface" as a feature:** the safety standard (preview-by-default,
    journaled applies, quarantine-not-delete) is bobfilez's most defensible
    product property. Make it *visible*: a dashboard "What changed & how to
    undo" card fed by `/api/history` + `/api/undo`, and a CLI `--explain`
    mode that shows the exact plan before any action.
*   **Portable undo bundles:** every applied batch exports a tiny manifest
    (operations + hashes) so a user can re-run `fo_cli undo` on another
    machine against a copied folder tree. Disaster recovery as a product.
*   **One-click "organize this folder" installer flow:** the milestone that
    matters is an independent user succeeding unaided — a guided first-run
    (pick folder → pick persona rules → preview → apply → report) is worth
    more than any new engine capability.
*   **Rules registry & sharing:** publish curated rule packs (photographer,
    sysadmin, downloads-janitor, student) as versioned files the dashboard
    can import — community surface without a server component.
*   **Fuzz + property-test the mutating paths:** the RuleEngine campaign was
    clean; extend campaign fuzzing to organize/rename/undo journal replay
    (the highest-damage code in the product).
- **Gamified Cleanup**: Introduce a progress/reward system for reclaiming disk space, specifically targeted at digital hoarders.
- **Visual Duplicate Discovery**: A "tinder-like" swipe interface in BobUI for quickly confirming or rejecting near-duplicate images.
- **AI-driven Semantic Metadata**: Automatically tag files based on their content (e.g., "Invoice", "Family Photo", "Project Proposal") to enable better search and organization.
- **Smart Pruning**: Identify and suggest the removal of old, obsolete versions of software installers and large temporary files.
- **Deduplication Mode "Media"**: A specialized scanning mode that automatically switches to video hashing (vhash) and audio fingerprinting (afingerprint) instead of byte-for-byte hashing, natively finding logically identical but technically distinct media files across an entire drive.
- **Live Folders**: Virtual folders implemented via `RuleEngine` that constantly auto-organize matching files into them, without physically moving them, allowing the user to browse semantic groups dynamically.

## 6. Dashboard & Custodian Pivots (2026-11-14)
- **Tray-resident custodian**: promote `tray.py` from launcher to agent — badge the tray icon with duplicate-space reclaimable, watch health, and one-click *Preview cleanup* that opens the unified page pre-filtered to Group D dry-runs.
- **Queryable watcher**: give `fo_cli watch` a `--status-socket`/named-pipe mode so `/api/watch/status` graduates from honest 501 to live Shadow Sorter telemetry (files whisked today, by rule).
- **Vault CLI completion**: wire `vault-init|lock|unlock|list` to `VaultManager` (OpenSSL) so Group D's Vault card graduates from 501 — the UI, bridge, and fields already exist and are tested for honesty.
- **Provider-aware UI**: render `--modules` output as capability chips on each Media & AI card (OCR/classify grey out with the exact missing provider named), instead of failing after submit.
- **Cross-surface parity contract**: generate the dashboard card list, BobGUI panels, and Qt tabs from one machine-readable workflow manifest (endpoint, CLI grammar, dry-run default) so a CLI command can never again ship without a UI card — or ship a card with the wrong grammar (the clerk/oracle bug class).
- **Go/Rust sidecar port**: prototype the scan+hash hot path as a single-file sidecar binary the Express bridge can prefer when present, keeping C++ `fo_core` canonical; measure with `benchmarks/` before committing to any port.

## 7. Dashboard Consolidation & Quality (2026-11-27)
- **Drag-and-drop file targeting**: add HTML5 drop zones to every path field so users can drag files/folders from Explorer directly into scan/organize/duplicate cards instead of typing absolute paths.
- **Result visualisation**: render duplicate groups as inline thumbnail grids instead of JSON blobs; use the existing thumbnail export pipeline to show side-by-side comparisons for similar images.
- **Undo timeline**: replace the flat history list with a visual timeline showing batch boundaries (color-coded: move=blue, delete=red, rename=amber) with per-batch undo buttons.
- **Real-time progress streaming**: upgrade long-running operations (scan, duplicates, hash) from request/response to SSE (Server-Sent Events) so the activity log shows live progress rows instead of a single spinner.
- **Dashboard-to-CLI copy buttons**: every result panel gets a "Copy CLI command" button that reconstructs the equivalent `fo_cli` command line, bridging the GUI-to-CLI learning gap.
- **Preset workflows**: add one-click preset buttons for common tasks ("Clean Downloads", "Organize Photos by Date", "Find Duplicate Videos") that pre-fill the appropriate cards and chain operations.
- **Cross-surface capability matrix**: generate a single `capabilities.json` from the C++ registry at build time, consumed by the dashboard, React UI, and native demos — eliminating the per-frontend gap audits forever.
