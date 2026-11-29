add_executable(coord_tests unit/main.cpp)
target_link_libraries(coord_tests PRIVATE coorc_core)
if(MSVC)
  target_compile_options(coord_tests PRIVATE /EHsc /utf-8)
endif()
add_test(NAME coord_unit COMMAND coord_tests)

# Package manager end-to-end coverage. This test only needs `coorc` itself
# (local file registries, no network, no host compiler) so it runs on every
# platform.
add_test(NAME coord_e2e_packages
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_packages
    -P ${CMAKE_CURRENT_SOURCE_DIR}/package_manager.cmake)

# --- Native bridge (project-configured C/C++ interop) ----------------------
# The native tests read the toolchain from coordination.toml; the scripts never
# rely on coorc guessing a compiler.
if(MSVC)
  set(COORD_NATIVE_FLAVOR msvc)
  set(COORD_NATIVE_OBJEXT ".obj")
else()
  set(COORD_NATIVE_FLAVOR gnu)
  set(COORD_NATIVE_OBJEXT ".o")
endif()

# Fail-closed configuration: target/toolchain/cc/cxx/objects are mandatory and
# are never defaulted to the host compiler.
add_test(NAME coord_e2e_native_config
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_native_config
    -P ${CMAKE_CURRENT_SOURCE_DIR}/native_config.cmake)

# Annotation syntax: @Native(file:, abi:, symbol:), the removed legacy form and
# the move-only native class diagnostics.
add_test(NAME coord_e2e_native_annotations
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_native_annotations
    -P ${CMAKE_CURRENT_SOURCE_DIR}/native_annotations.cmake)

# C functions through the generated bridge: the project's own build produces the
# object, coorc compiles only bridge + main.
add_test(NAME coord_e2e_native_c_functions
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_native_c_functions
    -DEXAMPLES=${CMAKE_CURRENT_SOURCE_DIR}/../examples/native
    -DMODE=c
    -DCC=${CMAKE_CXX_COMPILER}
    -DCXX=${CMAKE_CXX_COMPILER}
    -DFLAVOR=${COORD_NATIVE_FLAVOR}
    -DOBJEXT=${COORD_NATIVE_OBJEXT}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/native_build.cmake)

# C++ class through the generated bridge: opaque handle, external new/delete,
# constructor/method overloads and destructor ordering.
add_test(NAME coord_e2e_native_cpp_class
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_native_cpp_class
    -DEXAMPLES=${CMAKE_CURRENT_SOURCE_DIR}/../examples/native
    -DMODE=class
    -DCC=${CMAKE_CXX_COMPILER}
    -DCXX=${CMAKE_CXX_COMPILER}
    -DFLAVOR=${COORD_NATIVE_FLAVOR}
    -DOBJEXT=${COORD_NATIVE_OBJEXT}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/native_build.cmake)

# Cross-target compile-only: the front end and bridge follow [build].target and
# never fall back to the host compiler.
add_test(NAME coord_e2e_native_cross
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_native_cross
    -DEXAMPLES=${CMAKE_CURRENT_SOURCE_DIR}/../examples/native
    -DCC=${CMAKE_CXX_COMPILER}
    -DCXX=${CMAKE_CXX_COMPILER}
    -DFLAVOR=${COORD_NATIVE_FLAVOR}
    -DOBJEXT=${COORD_NATIVE_OBJEXT}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/native_cross.cmake)

# @Unsafe/@Safe gating of the migrated native calls.
add_test(NAME coord_e2e_native_unsafe
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_native_unsafe
    -DCC=${CMAKE_CXX_COMPILER}
    -DFLAVOR=${COORD_NATIVE_FLAVOR}
    -DOBJEXT=${COORD_NATIVE_OBJEXT}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/native_unsafe.cmake)

