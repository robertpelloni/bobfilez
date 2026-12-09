# Undo Coverage Audit — 2026-12-08 (v6.5.173)

Phase B roadmap task: "verify every journaled mutation family has a
matching tested undo path." Audit result: **complete — every journaled
family has a tested undo path, and every non-journaled family has a
tested recovery path of its own.**

## Coverage matrix

| Family | Journaled? | Undo / recovery path | Test evidence |
|---|---|---|---|
| organize (Move) | yes (`move`) | `try_undo_record` Move: no-replace move back, identity-verified | `UndoRenameRestoresOriginalPath`, `UndoLastBatchRestoresWholeBatch`, `UndoBatchOver500UndoneInOneCall` |
| rename | yes (`rename`) | `try_undo_record` Rename (same path as Move) | same as above |
| rename-batch | yes (Migration 8 `batch_id`) | `undo_last_batch` — whole batch in one call | `UndoLastBatchRestoresWholeBatch`, `BatchIdsAreUniqueAcrossInterleavedAllocations` |
| delete-duplicates (Delete) | yes (`delete`), **deliberately excluded from `get_undoable`** (no backup to reverse) | quarantine restore: `restore-deletion` / `rename_no_replace` back from `to-delete/` | `UndoRefusesDeleteBatchAndDismissUnblocks` + `QuarantineFolderIsInvisibleToScans` + `DeleteDuplicatesNeverHardDeletes` |
| Copy family (convert/exports) | yes (`copy`) | `try_undo_record` Copy: deletes the destination copy | `CopyUndoRefusesCopyEditedAfterCopying` |
| replace | **no — by design**: `.bak` backup is ALWAYS taken before a real rewrite | `SearchEngine::undo_replace` (restores from `.bak`) | `test_search_engine.cpp` undo_replace round-trip; `ReplacePreviewsByDefaultAndAppliesWithBackup`; `ReplaceCrashWindowsKeepBackups` |
| vault (init/lock/unlock/list) | **no** — audit-ledger events only; the vault moves no files through the journal | N/A | `test_vault_manager.cpp` + CLI integration |

## Undo safety guards (all tested)

The journal is user-editable SQLite, so undo treats records as
untrusted input. Tested refusal paths:

- `UndoRefusesTamperedDestination` — size mismatch after the op
- `UndoRefusesSameSizeContentEdit` — same-size edits caught via mtime
- `UndoRefusesReplacedFileWithForgedSizeAndMtime` — forged identity
- `UndoRefusesMtimeOnlyEditAboveHashCap` — hash-cap boundary
- `UndoCreatesMissingSourceParent` — stale parent dirs recreated
- `UndoPrunesOnlyJournaledCreatedDirs` / `UndoKeepsJournaledDirWithUserContent`
- malformed-record guards (empty/relative/self-referential paths,
  records with no identity evidence) in `try_undo_record`

## Conclusion

No gap found. The one deliberate asymmetry is Delete: it is journaled
for the audit trail but never "undone" through the journal — the
quarantine model is its recovery path, and the tests pin both halves
(the refusal to auto-undo, and the restore path).
