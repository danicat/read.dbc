# Helper: construct a minimal valid PKWare DCL decompression bomb (.dbc)
# Uses lit=0, dict=4 with repeated (len=518, dist=1) back-references (~188:1 ratio).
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

  # Bit writer emitting LSB-first bytes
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

  put_bits(0L, 8L)   # lit = 0 (uncoded)
  put_bits(4L, 8L)   # dict = 4
  put_bits(0L, 1L)   # literal control bit
  put_bits(65L, 8L)  # 'A'
  for (i in seq_len(repeats)) {
    put_bits(1L, 1L)    # match control bit
    put_bits(0L, 7L)    # len symbol 15 (base=264, extra=8)
    put_bits(254L, 8L)  # extra=254 -> len=518
    put_bits(3L, 2L)    # dist symbol 0
    put_bits(0L, 4L)    # dist extra=0 -> dist=1
  }
  put_bits(1L, 1L)
  put_bits(0L, 7L)
  put_bits(255L, 8L)    # EOS (len=519)
  if (bitcnt > 0L) {
    bytes <- c(bytes, bitwAnd(bitbuf, 255L))
  }

  con <- file(path, "wb")
  on.exit(close(con), add = TRUE)
  writeBin(hdr, con)
  writeBin(raw(4), con) # 4-byte CRC/padding
  writeBin(as.raw(bytes), con)
}

test_that("dbc2dbf and read.dbc block CWE-409 decompression bombs and clean up output", {
  # Bomb 1: header claims 10 records x 100 bytes, stream expands to ~500 KB
  bomb1 <- tempfile(fileext = ".dbc")
  out1 <- tempfile(fileext = ".dbf")
  on.exit(unlink(c(bomb1, out1)), add = TRUE)
  make_bomb_dbc(bomb1, num_records = 10, record_len = 100, repeats = 1000)

  expect_error(dbc2dbf(bomb1, out1), "exceeded safety limit")
  expect_false(file.exists(out1))

  before_dbfs <- list.files(tempdir(), pattern = "\\.dbf$", full.names = TRUE)
  expect_error(read.dbc(bomb1), "exceeded safety limit")
  after_dbfs <- list.files(tempdir(), pattern = "\\.dbf$", full.names = TRUE)
  expect_equal(setdiff(after_dbfs, before_dbfs), character(0))

  # Bomb 2: zeroed num_records=0 bypass attempt (~12 KB -> ~2.2 MB, >100x ratio)
  bomb2 <- tempfile(fileext = ".dbc")
  out2 <- tempfile(fileext = ".dbf")
  on.exit(unlink(c(bomb2, out2)), add = TRUE)
  make_bomb_dbc(bomb2, num_records = 0, record_len = 0, repeats = 4500)

  expect_error(dbc2dbf(bomb2, out2), "exceeded safety limit")
  expect_false(file.exists(out2))

  # Bomb 3: forged huge header (num_records = 2^32-1, record_len = 65535)
  bomb3 <- tempfile(fileext = ".dbc")
  out3 <- tempfile(fileext = ".dbf")
  on.exit(unlink(c(bomb3, out3)), add = TRUE)
  make_bomb_dbc(bomb3, num_records = 4294967295, record_len = 65535, repeats = 4500)

  expect_error(dbc2dbf(bomb3, out3), "exceeded safety limit")
  expect_false(file.exists(out3))
})

