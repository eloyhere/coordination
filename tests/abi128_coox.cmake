# ABI regression test: a 128-bit fix shape must survive the .coox writer.
#
# Two inputs are checked:
#   * a single module (.coo)
#   * a two-package build (coord.pkg dependency)
#
# The readable interface must spell out @Length/@Radix/@Power with their
# arguments. Emitting a bare `fix` would silently turn the public shape into
# the default @Length(64) @Radix(10) @Power(0).

if(NOT DEFINED COORC OR NOT DEFINED LIB OR NOT DEFINED APP OR NOT DEFINED WORK)
  message(FATAL_ERROR "abi128_coox.cmake requires COORC, LIB, APP and WORK")
endif()

file(MAKE_DIRECTORY "${WORK}")

function(expect_contains content needle label)
  string(FIND "${content}" "${needle}" position)
  if(position EQUAL -1)
    message(FATAL_ERROR
      "${label}: missing interface text:\n  ${needle}\n--- interface ---\n${content}")
  endif()
endfunction()

function(expect_absent content needle label)
  string(FIND "${content}" "${needle}" position)
  if(NOT position EQUAL -1)
    message(FATAL_ERROR
      "${label}: unexpected degraded interface text:\n  ${needle}\n--- interface ---\n${content}")
  endif()
endfunction()

# --- Single module ---------------------------------------------------------
set(MODULE_COOX "${WORK}/module.coox")
execute_process(
  COMMAND "${COORC}" check "${LIB}" --emit-coox "${MODULE_COOX}"
  RESULT_VARIABLE module_result
  OUTPUT_VARIABLE module_stdout
  ERROR_VARIABLE module_stderr)
if(NOT module_result EQUAL 0)
  message(FATAL_ERROR "coorc check --emit-coox failed\n${module_stdout}\n${module_stderr}")
endif()
if(NOT EXISTS "${MODULE_COOX}")
  message(FATAL_ERROR "module interface was not written")
endif()
file(READ "${MODULE_COOX}" module_content)

expect_contains("${module_content}"
  "export @Length(128) @Radix(10) @Power(2) fix scale(@Length(128) @Radix(10) @Power(2) fix value);"
  "module / function return+parameter")
expect_contains("${module_content}"
  "@Length(128) @Radix(10) @Power(2) fix balance;"
  "module / class field")
expect_contains("${module_content}"
  "Ledger(@Length(128) @Radix(10) @Power(2) fix opening);"
  "module / constructor parameter")
expect_contains("${module_content}"
  "@Length(128) @Radix(10) @Power(2) fix deposit(@Length(128) @Radix(10) @Power(2) fix amount);"
  "module / method return+parameter")
expect_contains("${module_content}"
  "Array<@Length(128) @Radix(10) @Power(2) fix> values"
  "module / container element")
expect_contains("${module_content}"
  "OrderedMap<string, @Length(128) @Radix(10) @Power(2) fix> table"
  "module / map value")
expect_contains("${module_content}"
  "@Length(128) @Radix(2) @Power(0) fix mask();"
  "module / non-decimal radix")
expect_absent("${module_content}" "export fix scale(fix value);"
  "module / default shape")
expect_absent("${module_content}" "@Length @Radix @Power"
  "module / argument-less annotations")

# --- Two packages ----------------------------------------------------------
set(PACKAGE_COOX "${WORK}/package.coox")
execute_process(
  COMMAND "${COORC}" check "${APP}" --emit-coox "${PACKAGE_COOX}"
  RESULT_VARIABLE package_result
  OUTPUT_VARIABLE package_stdout
  ERROR_VARIABLE package_stderr)
if(NOT package_result EQUAL 0)
  message(FATAL_ERROR "package coorc check --emit-coox failed\n${package_stdout}\n${package_stderr}")
endif()
if(NOT EXISTS "${PACKAGE_COOX}")
  message(FATAL_ERROR "package interface was not written")
endif()
file(READ "${PACKAGE_COOX}" package_content)

expect_contains("${package_content}"
  "export @Length(128) @Radix(10) @Power(2) fix scale(@Length(128) @Radix(10) @Power(2) fix value);"
  "package / function return+parameter")
expect_contains("${package_content}"
  "@Length(128) @Radix(10) @Power(2) fix balance;"
  "package / class field")
expect_contains("${package_content}"
  "Array<@Length(128) @Radix(10) @Power(2) fix> values"
  "package / container element")
expect_contains("${package_content}"
  "OrderedMap<string, @Length(128) @Radix(10) @Power(2) fix> table"
  "package / map value")
expect_absent("${package_content}" "export fix scale(fix value);"
  "package / default shape")
