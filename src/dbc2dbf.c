/* dbc2dbf.c
 * Copyright 2016 Daniela Petruzalek
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
    Author Notes
    ============

    This program decompresses .dbc files to .dbf. This code is based on the work
    of Mark Adler <madler@alumni.caltech.edu> (zlib/blast) and Pablo Fonseca
    (https://github.com/eaglebh/blast-dbf).
*/

#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#ifndef READ_DBC_STANDALONE
#include <R.h>
#include <Rinternals.h>
#endif

#include "blast.h"

#define CHUNK 4096
#define HEADER_OFFSET 8
#define CRC_OFFSET 4
#define MIN_DBF_HEADER_SIZE 32
#define MAX_HEADER_SIZE 65535 /* 16-bit unsigned integer max */

/* Decompression bomb (CWE-409) safety limits:
 * - Hard upper bound: 2 GiB (dBase III 32-bit format ceiling)
 * - Expansion ratio bound: 100x compressed stream size (with 1 MiB floor for
 *   small valid files/tests; PKWare DCL Implode theoretical max is ~188x)
 * - DBF header bound: when header declares num_records > 0 && record_len > 0,
 *   cap output at header + num_records * record_len + 4096 bytes.
 */
#define MAX_DECOMPRESSED_SIZE (2ULL * 1024ULL * 1024ULL * 1024ULL)
#define MAX_EXPANSION_RATIO   100ULL
#define MIN_OUTPUT_ALLOWANCE  (1ULL * 1024ULL * 1024ULL)
#define HEADER_SLACK_BYTES    4096ULL
#define INTERRUPT_CHECK_MASK  63U

/* Thread-safe context for input operations */
struct input_context {
    FILE *fp;
    int read_error;
    uint8_t buffer[CHUNK];
};

/* Thread-safe context for bounded output operations */
struct output_context {
    FILE *fp;
    uint64_t bytes_written;
    uint64_t max_bytes;
    uint32_t chunk_calls;
    int limit_exceeded;
    int write_error;
    int interrupted;
};

#ifndef READ_DBC_STANDALONE
static void check_interrupt_fn(void *dummy) {
    (void)dummy;
    R_CheckUserInterrupt();
}

static int pending_interrupt(void) {
    return !(R_ToplevelExec(check_interrupt_fn, NULL));
}
#endif

/* Input file helper function */
static uint32_t inf(void *how, uint8_t **buf)
{
    struct input_context *ctx = (struct input_context *)how;
    *buf = ctx->buffer;
    size_t n = fread(ctx->buffer, 1, CHUNK, ctx->fp);
    if (n == 0 && ferror(ctx->fp)) {
        ctx->read_error = 1;
    }
    return (uint32_t)n;
}

/* Bounded output file helper function (CWE-409 mitigation) */
static int outf(void *how, uint8_t *buf, uint32_t len)
{
    struct output_context *ctx = (struct output_context *)how;

#ifndef READ_DBC_STANDALONE
    if ((ctx->chunk_calls++ & INTERRUPT_CHECK_MASK) == 0U) {
        if (pending_interrupt()) {
            ctx->interrupted = 1;
            return 1;
        }
    }
#endif

    if ((uint64_t)len > ctx->max_bytes ||
        ctx->bytes_written > ctx->max_bytes - (uint64_t)len) {
        ctx->limit_exceeded = 1;
        return 1;
    }

    if (fwrite(buf, 1, len, ctx->fp) != (size_t)len) {
        ctx->write_error = 1;
        return 1;
    }

    ctx->bytes_written += (uint64_t)len;
    return 0;
}

/* Close open files before exit; optionally remove incomplete output file */
static int cleanup(FILE *input, FILE *output, const char *output_path, int remove_output) {
    int close_err = 0;
    if (input) {
        fclose(input);
    }
    if (output) {
        if (fclose(output) != 0) {
            close_err = 1;
        }
    }
    if (remove_output && output_path) {
        remove(output_path);
    }
    return close_err;
}

/* Helper to format error strings safely into caller-sized buffer */
static void set_error(char *errbuf, size_t errbuf_size, const char *fmt, ...) {
    if (!errbuf || errbuf_size == 0) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    vsnprintf(errbuf, errbuf_size, fmt, args);
    va_end(args);
    errbuf[errbuf_size - 1] = '\0';
}

/*
    dbc2dbf_core(input_path, output_path, errbuf, errbuf_size)
    Decompresses a .dbc input file into the corresponding .dbf file.
    Returns 0 on success or a non-zero error code on failure.
 */
