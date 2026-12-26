/* dbc2dbf.c
   Copyright (C) 2016 Daniela Petruzalek

   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU Affero General Public License as published
   by the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU Affero General Public License for more details.

   You should have received a copy of the GNU Affero General Public License
   along with this program.  If not, see <http://www.gnu.org/licenses/>.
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
#define MAX_ERR 255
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

/* Helper to format error strings */
static void set_error(char **error_str, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(error_str[0], MAX_ERR, fmt, args);
    va_end(args);
    error_str[0][MAX_ERR] = '\0';
}

/*
    dbc2dbf(char** input_file, char** output_file, int* ret_code, char** error_str)
    This function decompresses a given .dbc input file into the corresponding .dbf.

    Please provide fully qualified names, including file extension.
 */
void dbc2dbf(char **input_file, char **output_file, int *ret_code, char **error_str) {
    FILE          *input = NULL, *output = NULL;
    int           ret = 0;
    unsigned char rawHeader[2];
    uint16_t      header = 0;
    long          input_size = -1;

    if (!input_file || !input_file[0] || !output_file || !output_file[0] ||
        !ret_code || !error_str || !error_str[0]) {
        if (ret_code) *ret_code = -1;
        return;
    }

    /* Open input file */
    input = fopen(input_file[0], "rb");
    if (input == NULL) {
        *ret_code = -1;
        set_error(error_str, "Error opening input file '%s': %s", input_file[0], strerror(errno));
        return;
    }

    /* Determine input file size for decompression ratio bound */
    if (fseek(input, 0, SEEK_END) == 0) {
        input_size = ftell(input);
    }
    if (input_size < 0) {
        cleanup(input, NULL, NULL, 0);
        *ret_code = -3;
        set_error(error_str, "Error determining input file size '%s': %s", input_file[0], strerror(errno));
        return;
    }

    /* Process file header - skip 8 bytes */
    if (fseek(input, HEADER_OFFSET, SEEK_SET)) {
        cleanup(input, NULL, NULL, 0);
        *ret_code = -3;
        set_error(error_str, "Error seeking input file header '%s': %s", input_file[0], strerror(errno));
        return;
    }

    /* Reads two bytes from the header = header size */
    if (fread(rawHeader, 2, 1, input) != 1 || ferror(input)) {
        cleanup(input, NULL, NULL, 0);
        *ret_code = -4;
        set_error(error_str, "Error reading header size from '%s': %s", input_file[0],
                  ferror(input) ? strerror(errno) : "Short read/Unexpected EOF");
        return;
    }

    /* Platform independent code (header is stored in little endian format) */
    header = (uint16_t)(rawHeader[0] | ((uint16_t)rawHeader[1] << 8));
    if (header < MIN_DBF_HEADER_SIZE) {
        cleanup(input, NULL, NULL, 0);
        *ret_code = -4;
        set_error(error_str, "Invalid DBF header size (%u bytes, minimum %d) in '%s'",
                  (unsigned)header, MIN_DBF_HEADER_SIZE, input_file[0]);
        return;
    }

    /* Reset file pointer */
    rewind(input);

    /* Read file header from input */
    unsigned char *buf = (unsigned char *)malloc(header);
    if (buf == NULL) {
        cleanup(input, NULL, NULL, 0);
        *ret_code = -9;
        set_error(error_str, "Memory allocation failed for header (%u bytes)", (unsigned)header);
        return;
    }

    if (fread(buf, 1, header, input) != header || ferror(input)) {
        free(buf);
        cleanup(input, NULL, NULL, 0);
        *ret_code = -5;
        set_error(error_str, "Error reading header content from '%s': %s", input_file[0],
                  ferror(input) ? strerror(errno) : "Short read/Unexpected EOF");
        return;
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
    output = fopen(output_file[0], "wb");
    if (output == NULL) {
        free(buf);
        cleanup(input, NULL, NULL, 0);
        *ret_code = -2;
        set_error(error_str, "Error creating output file '%s': %s", output_file[0], strerror(errno));
        return;
    }

    if (fwrite(buf, 1, header, output) != header || ferror(output)) {
        free(buf);
        cleanup(input, output, output_file[0], 1);
        *ret_code = -6;
        set_error(error_str, "Error writing header to '%s': %s", output_file[0],
                  ferror(output) ? strerror(errno) : "Short write/Disk full?");
        return;
    }

    free(buf);

    /* Jump to the data (Skip CRC32) */
    if (fseek(input, (long)header + CRC_OFFSET, SEEK_SET)) {
        cleanup(input, output, output_file[0], 1);
        *ret_code = -7;
        set_error(error_str, "Error seeking to compressed data in '%s': %s", input_file[0], strerror(errno));
        return;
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
        cleanup(input, output, output_file[0], 1);
        if (out_ctx.limit_exceeded) {
            *ret_code = -10;
            set_error(error_str,
                      "Decompression aborted: output size exceeded safety limit (%llu bytes)",
                      (unsigned long long)out_ctx.max_bytes);
            return;
        }
        if (out_ctx.interrupted) {
            *ret_code = -11;
            set_error(error_str, "Decompression interrupted by user");
            return;
        }
        if (ctx.read_error) {
            *ret_code = -5;
            set_error(error_str, "Error reading compressed stream from '%s': %s",
                      input_file[0], strerror(errno));
            return;
        }
        *ret_code = ret;
        const char *msg = "Unknown decompression error";
        switch (ret) {
            case 2:  msg = "Ran out of input before completing decompression"; break;
            case 1:  msg = "Output error before completing decompression"; break;
            case -1: msg = "Literal flag not zero or one (invalid format)"; break;
            case -2: msg = "Dictionary size not in 4..6 (invalid format)"; break;
            case -3: msg = "Distance is too far back (invalid format)"; break;
            case -9: msg = "Invalid Huffman code in compressed stream"; break;
        }
        set_error(error_str, "Decompression failed: %s", msg);
        return;
    }

    /* Check for leftover unread bytes without unbounded loop */
    int extra = fgetc(input);
    if (extra != EOF) {
        long pos = ftell(input);
        uint64_t unused = (pos >= 0 && input_size >= pos) ? (uint64_t)(input_size - pos) + 1ULL : 1ULL;
        cleanup(input, output, output_file[0], 1);
        *ret_code = -8;
        set_error(error_str, "Decompression warning: %llu unused bytes of input found",
                  (unsigned long long)unused);
        return;
    }
    if (ferror(input)) {
        cleanup(input, output, output_file[0], 1);
        *ret_code = -5;
        set_error(error_str, "Error reading input file '%s': %s", input_file[0], strerror(errno));
        return;
    }

    if (cleanup(input, output, output_file[0], 0) != 0) {
        remove(output_file[0]);
        *ret_code = -6;
        set_error(error_str, "Error closing output file '%s': %s", output_file[0], strerror(errno));
        return;
    }
    *ret_code = 0;
}
