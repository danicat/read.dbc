# dbf2dbc.R
# Copyright 2025 Daniela Petruzalek
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

#' Compress a standard DBF file into a DBC file (Experimental)
#'
#' This function compresses a standard DBF file into a DBC file using the PKWare DCL Implode algorithm. This functionality is experimental and may be subject to change.
#'
#' @param input The input DBF file path.
#' @param output The output DBC file path.
#' @return Returns \code{TRUE} invisibly on success; throws an error on failure.
#' @export
#' @examples
#' dbc_in  <- system.file("files/sids.dbc", package = "read.dbc")
#' dbf_tmp <- tempfile(fileext = ".dbf")
#' dbc_out <- tempfile(fileext = ".dbc")
#' dbc2dbf(dbc_in, dbf_tmp)
#' dbf2dbc(dbf_tmp, dbc_out)
#' unlink(c(dbf_tmp, dbc_out))
dbf2dbc <- function(input, output) {
  if (!is.character(input) || length(input) != 1L || is.na(input) || !nzchar(input)) {
    stop("'input' must be a single non-empty character string")
  }
  if (!is.character(output) || length(output) != 1L || is.na(output) || !nzchar(output)) {
    stop("'output' must be a single non-empty character string")
  }

  input <- path.expand(input)
  output <- path.expand(output)

  invisible(.Call(C_dbf2dbc, input, output))
}