int dbc2dbf_core(const char *input_path, const char *output_path,
                 char *errbuf, size_t errbuf_size) {
    FILE          *input = NULL, *output = NULL;
    int           ret = 0;
    unsigned char rawHeader[2];
    uint16_t      header = 0;
    long          input_size = -1;

    if (!input_path || input_path[0] == '\0' || !output_path || output_path[0] == '\0') {
        set_error(errbuf, errbuf_size, "Input and output file paths must be non-empty");
        return -1;
    }

    /* Open input file */
    input = fopen(input_path, "rb");
    if (input == NULL) {
        set_error(errbuf, errbuf_size, "Error opening input file '%s': %s", input_path, strerror(errno));
        return -1;
    }

    /* Determine input file size for decompression ratio bound */
    if (fseek(input, 0, SEEK_END) == 0) {
        input_size = ftell(input);
    }
    if (input_size < 0) {
        cleanup(input, NULL, NULL, 0);
        set_error(errbuf, errbuf_size, "Error determining input file size '%s': %s", input_path, strerror(errno));
        return -3;
    }

    /* Process file header - skip 8 bytes */
    if (fseek(input, HEADER_OFFSET, SEEK_SET)) {
        cleanup(input, NULL, NULL, 0);
        set_error(errbuf, errbuf_size, "Error seeking input file header '%s': %s", input_path, strerror(errno));
        return -3;
    }

    /* Reads two bytes from the header = header size */
    if (fread(rawHeader, 2, 1, input) != 1 || ferror(input)) {
        cleanup(input, NULL, NULL, 0);
        set_error(errbuf, errbuf_size, "Error reading header size from '%s': %s", input_path,
                  ferror(input) ? strerror(errno) : "Short read/Unexpected EOF");
        return -4;
    }

    /* Platform independent code (header is stored in little endian format) */
    header = (uint16_t)(rawHeader[0] | ((uint16_t)rawHeader[1] << 8));
    if (header < MIN_DBF_HEADER_SIZE) {
        cleanup(input, NULL, NULL, 0);
        set_error(errbuf, errbuf_size, "Invalid DBF header size (%u bytes, minimum %d) in '%s'",
                  (unsigned)header, MIN_DBF_HEADER_SIZE, input_path);
        return -4;
    }

    /* Reset file pointer */
    rewind(input);

    /* Read file header from input */
    unsigned char *buf = (unsigned char *)malloc(header);
    if (buf == NULL) {
        cleanup(input, NULL, NULL, 0);
        set_error(errbuf, errbuf_size, "Memory allocation failed for header (%u bytes)", (unsigned)header);
        return -9;
    }

    if (fread(buf, 1, header, input) != header || ferror(input)) {
        free(buf);
        cleanup(input, NULL, NULL, 0);
        set_error(errbuf, errbuf_size, "Error reading header content from '%s': %s", input_path,
                  ferror(input) ? strerror(errno) : "Short read/Unexpected EOF");
        return -5;
    }

    /* Parse DBF record metadata (valid because header >= MIN_DBF_HEADER_SIZE = 32) */
    uint32_t num_records = (uint32_t)buf[4] |
                           ((uint32_t)buf[5] << 8) |
                           ((uint32_t)buf[6] << 16) |
                           ((uint32_t)buf[7] << 24);
    uint16_t record_len = (uint16_t)(buf[10] | ((uint16_t)buf[11] << 8));

    /* Compute compressed payload size and safe upper bound on decompressed output */
    uint64_t compressed_size = 0;
    if ((uint64_t)input_size > (uint64_t)header + CRC_OFFSET) {
        compressed_size = (uint64_t)input_size - ((uint64_t)header + CRC_OFFSET);
    }

    uint64_t max_output_bytes;
    if (compressed_size > MAX_DECOMPRESSED_SIZE / MAX_EXPANSION_RATIO) {
        max_output_bytes = MAX_DECOMPRESSED_SIZE;
    } else {
        max_output_bytes = compressed_size * MAX_EXPANSION_RATIO;
        if (max_output_bytes < MIN_OUTPUT_ALLOWANCE) {
            max_output_bytes = MIN_OUTPUT_ALLOWANCE;
        }
    }
    if (max_output_bytes > MAX_DECOMPRESSED_SIZE) {
        max_output_bytes = MAX_DECOMPRESSED_SIZE;
    }

    if (num_records > 0 && record_len > 0) {
        uint64_t expected_records = (uint64_t)num_records * (uint64_t)record_len;
        uint64_t header_cap;
        if (expected_records > MAX_DECOMPRESSED_SIZE - (uint64_t)header - HEADER_SLACK_BYTES) {
            header_cap = MAX_DECOMPRESSED_SIZE;
        } else {
            header_cap = (uint64_t)header + expected_records + HEADER_SLACK_BYTES;
        }
        if (header_cap < max_output_bytes) {
            max_output_bytes = header_cap;
        }
    }

    /* Open output file only after input header is validated */
    output = fopen(output_path, "wb");
    if (output == NULL) {
        free(buf);
        cleanup(input, NULL, NULL, 0);
        set_error(errbuf, errbuf_size, "Error creating output file '%s': %s", output_path, strerror(errno));
        return -2;
    }

    if (fwrite(buf, 1, header, output) != header || ferror(output)) {
        free(buf);
        cleanup(input, output, output_path, 1);
        set_error(errbuf, errbuf_size, "Error writing header to '%s': %s", output_path,
                  ferror(output) ? strerror(errno) : "Short write/Disk full?");
        return -6;
    }

    free(buf);

    /* Jump to the data (Skip CRC32) */
    if (fseek(input, (long)header + CRC_OFFSET, SEEK_SET)) {
        cleanup(input, output, output_path, 1);
        set_error(errbuf, errbuf_size, "Error seeking to compressed data in '%s': %s", input_path, strerror(errno));
        return -7;
    }

    /* Decompress with bounded output context */
    struct input_context ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.fp = input;

    struct output_context out_ctx;
    memset(&out_ctx, 0, sizeof(out_ctx));
    out_ctx.fp = output;
    out_ctx.bytes_written = (uint64_t)header;
    out_ctx.max_bytes = max_output_bytes;

    ret = blast(inf, &ctx, outf, &out_ctx);
    if (ret) {
        cleanup(input, output, output_path, 1);
        if (out_ctx.limit_exceeded) {
            set_error(errbuf, errbuf_size,
                      "Decompression aborted: output size exceeded safety limit (%llu bytes)",
                      (unsigned long long)out_ctx.max_bytes);
            return -10;
        }
        if (out_ctx.interrupted) {
            set_error(errbuf, errbuf_size, "Decompression interrupted by user");
            return -11;
        }
        if (ctx.read_error) {
            set_error(errbuf, errbuf_size, "Error reading compressed stream from '%s': %s",
                      input_path, strerror(errno));
            return -5;
        }
        const char *msg = "Unknown decompression error";
        switch (ret) {
            case 2:  msg = "Ran out of input before completing decompression"; break;
            case 1:  msg = "Output error before completing decompression"; break;
            case -1: msg = "Literal flag not zero or one (invalid format)"; break;
            case -2: msg = "Dictionary size not in 4..6 (invalid format)"; break;
            case -3: msg = "Distance is too far back (invalid format)"; break;
            case -9: msg = "Invalid Huffman code in compressed stream"; break;
        }
        set_error(errbuf, errbuf_size, "Decompression failed: %s", msg);
        return ret;
    }

    /* Check for leftover unread bytes without unbounded loop */
    int extra = fgetc(input);
    if (extra != EOF) {
        long pos = ftell(input);
        uint64_t unused = (pos >= 0 && input_size >= pos) ? (uint64_t)(input_size - pos) + 1ULL : 1ULL;
        cleanup(input, output, output_path, 1);
        set_error(errbuf, errbuf_size, "Decompression warning: %llu unused bytes of input found",
                  (unsigned long long)unused);
        return -8;
    }
    if (ferror(input)) {
        cleanup(input, output, output_path, 1);
        set_error(errbuf, errbuf_size, "Error reading input file '%s': %s", input_path, strerror(errno));
        return -5;
    }

    if (cleanup(input, output, output_path, 0) != 0) {
        remove(output_path);
        set_error(errbuf, errbuf_size, "Error closing output file '%s': %s", output_path, strerror(errno));
        return -6;
    }
    return 0;
}