test_that("dbf2dbc rejects zero-length and invalid character vectors safely at R and C layers", {
  valid_dbf <- tempfile(fileext = ".dbf")
  out_dbc <- tempfile(fileext = ".dbc")
  on.exit(unlink(c(valid_dbf, out_dbc)), add = TRUE)
  dbc2dbf(system.file("files/sids.dbc", package = "read.dbc"), valid_dbf)

  # R wrapper checks
  expect_error(dbf2dbc(character(0), out_dbc), "single non-empty character string")
  expect_error(dbf2dbc(valid_dbf, character(0)), "single non-empty character string")
  expect_error(dbf2dbc(NA_character_, out_dbc), "single non-empty character string")
  expect_error(dbf2dbc(valid_dbf, NA_character_), "single non-empty character string")
  expect_error(dbf2dbc(123, out_dbc), "single non-empty character string")
  expect_error(dbf2dbc(valid_dbf, 123), "single non-empty character string")

  # Direct C entry point (.Call) checks (prevents OOB read on STRING_ELT(..., 0))
  expect_error(.Call("dbf2dbc", character(0), out_dbc, PACKAGE = "read.dbc"), "single non-NA character string")
  expect_error(.Call("dbf2dbc", valid_dbf, character(0), PACKAGE = "read.dbc"), "single non-NA character string")
  expect_error(.Call("dbf2dbc", NA_character_, out_dbc, PACKAGE = "read.dbc"), "single non-NA character string")
  expect_error(.Call("dbf2dbc", valid_dbf, NA_character_, PACKAGE = "read.dbc"), "single non-NA character string")
  expect_error(.Call("dbf2dbc", 1L, out_dbc, PACKAGE = "read.dbc"), "single non-NA character string")
  expect_error(.Call("dbf2dbc", valid_dbf, "", PACKAGE = "read.dbc"), "must not be empty")

  # Direct C entry point (.Call) checks for migrated dbc2dbf
  sids_dbc <- system.file("files/sids.dbc", package = "read.dbc")
  expect_error(.Call("dbc2dbf", character(0), valid_dbf, PACKAGE = "read.dbc"), "single non-NA character string")
  expect_error(.Call("dbc2dbf", sids_dbc, character(0), PACKAGE = "read.dbc"), "single non-NA character string")
  expect_error(.Call("dbc2dbf", NA_character_, valid_dbf, PACKAGE = "read.dbc"), "single non-NA character string")
  expect_error(.Call("dbc2dbf", sids_dbc, NA_character_, PACKAGE = "read.dbc"), "single non-NA character string")
  expect_error(.Call("dbc2dbf", 1L, valid_dbf, PACKAGE = "read.dbc"), "single non-NA character string")
  expect_error(.Call("dbc2dbf", sids_dbc, "", PACKAGE = "read.dbc"), "must not be empty")
})

test_that("dbc2dbf and dbf2dbc reject undersized DBF headers without leaving partial files", {
  for (hdr_sz in c(0L, 16L, 31L)) {
    bad_file <- tempfile(fileext = ".dbc")
    out_file <- tempfile(fileext = ".dbf")
    on.exit(unlink(c(bad_file, out_file)), add = TRUE)

    raw_bytes <- raw(64)
    raw_bytes[9] <- as.raw(hdr_sz)
    writeBin(raw_bytes, bad_file)

    expect_error(dbc2dbf(bad_file, out_file), "Invalid DBF header size")
    expect_false(file.exists(out_file))

    expect_error(dbf2dbc(bad_file, out_file), "Invalid DBF header size")
    expect_false(file.exists(out_file))
  }
})

test_that("dbf2dbc round-trips boundary and trailing-byte trap payloads identically", {
  # Trailing-byte trap: last byte 'A' previously matched "A\0" at index 0
  payloads <- list(
    raw(0),
    as.raw(0x41),
    as.raw(c(0x41, 0x00, 0x42, 0x43, 0x44, 0x00, 0x45, 0x46, 0x47, 0x41)),
    as.raw(c(0x41, 0x00, rep(0x5A, 8189), 0x41)) # exact 8192-byte 2*MAXWIN boundary
  )

  for (payload in payloads) {
    tf_in <- tempfile(fileext = ".dbf")
    tf_dbc <- tempfile(fileext = ".dbc")
    tf_out <- tempfile(fileext = ".dbf")
    on.exit(unlink(c(tf_in, tf_dbc, tf_out)), add = TRUE)

    hdr <- raw(32)
    hdr[9] <- as.raw(32)
    writeBin(c(hdr, payload), tf_in)

    expect_true(dbf2dbc(tf_in, tf_dbc))
    expect_true(dbc2dbf(tf_dbc, tf_out))

    orig <- readBin(tf_in, "raw", n = file.info(tf_in)$size)
    roundtrip <- readBin(tf_out, "raw", n = file.info(tf_out)$size)
    expect_identical(roundtrip, orig)
  }
})
