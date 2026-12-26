#include <R.h>
#include <Rinternals.h>
#include <stdlib.h> // for NULL
#include <R_ext/Rdynload.h>

/* .C calls */
extern void dbc2dbf(char **, char **, int *, char **);

/* .Call calls */
extern SEXP dbf2dbc(SEXP, SEXP);

static R_NativePrimitiveArgType dbc2dbf_t[] = {
    STRSXP, STRSXP, INTSXP, STRSXP
};

static const R_CMethodDef CEntries[] = {
    {"dbc2dbf", (DL_FUNC) &dbc2dbf, 4, dbc2dbf_t},
    {NULL, NULL, 0, NULL}
};

static const R_CallMethodDef CallEntries[] = {
    {"dbf2dbc", (DL_FUNC) &dbf2dbc, 2},
    {NULL, NULL, 0}
};

void R_init_read_dbc(DllInfo *dll)
{
    R_registerRoutines(dll, CEntries, CallEntries, NULL, NULL);
    R_useDynamicSymbols(dll, FALSE);
}
