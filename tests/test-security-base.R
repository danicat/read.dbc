# Base R adversarial security & regression tests (runs under R CMD check even without testthat)
library(read.dbc)

expect_err <- function(expr, pattern) {
  err <- tryCatch({
    force(expr)
    NULL
  }, error = function(e) conditionMessage(e))
  if (is.null(err)) {
    stop(sprintf("Expected error matching '%s', but call succeeded", pattern))
  }
  if (!grepl(pattern, err, fixed = TRUE)) {
    stop(sprintf("Error '%s' did not match expected pattern '%s'", err, pattern))
  }
}

make_bomb_dbc <- function(path, num_records, record_len, repeats) {
  hdr <- raw(32)
  hdr[1] <- as.raw(0x03)
  nr <- as.numeric(num_records)
  for (i in 0:3) {
    hdr[5 + i] <- as.raw(floor(nr / (256^i)) %% 256)
  }
  hdr[9] <- as.raw(32)
  hdr[10] <- as.raw(0)
  hdr[11] <- as.raw(record_len %% 256)
  hdr[12] <- as.raw(floor(record_len / 256) %% 256)

  bytes <- integer(0)
  bitbuf <- 0L
  bitcnt <- 0L
  put_bits <- function(val, n) {
    bitbuf <<- bitwOr(bitbuf, bitwShiftL(as.integer(val), bitcnt))
    bitcnt <<- bitcnt + as.integer(n)
    while (bitcnt >= 8L) {
      bytes <<- c(bytes, bitwAnd(bitbuf, 255L))
      bitbuf <<- bitwShiftR(bitbuf, 8L)
      bitcnt <<- bitcnt - 8L
    }
  }

  put_bits(0L, 8L)
  put_bits(4L, 8L)
  put_bits(0L, 1L)
  put_bits(65L, 8L)
  for (i in seq_len(repeats)) {
    put_bits(1L, 1L)
    put_bits(0L, 7L)
    put_bits(254L, 8L)
    put_bits(3L, 2L)
    put_bits(0L, 4L)
  }
  put_bits(1L, 1L)
  put_bits(0L, 7L)
  put_bits(255L, 8L)
  if (bitcnt > 0L) {
    bytes <- c(bytes, bitwAnd(bitbuf, 255L))
  }

  con <- file(path, "wb")
  on.exit(close(con), add = TRUE)
  writeBin(hdr, con)
  writeBin(raw(4), con)
  writeBin(as.raw(bytes), con)
}

# 1. Legitimate fixtures continue to work identically
sids <- read.dbc(system.file("files/sids.dbc", package = "read.dbc"))
stopifnot(is.data.frame(sids), nrow(sids) == 100L, ncol(sids) == 14L)

storm <- read.dbc(system.file("files/storm.dbc", package = "read.dbc"))
stopifnot(is.data.frame(storm), nrow(storm) == 100L, ncol(storm) == 6L)

# 2. CWE-409 decompression bombs fail fast and remove partial output/temp files
bomb1 <- tempfile(fileext = ".dbc")
out1 <- tempfile(fileext = ".dbf")
make_bomb_dbc(bomb1, num_records = 10, record_len = 100, repeats = 1000)
expect_err(dbc2dbf(bomb1, out1), "exceeded safety limit")
stopifnot(!file.exists(out1))

before_dbfs <- list.files(tempdir(), pattern = "\\.dbf$", full.names = TRUE)
expect_err(read.dbc(bomb1), "exceeded safety limit")
after_dbfs <- list.files(tempdir(), pattern = "\\.dbf$", full.names = TRUE)
stopifnot(length(setdiff(after_dbfs, before_dbfs)) == 0L)
unlink(bomb1)

bomb2 <- tempfile(fileext = ".dbc")
out2 <- tempfile(fileext = ".dbf")
make_bomb_dbc(bomb2, num_records = 0, record_len = 0, repeats = 4500)
expect_err(dbc2dbf(bomb2, out2), "exceeded safety limit")
stopifnot(!file.exists(out2))
unlink(bomb2)

bomb3 <- tempfile(fileext = ".dbc")
out3 <- tempfile(fileext = ".dbf")
make_bomb_dbc(bomb3, num_records = 4294967295, record_len = 65535, repeats = 4500)
expect_err(dbc2dbf(bomb3, out3), "exceeded safety limit")
stopifnot(!file.exists(out3))
unlink(bomb3)

# 3. dbf2dbc zero-length / invalid SEXP OOB read guard (both R wrapper and direct .Call)
valid_dbf <- tempfile(fileext = ".dbf")
out_dbc <- tempfile(fileext = ".dbc")
stopifnot(isTRUE(dbc2dbf(system.file("files/sids.dbc", package = "read.dbc"), valid_dbf)))

expect_err(dbf2dbc(character(0), out_dbc), "single non-empty character string")
expect_err(dbf2dbc(valid_dbf, character(0)), "single non-empty character string")
expect_err(dbf2dbc(NA_character_, out_dbc), "single non-empty character string")
expect_err(dbf2dbc(valid_dbf, NA_character_), "single non-empty character string")
expect_err(dbf2dbc(123, out_dbc), "single non-empty character string")
expect_err(dbf2dbc("non-existent-file.dbf", out_dbc), "Could not open input file 'non-existent-file.dbf':")

