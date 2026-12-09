// ARCHIVED (2026-12-09, v6.5.178): this file held a second, divergent
// definition of fo::core::SizeHashDuplicateFinder — an ODR violation the
// linker resolved silently by link order. Its superior algorithm
// (size-first bucketing: only same-size candidates are hashed; unknown
// sizes (UINTMAX_MAX) skipped) was merged into the canonical
// implementation in core/src/duplicate_finders.cpp, which also gained
// bounded parallel hashing, hardlink collapse, and the ADS hash cache.
//
// Kept as a stub so history and any external references stay traceable.
// Do not reintroduce class definitions here.