# End-to-end: `coorc build` lowers to C++, compiles and links with the host
# compiler, runs the executable and compares the observable destruction order.
# --- Host-compiler end-to-end suite -----------------------------------------
# Everything below drives coorc only. `check`/`--emit-cpp` stay in the front
# end; `build`/`run`/`test` invoke the host C++ compiler that the driver
# selects (MSVC on Windows, c++/g++ on POSIX). Both the front end and the
# generated C++ are platform-neutral, so these tests are registered on every
# platform. A genuinely OS-bound case must carry its own if(WIN32)/if(UNIX)
# guard with a comment; never wrap this whole section in a compiler guard.
add_test(NAME coord_e2e_raii
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/raii.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_raii
    -DEXPECTED=scope1|~B|~A|scope2|~B|~A|done
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_comptime
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/consts.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_consts
    -DEXPECTED=55
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_enum
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/enum.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_enum
    -DEXPECTED=3
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_hello
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/hello.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_hello
    -DEXPECTED="hello, coordination|0"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_interface
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/interface.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_interface
    -DEXPECTED=point
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_super
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/super.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_super
    -DEXPECTED=animal|dog|4
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_polymorphism
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/polymorphism.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_polymorphism
    -DEXPECTED=dog|dog
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_enum_methods
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/enum_methods.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_enum_methods
    -DEXPECTED=color|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_optional
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/optional.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_optional
    -DEXPECTED=empty|also-empty
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_conversion
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/conversion.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_conversion
    -DEXPECTED=1|ok
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_result_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/result_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_result_error
    -DEXPECTED=before
    -DEXPECTED_EXIT=1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lengths
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lengths.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lengths
    -DEXPECTED=65|-2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_arrays
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/arrays.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_arrays
    -DEXPECTED=6
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_expect_unwrap
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/expect_unwrap.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_expect_unwrap
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# --- Result/Expect on class methods -----------------------------------------
# A method-level `@Result`/`@Expect` behaves like the free-function form: the
# call site sees the Result/Expect type (`isOk`/`isErr`/`unwrap` resolve), a
# normal `return value;` is a success, `return error(...)` and a discarded
# Result call bubble out, and `return someResultExpr;` forwards that Result
# directly (including the builtin `readFile`) instead of wrapping it again.
add_test(NAME coord_e2e_result_method_success
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/result_method_success.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_result_method_success
    -DEXPECTED="true|42|30|true|80"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_result_method_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/result_method_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_result_method_error
    -DEXPECTED="before|3"
    -DEXPECTED_EXIT=1
    "-DEXPECT_STDERR=division by zero"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_result_method_forward
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/result_method_forward.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_result_method_forward
    -DEXPECTED="true|forwarded|forwarded|true"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_result_method_type_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/result_method_type_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_result_method_type_error
    "-DEXPECT_SUBSTRING=cannot return"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_result_method_unhandled_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/result_method_unhandled_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_result_method_unhandled_error
    -DEXPECT_SUBSTRING=E2050
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_if_let
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/if_let.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_if_let
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_imports
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/modules/main.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_imports
    -DEXPECTED=5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_line
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/line_directive.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_line
    -DEXPECTED=ok
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_platform
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/platform.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_platform
    -DEXPECTED=true|true|true|true|true|true|true|true|true|true|true|true|true|true|true|true|true|true|true|true|true|true|true
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_coox
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/hello.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_coox
    -P ${CMAKE_CURRENT_SOURCE_DIR}/coox.cmake)

add_test(NAME coord_e2e_outline
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/hello.coo
    -P ${CMAKE_CURRENT_SOURCE_DIR}/outline.cmake)

add_test(NAME coord_e2e_outline_docs_full
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/docs_outline.coo
    -DEXTRA=--docs
    -DNEEDLE=@return
    -P ${CMAKE_CURRENT_SOURCE_DIR}/outline.cmake)
add_test(NAME coord_e2e_outline_docs
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/docs_outline.coo
    -DNEEDLE=/// 
    -P ${CMAKE_CURRENT_SOURCE_DIR}/outline.cmake)
add_test(NAME coord_e2e_project
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/project
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_project
    -DEXPECTED=5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_optional_methods
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/optional_methods.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_optional_methods
    -DEXPECTED=empty|false|5|5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_test_mode
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/test_sample.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_test_mode
    -P ${CMAKE_CURRENT_SOURCE_DIR}/coordin_test.cmake)

add_test(NAME coord_e2e_deps
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DMANIFEST=${CMAKE_CURRENT_SOURCE_DIR}/../examples/deps/coordination.toml
    -P ${CMAKE_CURRENT_SOURCE_DIR}/deps.cmake)

add_test(NAME coord_e2e_queue
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/queue.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_queue
    -DEXPECTED=3|false|0|1|2|0
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_queue_index
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/queue_index.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_queue_index
    -DEXPECTED=7|2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_queue_for
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/queue_for.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_queue_for
    -DEXPECTED=6
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_queue_literal
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/queue_literal.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_queue_literal
    -DEXPECTED=3|1|3
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_array_view
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/array_view.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_array_view
    -DEXPECTED=3|2|false
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_map
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/map.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_map
    -DEXPECTED=2|true|30|false|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_set
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/set.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_set
    -DEXPECTED=2|true|false|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_unordered
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/unordered.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_unordered
    -DEXPECTED=2|30|2|true
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_length128
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/length128.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_length128
    -DEXPECTED=65|66|132
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_test_filter
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/test_sample.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_test_filter
    -P ${CMAKE_CURRENT_SOURCE_DIR}/filter.cmake
)

add_test(NAME coord_e2e_invocation
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/invocation.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_invocation
    -DEXPECTED=before|work|after|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_invocation_multi
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/invocation_multi.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_invocation_multi
    -DEXPECTED=first-before|second-before|3|second-after|first-after|4
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_generated
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/generated.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_generated
    -DEXPECTED=42
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_serializable
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/serializable.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_serializable
    -DEXPECTED=2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# Annotation processors: annotation + ProxyHandler hierarchy, and the Sema
# rejections for non-annotation implementers, missing process overrides and
# invalid process signatures.
add_test(NAME coord_e2e_annotation_processor
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/annotation_processor.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_annotation_processor
    -DEXPECTED=1|get|value|7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_annotation_processor_class_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/annotation_processor_class_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_annotation_processor_class_error
    -DEXPECT_SUBSTRING=E2060
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_annotation_processor_missing_process_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/annotation_processor_missing_process_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_annotation_processor_missing_process_error
    -DEXPECT_SUBSTRING=E2060
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_annotation_processor_signature_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/annotation_processor_signature_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_annotation_processor_signature_error
    -DEXPECT_SUBSTRING=E2058
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_proxy_call
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_call.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_call
    -DEXPECTED=trap|run
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_fields
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_fields.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_fields
    -DEXPECTED=set|get|7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_trap_args
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_trap_args.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_trap_args
    -DEXPECTED=7|value|7|run|run
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_invocation_method
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/invocation_method.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_invocation_method
    -DEXPECTED=before|work|after|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_invocation_method_multi
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/invocation_method_multi.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_invocation_method_multi
    -DEXPECTED=first-before|second-before|3|second-after|first-after|4
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_invocation_virtual
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/invocation_virtual.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_invocation_virtual
    -DEXPECTED=before|child|after|2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_invocation_values
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/invocation_values.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_invocation_values
    -DEXPECTED=8
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake
)

add_test(NAME coord_e2e_invocation_method_values
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/invocation_method_values.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_invocation_method_values
    -DEXPECTED=8
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_reflection
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/reflection.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_reflection
    -DEXPECTED=Data|class|2|1|first|integer|run|void|2|integer|string|1|Marker|true|false
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_ownership
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/ownership.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_ownership
    -DEXPECTED=7|7|9|8
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_ownership_move
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/ownership_move.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_ownership_move
    -DEXPECTED=1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_optional_ownership
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/optional_ownership.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_optional_ownership
    -DEXPECTED=false|true|7|7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_determinism
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/serializable.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_determinism
    -P ${CMAKE_CURRENT_SOURCE_DIR}/determinism.cmake)

add_test(NAME coord_e2e_two_packages
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/two_packages/app
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_two_packages
    -DEXPECTED=42
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_two_packages_deps
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/two_packages/app
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_two_packages_deps
    -DEXPECTED=lib|app
    -P ${CMAKE_CURRENT_SOURCE_DIR}/package_deps.cmake)

add_test(NAME coord_e2e_packages_build
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_packages_build
    -DBUILD=1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/package_manager.cmake)

add_test(NAME coord_e2e_cycle
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/cycle/a
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_cycle
    -DEXPECT_SUBSTRING=cyclic
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_incremental
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/hello.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_incremental
    -P ${CMAKE_CURRENT_SOURCE_DIR}/incremental.cmake)

add_test(NAME coord_e2e_incremental_coox
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_incremental_coox
    -P ${CMAKE_CURRENT_SOURCE_DIR}/incremental_coox.cmake)

add_test(NAME coord_e2e_import_selective
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/selective/main.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_import_selective
    -DEXPECTED=4
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_import_selective_negative
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/selective/bad.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_import_selective_negative
    -DEXPECT_SUBSTRING=E2004
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_import_alias
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/selective/alias.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_import_alias
    -DEXPECTED=4
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_import_alias_type
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/selective/alias_type.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_import_alias_type
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_main_args
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/main_args.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_main_args
    -DEXPECTED=1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_main_argc
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/main_argc.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_main_argc
    -DEXPECTED=1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_js_import
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/js_modules/main.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_js_import
    -DEXPECTED=4
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_old_import_removed
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/js_modules/old_import.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_old_import_removed
    -DEXPECT_SUBSTRING=E1101
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_references
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/references.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_references
    -DEXPECTED=6|7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_operators_incdec
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/operators_incdec.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_operators_incdec
    -DEXPECTED=10|11|12|12|11|10
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_optional_access
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/optional_access.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_optional_access
    -DEXPECTED=2|missing|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_operators_shift
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/operators_shift.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_operators_shift
    -DEXPECTED=8|0|4|24
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_switch
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/switch.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_switch
    -DEXPECTED=two|fallback|green|b
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_switch_old_syntax_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/switch_old_syntax_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_switch_old_syntax_error
    "-DEXPECT_SUBSTRING=after 'case'"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_switch_missing_paren_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/switch_missing_paren_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_switch_missing_paren_error
    "-DEXPECT_SUBSTRING=after 'case'"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_switch_missing_brace_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/switch_missing_brace_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_switch_missing_brace_error
    -DEXPECT_SUBSTRING=must be a block
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_switch_multi_value
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/switch_multi_value.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_switch_multi_value
    -DEXPECTED=small
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_switch_multi_value_type_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/switch_multi_value_type_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_switch_multi_value_type_error
    -DEXPECT_SUBSTRING=E2005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_destructure
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/destructure.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_destructure
    -DEXPECTED=1|a|get|7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_type_aliases
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/type_aliases.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_type_aliases
    -DEXPECTED=3|coordination|1.5|2.5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_std_io
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/std_io.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_std_io
    -DEXPECTED=written|exists|hello|true|true
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_get_class
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/get_class.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_get_class
    -DEXPECTED=Point|Point|Point|integer
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_match
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/match.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_match
    -DEXPECTED=green
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_get_super_class
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/get_super_class.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_get_super_class
    -DEXPECTED=integer|Object|Object
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_reflect_types
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/reflect_types.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_reflect_types
    -DEXPECTED=x|1|1|2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_descriptor_fields
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/descriptor_fields.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_descriptor_fields
    -DEXPECTED=Point|1|Base|2|2|y|add|PointDocs.|integer|integer|LengthDocs.|2|x|y|length|true|false|true|1|-1|0|x|0|integer|Point|1|1|length|integer|Point|0|1|LengthDocs.|2|integer,integer|0
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_float
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/float.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_float
    -DEXPECTED=1.5|3.25|3.25
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix
    -DEXPECTED=19.99|20|19.98|true|true|2.5|21.49|true|19.99|1.5|3|3
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix_radix
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_radix.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_radix
    -DEXPECTED=10|0.1|0.5|0.12|12
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix_power_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_power_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_power_error
    -DEXPECT_SUBSTRING=E2103
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_fix_conversion
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_conversion.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_conversion
    -DEXPECTED=1.5|1.1|1.5|2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix_operators
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_operators.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_operators
    -DEXPECTED=1.9|1.1|0.6|3.75|0.3|-1.5|true|0|1.9|1.9|-1.51|3|0.75|2.5|3.5|2.5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix_division_target
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_division_target.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_division_target
    -DEXPECTED=0.33|0.3333
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix_lengths
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_lengths.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_lengths
    -DEXPECTED=2|3|1.25
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix_wide_product
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_wide_product.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_wide_product
    -DEXPECTED=2.25
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix_conversion_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_conversion_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_conversion_error
    -DEXPECT_SUBSTRING=E2109
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_fix_bitwise_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_bitwise_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_bitwise_error
    -DEXPECT_SUBSTRING=E2111
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_fix_scale_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_scale_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_scale_error
    -DEXPECT_SUBSTRING=E2102
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_fix128_operators
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix128_operators.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix128_operators
    -DEXPECTED=1.5|0.4|1.9|1.1|0.6|0.6|3.75|0.3|-1.5|true|0|1.9|1.9|-1.51|3|0.75|2.5|3.5|2.5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix128_integer
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix128_integer.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix128_integer
    -DEXPECTED=170141183460469231731687303715884105727|170141183460469231731687303715884105726|56713727820156410577229101238628035242|1|1267650600228229401496703205376|-1|1000000000000000000000000000000000000|100000000000000000000000000000000000000|11111111|fff
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix128_conversion
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix128_conversion.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix128_conversion
    -DEXPECTED=1.5|1.1|1.5|1.5|1000000000000000000|11|0.5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix128_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix128_overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix128_overflow
    -DEXPECT_STDERR=fix overflow
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_fix128_divzero
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix128_divzero.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix128_divzero
    -DEXPECT_STDERR=fix division by zero
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_fix128_literal_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix128_literal_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix128_literal_error
    -DEXPECT_SUBSTRING=E2105
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

# --- Cross-module / cross-package @Length(128) fix ABI ---------------------
# The exported API keeps @Length(128) @Radix(10) @Power(2) on function
# signatures, class fields, container elements and map values. The printed
# values are wider than 64 bits, so a degraded default shape cannot pass.
add_test(NAME coord_e2e_abi128_modules
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/abi128/main.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_abi128_modules
    -DEXPECTED=5000000000000000000000000000|1.5|1.2345|11111111|10000000000000000000000000000|10000000000000000000000000010|10000000000000000000000000020|10000000000000000000000000010|10000000000000000000000000000
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_abi128_packages
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/abi128/app
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_abi128_packages
    -DEXPECTED=5000000000000000000000000000|1.5|1.2345|11111111|10000000000000000000000000000|10000000000000000000000000010|10000000000000000000000000020|10000000000000000000000000010|10000000000000000000000000000
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_abi128_packages_deps
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/abi128/app
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_abi128_packages_deps
    -DEXPECTED=abi128lib|abi128app
    -P ${CMAKE_CURRENT_SOURCE_DIR}/package_deps.cmake)

add_test(NAME coord_e2e_abi128_coox
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DLIB=${CMAKE_CURRENT_SOURCE_DIR}/../examples/abi128/lib.coo
    -DAPP=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/abi128/app
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_abi128_coox
    -P ${CMAKE_CURRENT_SOURCE_DIR}/abi128_coox.cmake)

add_test(NAME coord_e2e_abi128_shape_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/abi128/shape_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_abi128_shape_error
    -DEXPECT_SUBSTRING=E2109
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_abi128_container_shape_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/abi128/container_shape_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_abi128_container_shape_error
    -DEXPECT_SUBSTRING=E2005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

# The C ABI has no portable 128-bit type: the @Native signature must be
# rejected explicitly and no bridge may be generated.
add_test(NAME coord_e2e_abi128_native_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/abi128/native128_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_abi128_native_error
    -DEXPECT_SUBSTRING=128-bit
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_fix_copy
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_copy.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_copy
    -DEXPECTED=1.5|1.5|1.5|1.5|1.5|3|3
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_fix_container_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/fix_container_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_fix_container_error
    -DEXPECT_SUBSTRING=E2109
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

# --- Container element numeric annotations ----------------------------------
# A container element type may carry @Length/@Radix/@Power. Literals, index
# writes, pushFront/pushBack, for-in and map set/get all use the annotated
# element shape; an unannotated element keeps the E2109 rule.
add_test(NAME coord_e2e_container_array_fix
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/container_array_fix.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_container_array_fix
    -DEXPECTED=1.5|2.5|1.25|3.75|4.5|4|12|4.5|1.25|2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_container_queue_fix
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/container_queue_fix.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_container_queue_fix
    -DEXPECTED=2|2|1000000000000000000|2|1000000000000000000|true
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_container_map_fix
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/container_map_fix.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_container_map_fix
    -DEXPECTED=3|true|1.5|2.25|3.5|2|false|true|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_container_radix_fix
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/container_radix_fix.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_container_radix_fix
    -DEXPECTED=0.1|0.01|0.001|0.11|1.001|3
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_container_element_annotation_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/container_element_annotation_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_container_element_annotation_error
    -DEXPECT_SUBSTRING=E2101
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_container_element_length_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/container_element_length_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_container_element_length_error
    -DEXPECT_SUBSTRING=E2057
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_container_shape_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/container_shape_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_container_shape_error
    -DEXPECT_SUBSTRING=E2005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_container_push_shape_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/container_push_shape_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_container_push_shape_error
    -DEXPECT_SUBSTRING=E2109
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_determinism_reflection
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/reflection.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_determinism_reflection
    -P ${CMAKE_CURRENT_SOURCE_DIR}/determinism.cmake)

add_test(NAME coord_e2e_proxy_annotation
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_annotation.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_annotation
    -DEXPECTED=get|value|7|call|run|run
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# Method-level @Proxy: the trap wraps only the annotated method's call sites,
# keeps parameters/returns, expands for annotation and runtime handlers, and
# stacks inside a class-level @Proxy (method trap first, then class trap).
add_test(NAME coord_e2e_proxy_method_call
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_method_call.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_method_call
    -DEXPECTED=call|bump|call|bump|2|0
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_method_values
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_method_values.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_method_values
    -DEXPECTED=call|add|5|call|label|value:x
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_method_stacking
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_method_stacking.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_method_stacking
    -DEXPECTED=method|run|class|run|run|class|status|status
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_method_handler_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_method_handler_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_method_handler_error
    -DEXPECT_SUBSTRING=E2074
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_proxy_method_no_call_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_method_no_call_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_method_no_call_error
    -DEXPECT_SUBSTRING=E2063
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_proxy_method_constructor_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_method_constructor_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_method_constructor_error
    -DEXPECT_SUBSTRING=E2040
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_proxy_method_destructor_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_method_destructor_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_method_destructor_error
    -DEXPECT_SUBSTRING=E2063
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_proxy_method_virtual_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_method_virtual_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_method_virtual_error
    -DEXPECT_SUBSTRING=E2063
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_proxy_method_interface_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_method_interface_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_method_interface_error
    -DEXPECT_SUBSTRING=E2063
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_proxy_runtime_method
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_runtime_method.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_runtime_method
    -DEXPECTED=trap|work|work
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_runtime_class
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_runtime_class.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_runtime_class
    -DEXPECTED=trap|work|work
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_runtime_fields
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_runtime_fields.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_runtime_fields
    -DEXPECTED=set|7|get|value|7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_retention_state
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_retention_state.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_retention_state
    -DEXPECTED=1|run|2|run
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_per_object
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_per_object.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_per_object
    -DEXPECTED=1|run|2|run|1|run
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_object_fields
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_object_fields.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_object_fields
    -DEXPECTED=1|2|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_cleanup
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_cleanup.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_cleanup
    -DEXPECTED=1|run|2|run|1|run|2|run
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# @Proxy member queries: @Has/@Delete/@Keys/@Describe traps and their static
# fallbacks. Query names are compile-time member names; runtime string lookup
# is rejected.
add_test(NAME coord_e2e_proxy_has
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_has.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_has
    -DEXPECTED="has value|true|has run|false|has dynamic|true|has missing|false"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_keys
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_keys.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_keys
    -DEXPECTED=keys|2|virtual|value
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_describe
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_describe.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_describe
    -DEXPECTED=value|virtual|Box|99|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_delete
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_delete.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_delete
    -DEXPECTED="delete value|1|delete value|2|has value|true"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_member_fallback
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_member_fallback.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_member_fallback
    -DEXPECTED=true|true|true|false|2|value|label|label|string|Box|1|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_has_signature_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_has_signature_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_has_signature_error
    -DEXPECT_SUBSTRING=E2063
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_proxy_has_runtime_name_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_has_runtime_name_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_has_runtime_name_error
    -DEXPECT_SUBSTRING=E2063
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_proxy_delete_unimplemented_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_delete_unimplemented_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_delete_unimplemented_error
    -DEXPECT_SUBSTRING=E2063
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_proxy_describe_bad_target_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_describe_bad_target_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_describe_bad_target_error
    -DEXPECT_SUBSTRING=E2063
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_runtime_reflector_consistency
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/runtime_reflector_consistency.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_runtime_reflector_consistency
    -DEXPECTED=2|2|first|first|1|1|run|run
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_ownership_fields
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/ownership_fields.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_ownership_fields
    -DEXPECTED=16
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_ownership_return
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/ownership_return.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_ownership_return
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_ownership_param
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/ownership_param.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_ownership_param
    -DEXPECTED=7|9
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_ownership_initializer
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/ownership_initializer.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_ownership_initializer
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_runtime_retention
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/runtime_retention.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_runtime_retention
    -DEXPECTED=true|false
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_runtime_annotation_value
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/runtime_annotation_value.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_runtime_annotation_value
    -DEXPECTED=true|prod,1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_runtime_reflection
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/runtime_reflection.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_runtime_reflection
    -DEXPECTED=2|baseField|childField|2|baseMethod|Base|true|false|integer|void
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_optional_policies
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/optional_policies.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_optional_policies
    -DEXPECTED=false|0|7|42|0|7|8
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_optional_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/optional_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_optional_error
    -DEXPECT_SUBSTRING=E2048
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_optional_implicit
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/optional_implicit.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_optional_implicit
    -DEXPECTED=9|5|9
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_constructure
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/constructure.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_constructure
    -DEXPECTED=3|hi|6|ok|9|named
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_constructure_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/constructure_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_constructure_error
    -DEXPECT_SUBSTRING=E2076
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_destructure_annotation
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/destructure_annotation.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_destructure_annotation
    -DEXPECTED=2|a!
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_proxy_construct_destructure
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/proxy_construct_destructure.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_proxy_construct_destructure
    -DEXPECTED="construct|5|destructure value|5"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_retention_block
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/retention_block.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_retention_block
    -DCOORC_FLAGS=--print-consts
    -DEXPECTED=compile-time|runtime
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_radix
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/radix.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_radix
    -DEXPECTED=658
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_radix_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/radix_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_radix_error
    -DEXPECT_SUBSTRING=E2100
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_radix_zero_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/radix_zero_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_radix_zero_error
    -DEXPECT_SUBSTRING=E2100
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_default_init
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/default_init.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_default_init
    -DEXPECTED=0|true|false|0|true
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_weak
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/weak.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_weak
    -DEXPECTED=false|true|7|true|7|true|false
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_bounds
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/bounds.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_bounds
    -DEXPECTED=20|5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_optional_params
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/optional_params.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_optional_params
    -DEXPECTED=0|42|7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_division
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/division.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_division
    -DEXPECTED=3|1|-3|-1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_overflow
    -DEXPECTED=9223372036854775807|9223372036854775807|9223372036854775807
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_optional_fields
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/optional_fields.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_optional_fields
    -DEXPECTED=false|0|0|5|7|7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_optional_return
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/optional_return.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_optional_return
    -DEXPECTED=false|9|0|0|42
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_compound
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/compound.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_compound
    -DEXPECTED=7|21|21|22|23|11|3|2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_shift
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/shift.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_shift
    -DEXPECTED=8|16|12|18446744073709551616
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_share_cycle
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/share_cycle.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_share_cycle
    -DEXPECTED=done
    -DEXPECT_STDERR=W0005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_share_cycle_ctor
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/share_cycle_ctor.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_share_cycle_ctor
    -DEXPECTED=done
    -DEXPECT_STDERR=W0005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lambda
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lambda.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lambda
    -DEXPECTED=42|15|16|21|20|10
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lambda_capture
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lambda_capture.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lambda_capture
    -DEXPECTED=5|12|30|101|4|0|15|15
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lambda_this
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lambda_this.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lambda_this
    -DEXPECT_SUBSTRING=E2087
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lambda_interface
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lambda_interface.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lambda_interface
    -DEXPECTED=42|10|noisy
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# --- Generic lambdas ---------------------------------------------------------
# A generic lambda is an anonymous generic function: direct calls infer the
# type arguments from the arguments, concrete function targets specialize them,
# and every use is monomorphized. It is never a polymorphic first-class value.
add_test(NAME coord_e2e_generic_lambda
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/generic_lambda.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_generic_lambda
    -DEXPECTED=1|generic|42|42|42|10|11|9
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_generic_lambda_capture
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/generic_lambda_capture.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_generic_lambda_capture
    -DEXPECTED=15|3|7|7|11|22
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_generic_lambda_constraint
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/generic_lambda_constraint.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_generic_lambda_constraint
    -DEXPECTED=42|42|7|7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_generic_lambda_constraint_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/generic_lambda_constraint_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_generic_lambda_constraint_error
    -DEXPECT_SUBSTRING=E2124
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_generic_lambda_infer_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/generic_lambda_infer_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_generic_lambda_infer_error
    -DEXPECT_SUBSTRING=E2123
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_generic_lambda_storage_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/generic_lambda_storage_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_generic_lambda_storage_error
    -DEXPECT_SUBSTRING=E2125
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_generic_lambda_partial_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/generic_lambda_partial_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_generic_lambda_partial_error
    -DEXPECT_SUBSTRING=E2123
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_match_patterns
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/match_patterns.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_match_patterns
    -DEXPECTED=small|b|green|positive|outside|on
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_if_expression
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/if_expression.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_if_expression
    -DEXPECTED=9|big|1|yes
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_match_missing
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/match_missing.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_match_missing
    -DEXPECT_SUBSTRING=E2077
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_match_no_wildcard
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/match_no_wildcard.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_match_no_wildcard
    -DEXPECT_SUBSTRING=E2077
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_match_bad_pattern
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/match_bad_pattern.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_match_bad_pattern
    -DEXPECT_SUBSTRING=E2024
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_if_expression_type_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/if_expression_type_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_if_expression_type_error
    -DEXPECT_SUBSTRING=E2005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_method_ref
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/method_ref.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_method_ref
    -DEXPECTED=42|15|11|25|17
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_method_ref_escape
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/method_ref_escape.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_method_ref_escape
    -DEXPECT_SUBSTRING=E2039
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_method_ref_unbound
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/method_ref_unbound.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_method_ref_unbound
    -DEXPECTED=15|11|22|33|17|42|11
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_method_ref_unbound_receiver_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/method_ref_unbound_receiver_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_method_ref_unbound_receiver_error
    -DEXPECT_SUBSTRING=E2005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_method_ref_static
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/method_ref_static.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_method_ref_static
    -DEXPECTED=42|10|8|42|12|14
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_method_ref_bound
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/method_ref_bound.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_method_ref_bound
    -DEXPECTED=15|11|17|15|16|16|18
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lambda_function_pointer
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lambda_function_pointer.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lambda_function_pointer
    -DEXPECTED=42|42|6|10|12|42
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lambda_function_pointer_capture_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lambda_function_pointer_capture_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lambda_function_pointer_capture_error
    -DEXPECT_SUBSTRING=E2079
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_functional_interface
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/functional_interface.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_functional_interface
    -DEXPECTED=42|20|10|9|functional|true|false|9|5|action|else
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_functional_interface_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/functional_interface_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_functional_interface_error
    -DEXPECT_SUBSTRING=E2004
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_functional_interface_arity_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/functional_interface_arity_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_functional_interface_arity_error
    -DEXPECT_SUBSTRING=E2097
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_functional_interface_methods_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/functional_interface_methods_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_functional_interface_methods_error
    -DEXPECT_SUBSTRING=E2079
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_thread
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/thread.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_thread
    -DEXPECTED=true|false|true|42|false
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_thread_capture_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/thread_capture_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_thread_capture_error
    -DEXPECT_SUBSTRING=E2090
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_thread_this_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/thread_this_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_thread_this_error
    -DEXPECT_SUBSTRING=E2090
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_thread_copy_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/thread_copy_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_thread_copy_error
    -DEXPECT_SUBSTRING=E2090
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_mutex
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/mutex.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_mutex
    -DEXPECTED=2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_mutex_copy_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/mutex_copy_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_mutex_copy_error
    -DEXPECT_SUBSTRING=E2091
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_mutex_assign_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/mutex_assign_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_mutex_assign_error
    -DEXPECT_SUBSTRING=E2091
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

# TimedMutex: tryLockFor (immediate success, timeout while another thread holds
# it, 0 = one immediate attempt, success after release), manual methods, and
# @Lock(Exclusive, ...). Negative/invalid durations and Shared/Reentrant modes
# are negative tests; copy/assign report E2091.
add_test(NAME coord_e2e_timed_mutex
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/timed_mutex.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_timed_mutex
    -DEXPECTED=1|2|3|4|5|6|7|8
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lock_timed_mutex
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_timed_mutex.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_timed_mutex
    -DEXPECTED=3|5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_timed_mutex_copy_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/timed_mutex_copy_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_timed_mutex_copy_error
    -DEXPECT_SUBSTRING=E2091
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_timed_mutex_assign_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/timed_mutex_assign_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_timed_mutex_assign_error
    -DEXPECT_SUBSTRING=E2091
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_timed_mutex_negative_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/timed_mutex_negative_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_timed_mutex_negative_error
    "-DEXPECT_SUBSTRING=tryLockFor requires a non-negative duration"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_timed_mutex_argument_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/timed_mutex_argument_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_timed_mutex_argument_error
    "-DEXPECT_SUBSTRING=type mismatch in argument 1"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_timed_mutex_shared_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_timed_mutex_shared_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_timed_mutex_shared_error
    "-DEXPECT_SUBSTRING=Shared @Lock requires a SharedMutex; TimedMutex only supports Exclusive @Lock"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_timed_mutex_reentrant_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_timed_mutex_reentrant_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_timed_mutex_reentrant_error
    "-DEXPECT_SUBSTRING=Reentrant @Lock requires a ReentrantMutex; TimedMutex only supports Exclusive @Lock"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_atomic
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/atomic.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_atomic
    -DEXPECTED=2|5|5|7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_scopedlock_copy_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/scopedlock_copy_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_scopedlock_copy_error
    -DEXPECT_SUBSTRING=E2092
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_atomic_copy_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/atomic_copy_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_atomic_copy_error
    -DEXPECT_SUBSTRING=E2092
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_atomic_assign_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/atomic_assign_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_atomic_assign_error
    -DEXPECT_SUBSTRING=E2092
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_annotation
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_annotation.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_annotation
    -DEXPECTED=2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lock_annotation_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_annotation_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_annotation_error
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_capture
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_capture.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_capture
    -DEXPECTED=0|9|2|5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lock_capture_uncaptured_write
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_capture_uncaptured_write.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_capture_uncaptured_write
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_capture_const_write
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_capture_const_write.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_capture_const_write
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_capture_readonly_method
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_capture_readonly_method.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_capture_readonly_method
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_capture_value_class
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_capture_value_class.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_capture_value_class
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_capture_escape
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_capture_escape.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_capture_escape
    -DEXPECT_SUBSTRING=E2039
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_legacy_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_legacy_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_legacy_error
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_nested_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_nested_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_nested_error
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

# ReentrantMutex: recursive @Lock blocks (method/block/different mutex), plus
# the E2091 non-copyable and E2094 mode/type/nesting/capture diagnostics.
add_test(NAME coord_e2e_reentrant_mutex
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/reentrant_mutex.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_reentrant_mutex
    -DEXPECTED=4|5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_reentrant_mutex_copy_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/reentrant_mutex_copy_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_reentrant_mutex_copy_error
    -DEXPECT_SUBSTRING=E2091
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_reentrant_mutex_assign_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/reentrant_mutex_assign_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_reentrant_mutex_assign_error
    -DEXPECT_SUBSTRING=E2091
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_reentrant_mode_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_reentrant_mode_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_reentrant_mode_error
    "-DEXPECT_SUBSTRING=ReentrantMutex only supports Reentrant @Lock"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_reentrant_shared_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_reentrant_shared_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_reentrant_shared_error
    "-DEXPECT_SUBSTRING=ReentrantMutex only supports Reentrant @Lock"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_reentrant_mutex_type_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_reentrant_mutex_type_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_reentrant_mutex_type_error
    "-DEXPECT_SUBSTRING=Reentrant @Lock requires a ReentrantMutex"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_reentrant_shared_mutex_type_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_reentrant_shared_mutex_type_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_reentrant_shared_mutex_type_error
    "-DEXPECT_SUBSTRING=Reentrant @Lock requires a ReentrantMutex"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_reentrant_normal_nested_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_reentrant_normal_nested_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_reentrant_normal_nested_error
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_reentrant_uncaptured_write_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_reentrant_uncaptured_write_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_reentrant_uncaptured_write_error
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_shared_read
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_shared_read.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_shared_read
    -DEXPECTED=42
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lock_shared_exclusive_write
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_shared_exclusive_write.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_shared_exclusive_write
    -DEXPECTED=2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lock_shared_concurrent_reads
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_shared_concurrent_reads.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_shared_concurrent_reads
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lock_shared_write_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_shared_write_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_shared_write_error
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_shared_mutex_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_shared_mutex_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_shared_mutex_error
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_shared_nested_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_shared_nested_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_shared_nested_error
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_capture_uncaptured_call
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_capture_uncaptured_call.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_capture_uncaptured_call
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lock_capture_value_return
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_capture_value_return.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_capture_value_return
    -DEXPECTED=3
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_copy_deep
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/copy_deep.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_copy_deep
    -DEXPECTED=1|9
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_copy_deep_unique
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/copy_deep_unique.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_copy_deep_unique
    -DEXPECTED=7|9
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_copy_shallow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/copy_shallow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_copy_shallow
    -DEXPECTED=0|2|5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_copy_deep_share_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/copy_deep_share_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_copy_deep_share_error
    -DEXPECT_SUBSTRING=E2095
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_copy_shallow_unique_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/copy_shallow_unique_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_copy_shallow_unique_error
    -DEXPECT_SUBSTRING=E2095
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_copy_explicit_required_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/copy_explicit_required_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_copy_explicit_required_error
    -DEXPECT_SUBSTRING=E2095
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_copy_bad_mode_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/copy_bad_mode_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_copy_bad_mode_error
    -DEXPECT_SUBSTRING=E2095
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_copy_deep_unique_chain
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/copy_deep_unique_chain.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_copy_deep_unique_chain
    -DEXPECTED=1|9
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_copy_deep_nested_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/copy_deep_nested_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_copy_deep_nested_error
    -DEXPECT_SUBSTRING=E2095
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_copy_explicit_shell_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/copy_explicit_shell_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_copy_explicit_shell_error
    -DEXPECT_SUBSTRING=E2095
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_unsafe_pointer_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/unsafe_pointer_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_unsafe_pointer_error
    -DEXPECT_SUBSTRING=E2096
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)


add_test(NAME coord_e2e_lock_capture_deep
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_capture_deep.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_capture_deep
    -DEXPECTED=5|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_lock_capture_shallow_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lock_capture_shallow_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lock_capture_shallow_error
    -DEXPECT_SUBSTRING=E2094
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_scoped_thread
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/scoped_thread.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_scoped_thread
    -DEXPECTED=true|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_atomic_ops
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/atomic_ops.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_atomic_ops
    -DEXPECTED=10|10|20|true|30|false|30|30|25
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_scopedthread_copy_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/scopedthread_copy_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_scopedthread_copy_error
    -DEXPECT_SUBSTRING=E2090
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_scopedthread_assign_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/scopedthread_assign_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_scopedthread_assign_error
    -DEXPECT_SUBSTRING=E2090
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_scopedthread_capture_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/scopedthread_capture_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_scopedthread_capture_error
    -DEXPECT_SUBSTRING=E2090
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_scopedthread_this_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/scopedthread_this_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_scopedthread_this_error
    -DEXPECT_SUBSTRING=E2090
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lambda_escape
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lambda_escape.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lambda_escape
    -DEXPECT_SUBSTRING=E2039
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lambda_escape_scope
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lambda_escape_scope.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lambda_escape_scope
    -DEXPECT_SUBSTRING=E2039
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lambda_unlisted
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lambda_unlisted.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lambda_unlisted
    -DEXPECT_SUBSTRING=E2087
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_lambda_readonly
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/lambda_readonly.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_lambda_readonly
    -DEXPECT_SUBSTRING=E2088
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

# --- Complex numbers -------------------------------------------------------
# A non-generic `complex` value with two components: float by default and the
# same fix shape on both components when the declaration carries @Power.
add_test(NAME coord_e2e_complex_literals
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_literals.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_literals
    -DEXPECTED=0|7|2|7|2.5|7.5|0|1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_complex_arithmetic
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_arithmetic.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_arithmetic
    -DEXPECTED=4|-2|-2|6|11|2|-0.2|0.4|3|2|3|2|2|4|0.5|1|0.4|-0.8|true|true|-1|-2|4|-2
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_complex_methods
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_methods.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_methods
    -DEXPECTED=3|4|5|5|3|-4|-3|-4|0.6|0.8|1|5|5|0.6|0.8
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_complex_fix
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_fix.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_fix
    -DEXPECTED=2|2|7|1.5|2.5|3.5|9.5|-14.5|15.5|2.41|0.65|7.28|7.28|-2|0.27|0.96|2|2|0|7|1.25|2.5
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# `complex` has no type arguments, so a bool component and a nested complex
# component are both rejected by the same non-generic rule.
add_test(NAME coord_e2e_complex_generic_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_generic_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_generic_error
    -DEXPECT_SUBSTRING=E2003
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_complex_nested_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_nested_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_nested_error
    -DEXPECT_SUBSTRING=E2003
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_complex_ordering_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_ordering_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_ordering_error
    -DEXPECT_SUBSTRING=E2005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_complex_mixed_float_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_mixed_float_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_mixed_float_error
    -DEXPECT_SUBSTRING=E2005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_complex_bitwise_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_bitwise_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_bitwise_error
    -DEXPECT_SUBSTRING=E2005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_complex_divzero
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_divzero.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_divzero
    -DEXPECT_STDERR=complex division by zero
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_complex_normalize_zero
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/complex_normalize_zero.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_complex_normalize_zero
    -DEXPECT_STDERR=complex normalize of zero vector
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

# Built-in numeric methods. `fix` keeps its shape and rounds to 0.5 ULP;
# `integer` promotes power/log/exp to float; `float` uses IEEE semantics.
add_test(NAME coord_e2e_numeric_fix_methods
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix_methods.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix_methods
    -DEXPECTED=1.5|1.5|1.5|1.5|8|0.5|8|9|1.414|2.3|3.4|3|2.079
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# 64-bit fix exp/log/pow precision: the expected values are the correctly
# rounded raws from 120-digit decimal references, including values built
# exactly at 1 +/- 10^-18 (the cancellation-heavy boundary) and seeded
# products that cover the whole raw range. The engine is integer-only, so the
# output is byte-identical on MSVC and GCC/Clang.
add_test(NAME coord_e2e_numeric_fix64_transcendentals
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix64_transcendentals.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix64_transcendentals
    -DEXPECTED=0|0.000000000000000001|-0.000000000000000001|1|1|0.000000000000000001|0.999999999999999999|1.000000000000000001|-2.104286590764450276|-3.035843829105016|0.349188532332657323|0.042577476501680419|2.863782476817829133|0.005191583735986295|0.531907340273057342|0.349188532332657323|-0.980829253011726237|-1.415037499278843819|0.612372435695794525|0.229639663385922947|1.632993161855452065|0.086114873769721105|0.745091107671223006|0.612372435695794525|2.079441541679835928|3|2.828427124746190098|0.353553390593273762|1.866065983073614789|2.828427124746190098|0.421442044431305122|0.608012347523150076|1.23456789|1.881676371789154861|0.810000007371000067|2.867971860299718107|1.134772980026511775|1.23456789|-2.460440304393266711|-3.549665025551497489|0.292228235910574237|0.024955514564195433|3.421982810401707466|0.002131134608615811|0.478005953609627662|0.292228235910574237|0.810930216216328764|1.169925001442312363|1.5|3.375|0.666666666666666667|7.59375|1.275424500625790821|1.5|-0.000000002000000001|-0.000000002885390083|0.999999999|0.999999997000000003|1.000000001000000001|0.99999999500000001|0.9999999994|0.999999999|-2.302585093994045685|-3.321928096330057389|0.31622776585872405|0.031622776554249628|3.162277661749518163|0.003162277652262685|0.501187233476916128|0.31622776585872405|2.664456241929416999|2.718281828459045091|0.246596963941606495|6.049647464412945505|0.571209063848814903|1.43332941456034023|-0.951891544159588761|-1.373289210223176424|0.62129717298748479|0.239827031815298249|1.609535731816606346|1.408195759568413143|2.031597038930216683|2.022021755190978051|8.267181488121669446|0.494554520708186417|-1.479612609011714234|-2.134629773457980893|0.477206339287408267|0.108672238450074315|2.095529580544250638|0.932821525104712648|1.345776988303048619|1.594261727886766997|4.052087934502742733|0.627249580484833262|-0.312230219308076421|-0.450452989011435324|0.855460712916567247|0.626037297514934153|1.168960754013644124|-0.515348187309536333|-0.743490274162584693|0.772847066830405668|0.461615825222797085|1.293917054121965114|-0.052115357706774175|-0.075186568117717522|0.974278892698668139|0.924804387727581074|1.026400148349808361|-1.437116187054436032|-2.073320396244690776|0.487454613433686398|0.115825065684117943|2.051473044753612875|0.664531554498333343|0.958716378188979437|1.394123325540614382|2.709589999497427935|0.717296656385990179|1.704159325353620195|2.458582207572349381|2.344517591152652551|0.426526976710958518|0.309531704978680282|0.446559855770647708|1.167384588906189052|1.59089628308756902|0.856615728443850422|1.662821813588156487|2.398944784345625712|2.296556682936329715|0.435434495229362574|-1.110484424536066994|-1.602090372262618171|0.573933230690163348|0.189053235021237459|1.742362955351940414|1.941105024080071118|2.800422592084970502|2.639402358145120701|0.378873648011273615|-0.987353168306149312|-1.424449519521287651|0.610378157140647999|0.227403398565349032|1.638328613665597405|1.688016298544647904|2.43529274285010747|2.325669952797229035|0.429983626351296028|-1.959539774417712969|-2.827018314977112543|0.375397472673382865|0.052902236579469775|2.663843187005302056|1.371235764309696002|1.978275037059185864|1.984997951512210121|7.821322410516583341|0.503778857423092308|-2.685362576659206602|-3.8741592723350462|0.261144525248781695|0.017809132971385272|3.829297202563756421|1.607633053259360698|2.31932423350646247|2.234050993827277765|0.447617356435917358|0.79305625442399087|0.645833851921240088|2.071074841235008956|0.948724294208907544|5.894586415523937109|2.463726424781844918|5.438990540646570052|-0.941385487813|0.624569451703|-0.14744024524|0.928931644417|-2.182449271754|0.335805002941|-0.216367808593|0.897462534037|-1.890760250933|0.388531851976|-0.952944342856|0.620970208625|-0.152250652689|0.92670005935|-0.80601805068|0.668306067607|-0.327135559361|0.849108944718|-1.420641529309|0.49148652067|1.648721270700128103|0.210714631295|1.11110755555|2.290162247995|3.142696294585|-2.091919063191|0.351354521815|1.945911577626|2.645753200886|-0.69314718056|0.707106781187|-0.1011|0.101101
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# @Length(128) fixed-point exp/log/pow. The 128-bit shape keeps the same
# integer-only engine with 128 guard bits: deterministic across hosts, and for
# these 18-decimal references it stays within one raw unit of the 120-digit
# decimal value (the exact bound is documented in the runtime comments).
add_test(NAME coord_e2e_numeric_fix128_transcendentals
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix128_transcendentals.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix128_transcendentals
    -DEXPECTED=0.693147180559945309|1.414213562373095049|2.828427124746190098|0.707106781186547524|2.197224577336219383|0.333333333333333333|-0.693147180559945309|0.707106781186547524|0.353553390593273762|1.414213562373095049|0.405465108108164382|1.224744871391589049|1.837117307087383574|0.816496580927726033|2.190963865227990116|2.990623615205808319|0.334378420245030446|1.927926181432822158|2.622067400359267652|0.381378449639770152|2.135408247970467417|2.908693827782981816|0.343796927145888036|1.092751467611439693|1.726982617212797061|5.150672050564691614|0.579044623861886275|-0.919570990674405093|0.631419073316864054|0.251740499479634616|1.583734230179283089|1.965706892592065071|2.672069982257439437|0.374241695254991802|0.273679606905229316|1.146644445325262569|1.507600645173036246|0.872109923941013194|2.082477556276087553|2.832723958250965413|0.353017101114730261|1.89747094268661255|0.387230377897528916|1.557521554506693286|2.178770609767957895|0.458974430587945829|2.115149128974503852|2.879378765589218023|0.347297136434694193|1.118337244040638504|1.749217634585178965|5.352190230774571396|0.571684151947820153|1.961031400293192928|2.665830656766486398|0.375117600760487864|1.436424308788624049|2.050763482687050157|8.624754193292775923|0.487623272231145744|0.398702180947400161|1.220610435375654933|1.818575080097574899|0.819262207677456166|0.497820130979691354|1.28262667548080473|0.779650087680533036
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_numeric_fix64_exp_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix64_exp_overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix64_exp_overflow
    -DEXPECT_STDERR=fix overflow
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_numeric_fix64_pow_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix64_pow_overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix64_pow_overflow
    -DEXPECT_STDERR=fix overflow
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_numeric_fix64_log_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix64_log_overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix64_log_overflow
    -DEXPECT_STDERR=fix overflow
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

# log base 1 is a checked domain error in the fixed-point logarithm.
add_test(NAME coord_e2e_numeric_fix_log_base_one
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix_log_base_one.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix_log_base_one
    -DEXPECT_STDERR=fix domain error
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_numeric_integer_float_methods
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_integer_float_methods.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_integer_float_methods
    -DEXPECTED=7|7|7|7|8|9|3|0.693147|2.5|2.5|2.5|2.5|8|9|3|0.693147
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_numeric_fix128_methods
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix128_methods.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix128_methods
    -DEXPECTED=1267650600228229401496703205376|8|0|0.693147|1.414214|0.125|10000
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_numeric_fix_min_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix_min_overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix_min_overflow
    -DEXPECT_STDERR=fix overflow
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_numeric_integer_min_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_integer_min_overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_integer_min_overflow
    -DEXPECT_STDERR=integer overflow
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_numeric_fix_log_zero
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix_log_zero.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix_log_zero
    -DEXPECT_STDERR=fix domain error
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_numeric_fix_log_negative
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix_log_negative.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix_log_negative
    -DEXPECT_STDERR=fix domain error
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_numeric_integer_log_negative
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_integer_log_negative.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_integer_log_negative
    -DEXPECT_STDERR=integer domain error
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_numeric_fix_power_domain
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_fix_power_domain.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_fix_power_domain
    -DEXPECT_STDERR=fix domain error
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_numeric_method_argument_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_method_argument_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_method_argument_error
    -DEXPECT_SUBSTRING=E2005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_numeric_method_arity_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_method_arity_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_method_arity_error
    -DEXPECT_SUBSTRING=E2005
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_numeric_method_receiver_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/numeric_method_receiver_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_numeric_method_receiver_error
    -DEXPECT_SUBSTRING=E2004
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_transaction_commit
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/transaction_commit.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_transaction_commit
    -DEXPECTED="begin direct|direct work|commit direct|begin direct|protocol work|commit direct|begin method|method work|commit method|done"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_transaction_rollback
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/transaction_rollback.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_transaction_rollback
    -DEXPECTED="begin order|order work|order checked|commit order|order committed|begin refund|refund work|rollback refund|refund handled|begin order|order work|rollback order"
    -DEXPECTED_EXIT=1
    -DEXPECT_STDERR=payment declined
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_transaction_early_return
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/transaction_early_return.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_transaction_early_return
    -DEXPECTED="begin early|early work|rollback early|7|begin normal|normal work|commit normal|3"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_transaction_not_protocol_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/transaction_not_protocol_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_transaction_not_protocol_error
    -DEXPECT_SUBSTRING=E2120
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

add_test(NAME coord_e2e_transaction_nested_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/transaction_nested_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_transaction_nested_error
    -DEXPECT_SUBSTRING=E2121
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fail.cmake)

# --- Standard library: random ------------------------------------------------
# random.coo is part of the bootstrap, so these sources use Random, SplitMix64,
# Xoshiro256, UniformInt and UniformFloat without an import. SplitMix64 is pinned
# to the published seed-0 vector, Xoshiro256 to the reference splitmix-seeded
# stream, and both replay identically from the same seed.
add_test(NAME coord_e2e_random_splitmix64
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/random_splitmix64.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_random_splitmix64
    -DEXPECTED="16294208416658607535|7960286522194355700|487617019471545679|17909611376780542444|1961750202426094747|16294208416658607535|7960286522194355700|487617019471545679|17909611376780542444|1961750202426094747|10451216379200822465|0|0|6|203|8346079845500723674|2|1|5|2|true|true|true|true|true"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_random_xoshiro256
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/random_xoshiro256.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_random_xoshiro256
    -DEXPECTED="12966619160104079557|9600361134598540522|10590380919521690900|7218738570589545383|12860671823995680371|true|true|true|true|true|62|0|true|true|2|-3|-1"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_random_bound_error
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/random_bound_error.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_random_bound_error
    -DEXPECT_STDERR=assertion failed
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

# A user declaration of a standard random name wins: the driver skips the whole
# optional module instead of redeclaring or shadowing it.
add_test(NAME coord_e2e_random_user_name
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/random_user_name.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_random_user_name
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# --- Standard library: time --------------------------------------------------
# time.coo is part of the bootstrap, so these sources use Duration without an
# import. The positive case covers construction, unit conversion, arithmetic,
# comparison and the signed 64-bit boundaries; the negative cases pin checked
# overflow and division by zero, and a user declaration skips the whole module.
add_test(NAME coord_e2e_time_duration
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/time_duration.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_time_duration
    -DEXPECTED="0|true|false|1000000000|1000|1|7000000|7000|60|30|30000|-1500000000|-1500|-1|true|false|1500000000|1500|2500|1500|0|0|0|0|-1|1|0|-1|0|0|9223372036854775807|9223372036854|9223372036|9223372036854775807|-9223372036854775808|-9223372036854|-9223372036|true|-9223372036854775808|9223372036000000000|9223372036854000000|9223372036854775000"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_time_duration_seconds_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/time_duration_seconds_overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_time_duration_seconds_overflow
    -DEXPECT_STDERR=integer overflow
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_time_duration_plus_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/time_duration_plus_overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_time_duration_plus_overflow
    -DEXPECT_STDERR=integer overflow
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_time_duration_multiplied_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/time_duration_multiplied_overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_time_duration_multiplied_overflow
    -DEXPECT_STDERR=integer overflow
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_time_duration_absolute_overflow
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/time_duration_absolute_overflow.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_time_duration_absolute_overflow
    -DEXPECT_STDERR=integer overflow
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_time_duration_divide_zero
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/time_duration_divide_zero.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_time_duration_divide_zero
    -DEXPECT_STDERR=integer division by zero
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

# A user declaration of a standard time name wins: the driver skips the whole
# optional module instead of redeclaring or shadowing it.
add_test(NAME coord_e2e_time_duration_user_name
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/time_duration_user_name.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_time_duration_user_name
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# --- Standard library: mathematics -------------------------------------------
# mathematics.coo is part of the bootstrap, so these sources use Vector2/3/4,
# Sqrt and Pow without an import. The vector test covers construction, add/sub/
# scale, dot, length and normalized; the scalar test pins Sqrt(0)/Sqrt(-0.0),
# Pow(0,0), zero and negative bases, fractional exponents and IEEE infinity.
# The negative cases pin the checked zero-vector normalization and the checked
# Sqrt domain, and user declarations of a class or function name skip the whole
# optional module.
add_test(NAME coord_e2e_mathematics_vectors
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/mathematics_vectors.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_mathematics_vectors
    -DEXPECTED="3|4|4|6|2|2|6|8|11|5|0.6|0.8|1|2|2|4|6|7|-2|-2|-3|3|6|6|16|3|0.333333|0.666667|0.666667|1|2|3|4|5|5|5|5|-3|-1|1|3|0.5|1|1.5|2|10|5.47723|0.182574|0.365148|0.547723|0.730297"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_mathematics_scalar
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/mathematics_scalar.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_mathematics_scalar
    -DEXPECTED="0|0|1|2|3|1.41421|0.5|1024|1|1|0|true|0.333333|2|-8|false|true"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_mathematics_normalized_zero
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/mathematics_normalized_zero.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_mathematics_normalized_zero
    -DEXPECT_STDERR=assertion failed
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_mathematics_sqrt_negative
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/mathematics_sqrt_negative.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_mathematics_sqrt_negative
    -DEXPECT_STDERR=assertion failed
    -P ${CMAKE_CURRENT_SOURCE_DIR}/runtime_fail.cmake)

add_test(NAME coord_e2e_mathematics_user_name
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/mathematics_user_name.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_mathematics_user_name
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_mathematics_user_function
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/mathematics_user_function.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_mathematics_user_function
    -DEXPECTED="10|6"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_string_builder
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/string_builder.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_string_builder
    -DEXPECTED=ab|cd||1
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_string_builder_user_name
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/string_builder_user_name.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_string_builder_user_name
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# --- Standard library: collection --------------------------------------------
# collection.coo is part of the bootstrap, so these sources use any/all/count/
# filter/map without an import. The integer and string cases cover non-empty
# arrays, order preservation and a `map` that changes the element type; the
# empty case pins the identity semantics; the capture case covers
# by-value/by-reference lambda captures and a stored function value. A user
# declaration of a standard collection name skips the whole optional module.
add_test(NAME coord_e2e_collection_integer
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/collection_integer.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_collection_integer
    -DEXPECTED="true|false|true|false|2|0|2|4|0|10|20|30|40|50|false|false|false|true|true"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_collection_string
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/collection_string.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_collection_string
    -DEXPECTED="true|false|true|false|1|0|alpha|gamma|alpha!|beta!|gamma!|false|true|false"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_collection_empty
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/collection_empty.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_collection_empty
    -DEXPECTED="false|true|0|0|0|false|true|0|0|0"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_collection_capture
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/collection_capture.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_collection_capture
    -DEXPECTED="2|true|4|5|5|2|true"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_collection_user_name
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/collection_user_name.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_collection_user_name
    -DEXPECTED=true
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

# --- Standard library: file --------------------------------------------------
# file.coo is part of the bootstrap, so these sources use the `File` wrapper
# without an import. The round-trip case covers write/read/exists/remove,
# including an empty write; the missing-file case pins the documented failure
# behavior (readAll consumes the builtin Result with `expect`, so it prints a
# diagnostic and aborts instead of returning an empty string); a user top-level
# `File` skips the whole optional module.
add_test(NAME coord_e2e_file_roundtrip
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/file_roundtrip.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_file_roundtrip
    -DEXPECTED="false|true|true|hello world|true|true|true|true|true|false"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_file_read_missing
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/file_read_missing.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_file_read_missing
    -DEXPECTED=before|false
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_file_user_name
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/file_user_name.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_file_user_name
    -DEXPECTED=user:local
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_io_string
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/io_string.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_io_string
    -DEXPECTED="false|a|b|true|true|xy"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)

add_test(NAME coord_e2e_io_user_name
  COMMAND ${CMAKE_COMMAND}
    -DCOORC=$<TARGET_FILE:coorc>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../examples/io_user_name.coo
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/e2e_io_user_name
    -DEXPECTED=7
    -P ${CMAKE_CURRENT_SOURCE_DIR}/e2e.cmake)