expect_err(.Call("dbf2dbc", character(0), out_dbc, PACKAGE = "read.dbc"), "single non-NA character string")
expect_err(.Call("dbf2dbc", valid_dbf, character(0), PACKAGE = "read.dbc"), "single non-NA character string")
expect_err(.Call("dbf2dbc", NA_character_, out_dbc, PACKAGE = "read.dbc"), "single non-NA character string")
expect_err(.Call("dbf2dbc", valid_dbf, NA_character_, PACKAGE = "read.dbc"), "single non-NA character string")
expect_err(.Call("dbf2dbc", 1L, out_dbc, PACKAGE = "read.dbc"), "single non-NA character string")
expect_err(.Call("dbf2dbc", valid_dbf, "", PACKAGE = "read.dbc"), "must not be empty")

# dbc2dbf R and direct .Call C-layer validation
sids_dbc <- system.file("files/sids.dbc", package = "read.dbc")
expect_err(dbc2dbf(character(0), valid_dbf), "single non-empty character string")
expect_err(dbc2dbf(sids_dbc, character(0)), "single non-empty character string")
expect_err(.Call("dbc2dbf", character(0), valid_dbf, PACKAGE = "read.dbc"), "single non-NA character string")
expect_err(.Call("dbc2dbf", sids_dbc, character(0), PACKAGE = "read.dbc"), "single non-NA character string")
expect_err(.Call("dbc2dbf", NA_character_, valid_dbf, PACKAGE = "read.dbc"), "single non-NA character string")
expect_err(.Call("dbc2dbf", sids_dbc, NA_character_, PACKAGE = "read.dbc"), "single non-NA character string")
expect_err(.Call("dbc2dbf", 1L, valid_dbf, PACKAGE = "read.dbc"), "single non-NA character string")
expect_err(.Call("dbc2dbf", sids_dbc, "", PACKAGE = "read.dbc"), "must not be empty")

# 4. Undersized DBF headers rejected cleanly without creating output files
for (hdr_sz in c(0L, 16L, 31L)) {
  bad_file <- tempfile(fileext = ".dbc")
  out_file <- tempfile(fileext = ".dbf")
  raw_bytes <- raw(64)
  raw_bytes[9] <- as.raw(hdr_sz)
  writeBin(raw_bytes, bad_file)
  expect_err(dbc2dbf(bad_file, out_file), "Invalid DBF header size")
  stopifnot(!file.exists(out_file))
  expect_err(dbf2dbc(bad_file, out_file), "Invalid DBF header size")
  stopifnot(!file.exists(out_file))
  unlink(bad_file)
}

# 5. dbf2dbc -> dbc2dbf boundary & trailing-byte OOB regression round-trips
payloads <- list(
  raw(0),
  as.raw(0x41),
  as.raw(c(0x41, 0x00, 0x42, 0x43, 0x44, 0x00, 0x45, 0x46, 0x47, 0x41)),
  as.raw(c(0x41, 0x00, rep(0x5A, 8189), 0x41))
)
for (payload in payloads) {
  tf_in <- tempfile(fileext = ".dbf")
  tf_dbc <- tempfile(fileext = ".dbc")
  tf_out <- tempfile(fileext = ".dbf")
  hdr <- raw(32)
  hdr[9] <- as.raw(32)
  writeBin(c(hdr, payload), tf_in)

  stopifnot(isTRUE(dbf2dbc(tf_in, tf_dbc)))
  stopifnot(isTRUE(dbc2dbf(tf_dbc, tf_out)))

  orig <- readBin(tf_in, "raw", n = file.info(tf_in)$size)
  rt <- readBin(tf_out, "raw", n = file.info(tf_out)$size)
  stopifnot(identical(rt, orig))
  unlink(c(tf_in, tf_dbc, tf_out))
}

# 6. Full sids.dbc and storm.dbc round-trip through dbf2dbc -> dbc2dbf
for (fixture in c("files/sids.dbc", "files/storm.dbc")) {
  orig_dbc <- system.file(fixture, package = "read.dbc")
  dbf1 <- tempfile(fileext = ".dbf")
  dbc2 <- tempfile(fileext = ".dbc")
  dbf2 <- tempfile(fileext = ".dbf")
  stopifnot(isTRUE(dbc2dbf(orig_dbc, dbf1)))
  stopifnot(isTRUE(dbf2dbc(dbf1, dbc2)))
  stopifnot(isTRUE(dbc2dbf(dbc2, dbf2)))
  b1 <- readBin(dbf1, "raw", n = file.info(dbf1)$size)
  b2 <- readBin(dbf2, "raw", n = file.info(dbf2)$size)
  stopifnot(identical(b1, b2))
  unlink(c(dbf1, dbc2, dbf2))
}

unlink(c(valid_dbf, out_dbc))
cat("ALL BASE R ADVERSARIAL SECURITY & REGRESSION TESTS PASSED.\n")
