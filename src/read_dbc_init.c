/* read_dbc_init.c
 * Copyright 2026 Daniela Petruzalek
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

#include <R.h>
#include <Rinternals.h>
#include <stdlib.h> // for NULL
#include <R_ext/Rdynload.h>

/* .Call calls */
extern SEXP C_dbc2dbf(SEXP, SEXP);
extern SEXP dbf2dbc(SEXP, SEXP);

static const R_CallMethodDef CallEntries[] = {
    {"dbc2dbf", (DL_FUNC) &C_dbc2dbf, 2},
    {"dbf2dbc", (DL_FUNC) &dbf2dbc, 2},
    {NULL, NULL, 0}
};

void R_init_read_dbc(DllInfo *dll)
{
    R_registerRoutines(dll, NULL, CallEntries, NULL, NULL);
    R_useDynamicSymbols(dll, FALSE);
    R_forceSymbols(dll, TRUE);
}
