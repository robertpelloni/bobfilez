# UI Parity Spec — Competitor-Identical by Default, Power Hidden Behind a Switch

**Owner directive (2026-12-09).** All customer-facing technology — the web
interface (`bobui_web`), the web client, future mobile apps (wrapper over the
web client or native controls), and all resulting branded pages when
white-labeled — must be **visually identical in layout and function to
comparable functionality on competing products** by default.

The contract, restated as an engineering rule:

1. **Identify** every element of every competing product: its meaning,
   purpose, resulting appearance, description, and function.
2. **Match** it: our product must carry the same ability, with equivalent
   appearance and functionality.
3. **Keep** everything that improves beyond the competition or is unique to
   us — never delete, never regress — but **hide it by default** behind a
   switch.
4. **Default = parity.** A visitor must see, unmistakably, that we do
   everything the competitor does. Flipping the switch shows we do much
   better.
5. **The framework directs evolution.** Implementing the same element in
   multiple ways (parity vs. power, or competitor-A style vs. competitor-B
   style) teaches us which arrangements are fastest to understand and use.
   Converge on maximum efficiency: rational, intuitive layout ordering,
   most important / most often used elements first.

---

## 1. Competitor Element Inventory

Each element below is catalogued as: **Meaning** (what it is) · **Purpose**
(why it exists) · **Appearance** (how it renders) · **Function** (what it
does) · **Our equivalent** · **Tier** (parity = shown by default, power =
hidden behind the switch until flipped).

### 1.1 dupeGuru (Standard Edition) — the Duplicates surface competitor

| Element | Meaning | Purpose | Appearance | Function | Our equivalent | Tier |
|---|---|---|---|---|---|---|
| Folder list (Normal / Reference) | Scan scope with a reference half whose files are never deleted | Choose what to compare and what to protect | Two list boxes with Add/Remove buttons | Adds/removes scan roots; reference folder marks "keep these" | Duplicates card path input + `--keep` strategy (`newest`/`oldest`/`shortest`…) | parity |
| Scan type selector (Contents / Filename / Fuzzy; Picture, Audio modes in PE) | Match strategy | Switch between byte-identity, name matching, perceptual near-matching | Dropdown or radio group above the scan button | Selects hashing vs. name vs. perceptual matching | `--mode=fast\|safe\|paranoid` + perceptual `similar` (aHash/dHash/pHash) + `vhash`/`afingerprint` | parity (media fingerprint extras = power) |
| Minimum size / ignore filters | Scope narrowing | Skip tiny files, junk extensions | Number inputs, extension list in Preferences | Filters the candidate set | `--min-size`, `--max-size`, `--exclude` globs, ignore rules | parity |
| **Scan** button | The primary action | Start the comparison | Large prominent button | Runs the duplicate scan | **Preview duplicates** button (preview-by-default) | parity |
| Results table: Name · Folder · Size · Kind · Details (match %) | The comparison outcome | Decide what to keep | Sortable columns; rows grouped; Details shows match percentage | Lists duplicate groups with per-file facts | Results table with the same five columns | parity |
| Color-coded groups / reference rows | Visual grouping of each duplicate set | See groups at a glance without reading | Row background tints per group; reference rows styled apart | Groups rows by identity | Group badges + reference styling | parity |
| Status bar (`N results · M marked · X bytes wasted`) | Live accounting | Know the cost before acting | Small text bar at the bottom | Updates as you mark/unmark | Summary line under results | parity |
| Actions menu: Remove Selected · Delete Marked · Move to Folder · Copy to Folder · Make Reference · Symlink/Hardlink | The acting surface | Apply decisions safely | Dropdown menu + confirmation dialogs | Deletes/moves/links the marked set | Actions button on results (our deletes quarantine to `to-delete/` — stronger, but the *menu itself* matches) | parity |
| Details / preview pane | Per-group inspection | Verify before acting | Bottom or side pane showing the selected group's files | Shows sizes, hashes, image previews | Selected-group detail panel | parity |
| Filter box | Result narrowing | Find a row fast | Small text input above results | Live-filters the result rows | Result filter input | parity |
| Preferences dialog (ignore folders, file types, removal behavior) | Persistent policy | Set-and-forget configuration | Modal with sections | Stores settings | Advanced options (power) | power |

### 1.2 Everything (voidtools) — the Search surface competitor