#ifndef READ_DBC_STANDALONE
SEXP C_dbc2dbf(SEXP input, SEXP output) {
    if (!Rf_isString(input) || Rf_length(input) != 1 || STRING_ELT(input, 0) == NA_STRING) {
        Rf_error("'input.file' must be a single non-NA character string");
    }
    if (!Rf_isString(output) || Rf_length(output) != 1 || STRING_ELT(output, 0) == NA_STRING) {
        Rf_error("'output.file' must be a single non-NA character string");
    }

    const char *infile = CHAR(STRING_ELT(input, 0));
    const char *outfile = CHAR(STRING_ELT(output, 0));
    if (infile[0] == '\0') {
        Rf_error("'input.file' must not be empty");
    }
    if (outfile[0] == '\0') {
        Rf_error("'output.file' must not be empty");
    }

    char errbuf[512];
    errbuf[0] = '\0';
    int ret = dbc2dbf_core(infile, outfile, errbuf, sizeof(errbuf));
    if (ret != 0) {
        if (errbuf[0] == '\0') {
            Rf_error("Unknown decompression error (code %d)", ret);
        }
        Rf_error("%s", errbuf);
    }

    SEXP result = PROTECT(Rf_allocVector(LGLSXP, 1));
    LOGICAL(result)[0] = 1;
    UNPROTECT(1);
    return result;
}
#endif
