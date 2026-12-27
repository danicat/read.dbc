## Resubmission / Un-archival Summary

This is a resubmission of `read.dbc` (version 1.3.0) to restore the package to
CRAN after its archival on 2025-12-14.

Key changes since archived version 1.2.0:

* **Security hardening:** Added bounded decompression limits in `dbc2dbf()`
  (DBF header size bound, 100x expansion ratio cap with 1 MiB floor, and 2 GiB
  format ceiling) to prevent decompression bombs (CWE-409), added safe user
  interrupt handling, validated DBF header minimum size (`>= 32` bytes), and
  guaranteed cleanup of partial output and temporary `.dbf` files on error.
* **Memory safety and strict R C API:** Migrated `dbc2dbf()` from legacy `.C()`
  with a fixed-size caller string buffer to `.Call()` with `Rf_error()` and
  full native routine registration (`useDynLib(read.dbc, .registration = TRUE)`).
  Added strict `SEXP` type/length/NA validation in both `dbc2dbf()` and
  `dbf2dbc()`, fixed two stack out-of-bounds reads and a short-read chunk
  truncation bug in `implode.c`, and verified all C sources with Clang ASan and
  UBSan (`-fsanitize=address,undefined`) as well as `-DR_NO_REMAP` and
  `-DSTRICT_R_HEADERS`.
* **Tests and portability:** Added adversarial regression tests and removed
  hardcoded English `strerror(errno)` expectations so tests pass across
  non-English locales.
* **Packaging and license:** Aligned `Depends` to `R (>= 4.0.0)` matching
  `foreign`, removed unused `LazyData` and stale `Date` fields, shipped
  `NEWS.md` in the package tarball, replaced `\dontrun{}` in `dbf2dbc()` with a
  runnable example, corrected documentation and format tables, and switched the
  package license to `Apache License (>= 2)` while preserving Mark Adler's zlib
  license and altered-source notices on `src/blast.c` and `src/blast.h`.

## Test environments

* Local macOS arm64 (`aarch64-apple-darwin23`), R 4.6.2 (Apple clang 21.0.0):
  `R CMD check --as-cran` passed with 0 errors, 0 warnings, and 1 expected note.
* GitHub Actions 5-platform matrix (`ubuntu-latest` R release / devel /
  oldrel-1, `macos-latest` R release, `windows-latest` R release).

## R CMD check results

0 errors | 0 warnings | 1 note

* NOTE: `New submission` / `Package was archived on CRAN`. This 1.3.0 release
  addresses the C memory-safety, sanitizer, locale, and packaging issues and
  restores the package to CRAN.

## Downstream dependencies

`read.dbc` currently has no CRAN reverse dependencies while archived.