| Element | Meaning | Purpose | Appearance | Function | Our equivalent | Tier |
|---|---|---|---|---|---|---|
| Search-as-you-type input | Instant filename query | Find by name at typing speed | Full-width input at the top | Filters the index on every keystroke | Search card query input (SQLite index-backed) | parity |
| Filter bar (Everything / Audio / Compressed / Document / Executable / Folder / Picture / Video) | One-click type filters | Narrow to a file class instantly | Row of buttons under the input | Restricts results by extension class | Extension class filter chips | parity (gap: not yet chip-styled — see §3) |
| Results columns: Name · Path · Size · Date Modified (+ optional columns) | The result grid | Compare and sort | Sortable multi-column list | Lists matches with file facts | Results list with the same default columns | parity |
| Column sort (click header, multi-sort) | Ordering control | Fast re-ordering | Header arrows | Sorts asc/desc | Column sorting | parity |
| Status bar (`N objects`, selected count, total size) | Live totals | Know the scale | Bottom text bar | Updates live | Result count line | parity |
| Match case / Whole word / Regex / Path toggles | Query precision | Control matching semantics | Small toggle buttons near the input | Changes the query parser | `--case-sensitive`, `--whole-word`, `--regex`, `--content` flags surfaced as toggles | parity |
| Menu (File/Edit/Search/View/Tools/Help), keyboard-first UX | Standard shell affordances | Muscle memory from every Windows app | Menu bar + shortcut keys | App-level commands | Menu/shortcuts (gap: see §3) | parity |
| Sidebar (v1.5: Home, Bookmarks, Filters) | Saved navigation | Jump to frequent places | Left sidebar | Navigates saved scopes | Saved scopes (power — no competitor parity requirement) | power |

### 1.3 WinDirStat / WizTree / TreeSize — the Stats & disk-usage competitor

| Element | Meaning | Purpose | Appearance | Function | Our equivalent | Tier |
|---|---|---|---|---|---|---|
| Drive / folder selector | Scope picker | Choose what to measure | Dropdown + browse | Selects the root | Stats card path input | parity |
| Directory tree pane (Name · % · Size · Items · Subdirs · Last Change) | Structural view | See where space lives | Hierarchical tree, sortable columns | Expands per-directory usage | Directory breakdown table | parity |
| Treemap (colored rectangles, size = bytes, color = extension class) | Proportional map | Spot big consumers without reading | Rectangle mosaic + extension legend | Renders proportional area | Treemap view (exists in native `TreemapEngine`; web gap — see §3) | parity (gap) |
| Extension list with legend colors | Type accounting | See what kinds of files dominate | Colored swatches + counts + bytes | Aggregates by extension | Extension breakdown (top 20) | parity |
| Status bar totals | Bottom-line numbers | Immediate answer | Bottom bar | Total bytes/files | Summary stats | parity |

### 1.4 grepWin / dnGrep — the Search & Replace surface competitor

| Element | Meaning | Purpose | Appearance | Function | Our equivalent | Tier |
|---|---|---|---|---|---|---|
| Search for / Replace with fields | The core operation | Find and substitute text | Two labeled inputs | Drives the operation | Search card + `replace` command inputs | parity |
| Regex / Case sensitive / Whole word / Dot-all toggles | Match semantics | Precise patterns | Checkboxes | Changes the matcher | Matching toggles (regex engine) | parity |
| File mask + folder + include subfolders | Scope | Limit the blast radius | Mask input, folder picker, checkbox | Filters targets | `--ext`, path input, `--no-recursive` | parity |
| Size / date ignore filters | Refinement | Skip old/huge files | Two small filter rows | Pre-filters files | `--min-size`/`--max-size`/date filters | parity |
| Results tree with matched lines + preview pane | Verification | See hits before replacing | Tree with line snippets, preview below | Shows each match in context | Content match list with line numbers + `.bak` backup | parity |
| Create backup checkbox | Safety | Undo a bad replace | Checkbox | Writes `.bak` before edit | `.bak` backups + `undo_replace` (ours exceeds: always-on backups + byte-exact restore) | parity |
| Search / Replace / Cancel buttons | Action control | Run or stop | Standard button row | Executes | Preview-by-default + `--apply` (ours exceeds: no accidental replacement) | parity |

### 1.5 TeraCopy / FastCopy — the File-operations surface competitor

| Element | Meaning | Purpose | Appearance | Function | Our equivalent | Tier |
|---|---|---|---|---|---|---|
| Transfer queue with per-file rows | Work list | See what's moving | List with per-file progress bars | Copies/moves with per-file status | Organize/copy preview lists | parity |
| Speed graph + overall progress | Throughput feedback | Know it's healthy | Live line graph + progress bar | Plots transfer rate | Live progress (SSE stream) | parity (streaming detail = power) |
| Pause / Resume / Skip / Error prompts | Control under failure | Stay in charge | Buttons + per-error dialogs | Controls the job | Job control (copy engine supports) | parity |
| Verify (hash compare after copy) | Integrity | Trust the copy | Checkbox + post-pass | Compares hashes | `verify` / hash comparison pass | parity |
| Post-run report | Accounting | Know what happened | Summary dialog + log | Files copied, errors, elapsed | History + Activity log | parity |

