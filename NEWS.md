# read.dbc 1.3.0

* **Security Hardening**: Bounded decompressed output size in `dbc2dbf()` (DBF header bound, 100x expansion ratio cap with 1 MiB floor, and 2 GiB format ceiling) to prevent decompression bomb denial-of-service (CWE-409), added safe user-interrupt checks, validated DBF header minimum size (`>= 32` bytes), and ensured partial output and temporary files are removed on error.
* **Memory Safety & C API**: Migrated `dbc2dbf()` from `.C()` to `.Call()` with registered native routines (`useDynLib(read.dbc, .registration = TRUE)`), added strict `SEXP` input validation in `dbc2dbf()` and `dbf2dbc()`, fixed stack out-of-bounds reads and short-read chunk truncation in `implode.c`, and checked negative Huffman decode errors in `blast.c`.
* **License**: Switched package license to Apache License 2.0 while preserving Mark Adler's zlib copyright and altered-source notices for `blast`.
* **Packaging, Tests & Docs**: Aligned minimum R requirement to `R (>= 4.0.0)` matching `foreign`, removed unused `LazyData` and stale `Date` fields, added adversarial security regression tests, made negative tests locale-independent, and corrected documentation and DBC format offset tables.

# read.dbc 1.2.0

* **New Feature**: Added `dbf2dbc()` function to compress standard DBF files into DBC format (Experimental).
* **Housekeeping**: Removed vignette builder and `knitr`/`rmarkdown` dependencies.
* **Bug Fix**: Fixed compilation error on systems requiring explicit `stdint.h` inclusion.

# read.dbc 1.1.1

* **Bug Fix**: Fixed a buffer overflow/stack corruption issue when decompressing files with large backward references (e.g., `sids.dbc`). Increased internal buffer size (`MAXWIN`) from 4KB to 16KB and added a safety boundary check to prevent future crashes.

# read.dbc 1.1.0

* **Thread Safety**: Major C code refactoring to ensure thread safety. Removed static buffers and global state.
* **Modernization**: Updated C code to use modern `stdint.h` types and replaced legacy `setjmp`/`longjmp` with explicit error codes.
* **Robustness**: Improved error handling with detailed messages for I/O errors, memory allocation failures, and corrupted files.
* **Safety**: Replaced Variable Length Arrays (VLAs) with heap allocation to prevent potential stack overflows.

# read.dbc 1.0.7

* Removed broken links
* Improved error handling in blast.c to prevent runtime errors (fixes gcc-UBSAN)
* Update DESCRIPTION with collaborators
* Documentation edits for conciseness
* Overall doc improvements

# read.dbc 1.0.5

* Fixed bug that left files open on error (Issue #4).

# read.dbc 1.0.4

* Fixed bug on the Solaris port.
* Small code cleanups.

# read.dbc 1.0.3

* Cleanup of the manual: disambiguation of the file format (not compatible with FoxPro or CANdb).
* Added path expansion to handle `~` in file names.

# read.dbc 1.0.2

* Preparations for CRAN.
* Improved error handling in C code and improved documentation examples.
* Removed `keep.dbf` parameter from `read.dbc()`.
* Fixed `read.dbc()` to use temporary files.

# read.dbc 1.0.1

* Documentation cleanup and added sample test files `sids.dbc` and `storm.dbc`.
* Separated core `blast` code from command-line `blast-dbf` wrapper.

# read.dbc 1.0.0

* Packaged initial release as an R package with documentation and `devtools::install_github("danicat/read.dbc")` support.

# read.dbc 0.1

* Initial fork of `eaglebh/blast-dbf`, split into `blast.c` and `dbc2dbf.c` with standard input/output fixes.
