#' Compress a standard DBF file into a DBC file (Experimental)
#'
#' This function compresses a standard DBF file into a DBC file using the PKWare DCL Implode algorithm. This functionality is experimental and may be subject to change.
#'
#' @param input The input DBF file path.
#' @param output The output DBC file path.
#' @return TRUE if successful.
#' @export
#' @examples
#' \dontrun{
#' # Compress a file
#' dbf2dbc("data.dbf", "data.dbc")
#' }
dbf2dbc <- function(input, output) {
  if (!is.character(input) || length(input) != 1L || is.na(input) || !nzchar(input)) {
    stop("'input' must be a single non-empty character string")
  }
  if (!is.character(output) || length(output) != 1L || is.na(output) || !nzchar(output)) {
    stop("'output' must be a single non-empty character string")
  }
  if (!file.exists(input)) {
    stop("Input file does not exist")
  }
  
  input <- path.expand(input)
  output <- path.expand(output)
  
  invisible(.Call("dbf2dbc", input, output))
}