### 1.6 Advanced Renamer / Bulk Rename Utility — the Batch-rename competitor

| Element | Meaning | Purpose | Appearance | Function | Our equivalent | Tier |
|---|---|---|---|---|---|---|
| Rule chain (add / reorder / remove rules) | Composable renaming | Build complex renames | Rule list with add/remove/order | Applies rule stack | `rename-batch` 15-rule chain engine | parity |
| Live preview table (original → new) | Verification | See results before applying | Two-column diff table | Previews every rename | Preview-by-default rename table | parity |
| Undo / history | Reversibility | Recover from mistakes | Undo button | Reverts a batch | `undo` + journal restore (ours exceeds: identity-verified) | parity |

### 1.7 CCleaner / Wise Duplicate Finder — the Cleanup-wizard competitor

| Element | Meaning | Purpose | Appearance | Function | Our equivalent | Tier |
|---|---|---|---|---|---|---|
| Scan → Review → Clean steps | Guided flow | Safe, unintimidating cleanup | Step indicator + one action per step | Walks the user through | Preset workflows (Clean Downloads) | parity (gap: not a step wizard yet — see §3) |
| Category tree + checkbox selection | Granular control | Choose exactly what goes | Tree with checkboxes | Selects/deselects items | Mark/unmark per group | parity |
| Clean summary + restore | Accounting + safety | Confirm and recover | Summary + restore affordance | Reports bytes freed, offers restore | Quarantine `to-delete/` + `undo --restore` (ours exceeds) | parity |

### 1.8 Elements unique to us (power tier — hidden by default)

These are our beyond-competition / unique capabilities. They stay fully wired
and continuously developed; the switch reveals them:

- Preset workflows bar (Clean Downloads, Organize Photos, Find Dup Videos).
- Quick-actions jump bar.
- Group E · Media & AI: OCR, perceptual similarity sweeps, video/audio
  fingerprinting, AI labeling, format conversion.
- Group F · Protect & secure: AES-256-GCM vault, integrity scrubbing, ignore
  rule management.
- Group G · Automate & system: workflows, AI helpers, live watchers, provider
  directory, Nexus internals, system status.
- Fault-injection QA panel, SSE stream inspectors, advanced flags
  (`--threads`, `--use-ads-cache`, keep-strategy selectors, etc.).
- Safety Contract page (`safety.html`) — our seven test-pinned guarantees.
  (The *behaviors* are parity; the documentation surface is ours.)

---

## 2. The Standard / Power Switch

- **Tier attribute.** Every top-level surface element carries
  `data-tier="parity"` or `data-tier="power"`.
- **Mode class.** `<body class="mode-parity">` (default) or `mode-power`.
  CSS: `body.mode-parity [data-tier="power"] { display: none; }`.
- **Default = parity**, per the directive. Persisted in
  `localStorage['bobfilez.uiTier']`.
- **White-label:** branded pages inherit the same default tier. Branding
  changes tokens (colors, logo, name) — never tier policy. A white-labeled
  deployment is competitor-identical until its operator flips the switch.
- **Mobile:** the parity layouts are the responsive baseline. The mobile
  client (wrapper or native) renders the parity element set first; power
  surfaces are behind the same switch.

## 3. Known Parity Gaps (tracked, to close)

| Surface | Gap | Competitor element to add |
|---|---|---|
| Search (A) | Extension-class filter chips not yet one-click styled | Everything filter bar |
| Search (A) | No menu-bar / keyboard-first shell chrome | Everything menu + shortcuts |
| Stats (A) | Web treemap missing (native `TreemapEngine` exists) | WinDirStat treemap + legend |
| Cleanup (B) | Presets are one-button, not a Scan→Review→Clean step wizard | CCleaner three-step flow |
| Results (B) | Match-percentage column + color-coded group rows not styled | dupeGuru results table |

## 4. Layout-Ordering Principle (applies to both tiers)

1. Most important / most often used element first within each surface.
2. Vertical order follows the value chain: discover (scan/search) → act
   (duplicates/organize) → verify (hash/audit) → extend (media/AI) → protect
   (vault) → automate (workflows).
3. The parity view uses each competitor's own element order within a surface
   so muscle memory transfers directly.
4. The power view keeps the same ordering discipline and stacks the extras
   beneath the parity layer, never before it.
5. Every new element joins through this spec first: name its competitor
   equivalent (or mark it `power`), pick its tier, place it by frequency.

## 5. Evolution Loop

For any element where two arrangements are plausible (ours vs. a competitor's),
implement both behind the switch: parity view shows the competitor-identical
one, power view shows the experiment. Usage feedback decides the winner;
winning arrangements migrate into the parity layer through this spec's
revision history. The goal is permanent convergence on the most efficient,
intuitive arrangement — measured in time-to-first-correct-action, not
preference polling.
