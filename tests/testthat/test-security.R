test_that("adversarial security and regression suite passes", {
  script <- testthat::test_path("..", "test-security-base.R")
  expect_true(file.exists(script))
  out <- capture.output(source(script, local = new.env(parent = globalenv())))
  expect_true(any(grepl("ALL BASE R ADVERSARIAL SECURITY & REGRESSION TESTS PASSED.", out, fixed = TRUE)))
})
