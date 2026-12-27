/* dbf2dbc.c
 * Copyright 2025 Daniela Petruzalek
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

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <R.h>
#include <Rinternals.h>
#include "implode.h"

#define CHUNK 4096
#define MIN_DBF_HEADER_SIZE 32

struct io_state {
    FILE *f;
    int io_error;
    unsigned char buf[CHUNK];
};

static unsigned read_file(void *how, unsigned char **buf) {
    struct io_state *state = (struct io_state *)how;
    *buf = state->buf;
    size_t n = fread(state->buf, 1, CHUNK, state->f);
    if (n == 0 && ferror(state->f)) {
        state->io_error = 1;
    }
    return (unsigned)n;
}

static int write_file(void *how, unsigned char *buf, unsigned len) {
    struct io_state *state = (struct io_state *)how;
    if (fwrite(buf, 1, len, state->f) != (size_t)len) {
        state->io_error = 1;
        return 1;
    }
    return 0;
}

SEXP dbf2dbc(SEXP input, SEXP output) {
    if (!Rf_isString(input) || Rf_length(input) != 1 || STRING_ELT(input, 0) == NA_STRING) {
        Rf_error("'input' must be a single non-NA character string");
    }
    if (!Rf_isString(output) || Rf_length(output) != 1 || STRING_ELT(output, 0) == NA_STRING) {
        Rf_error("'output' must be a single non-NA character string");
    }

    const char *infile = CHAR(STRING_ELT(input, 0));
    const char *outfile = CHAR(STRING_ELT(output, 0));
    if (infile[0] == '\0') {
        Rf_error("'input' path must not be empty");
    }
    if (outfile[0] == '\0') {
        Rf_error("'output' path must not be empty");
    }

    struct io_state in = {0}, out = {0};
    int ret;
    SEXP result;

    in.f = fopen(infile, "rb");
    if (!in.f) {
        Rf_error("Could not open input file '%s': %s", infile, strerror(errno));
    }

    /* Read DBF Header Size before creating output file */
    unsigned char header_bytes[2];
    if (fseek(in.f, 8, SEEK_SET) || fread(header_bytes, 1, 2, in.f) != 2) {
        fclose(in.f);
        Rf_error("Could not read DBF header size from '%s'", infile);
    }

    uint16_t header_size = (uint16_t)(header_bytes[0] | ((uint16_t)header_bytes[1] << 8));
    if (header_size < MIN_DBF_HEADER_SIZE) {
        fclose(in.f);
        Rf_error("Invalid DBF header size (%u bytes, minimum %d) in '%s'",
                 (unsigned)header_size, MIN_DBF_HEADER_SIZE, infile);
    }

    /* Read Uncompressed Header */
    rewind(in.f);
    unsigned char *hdr_buf = (unsigned char *)malloc(header_size);
    if (!hdr_buf) {
        fclose(in.f);
        Rf_error("Memory allocation failed for DBF header (%u bytes)", (unsigned)header_size);
    }

    if (fread(hdr_buf, 1, header_size, in.f) != header_size) {
        free(hdr_buf);
        fclose(in.f);
        Rf_error("Failed to read DBF header from '%s'", infile);
    }

    out.f = fopen(outfile, "wb");
    if (!out.f) {
        free(hdr_buf);
        fclose(in.f);
        Rf_error("Could not open output file '%s': %s", outfile, strerror(errno));
    }

    if (fwrite(hdr_buf, 1, header_size, out.f) != header_size) {
        free(hdr_buf);
        fclose(in.f);
        fclose(out.f);
        remove(outfile);
        Rf_error("Failed to write DBC header to '%s'", outfile);
    }
    free(hdr_buf);

    /* Write Padding (CRC/Trash) - 4 bytes */
    unsigned char padding[4] = {0, 0, 0, 0};
    if (fwrite(padding, 1, 4, out.f) != 4) {
        fclose(in.f);
        fclose(out.f);
        remove(outfile);
        Rf_error("Failed to write DBC padding to '%s'", outfile);
    }

    /* Compress the rest (Records); in.f is already at position header_size */
    ret = implode(read_file, &in, write_file, &out);

    fclose(in.f);
    int close_err = fclose(out.f);

    if (ret != 0 || in.io_error || out.io_error || close_err != 0) {
        remove(outfile); /* Clean up incomplete file */
        if (in.io_error) {
            Rf_error("Failed reading input DBF '%s' during compression", infile);
        }
        if (close_err != 0 || out.io_error) {
            Rf_error("Failed writing output DBC '%s' during compression", outfile);
        }
        Rf_error("Compression failed with error code %d", ret);
    }

    PROTECT(result = Rf_allocVector(LGLSXP, 1));
    LOGICAL(result)[0] = 1;
    UNPROTECT(1);
    return result;
}
