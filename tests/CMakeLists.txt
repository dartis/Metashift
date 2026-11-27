function(metashift_add_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE metashift::metashift)
  target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic)
  # Match the library's hidden visibility. Otherwise Apple's ld warns that the inline
  # counters in check.hpp are "global weak symbols" accessed directly.
  set_target_properties(${name} PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

metashift_add_test(test_value)
metashift_add_test(test_convert)
metashift_add_test(test_json)
metashift_add_test(test_msgpack)
metashift_add_test(test_toml)
metashift_add_test(test_yaml)
metashift_add_test(test_roundtrip)
metashift_add_test(test_robustness)
metashift_add_test(test_io)
metashift_add_test(test_readme)

# Types the library must refuse at compile time, each with a clear static_assert.
foreach(case IN ITEMS private_member duplicate_key non_owning_string)
  add_executable(reject_${case} EXCLUDE_FROM_ALL compile_fail/${case}.cpp)
  target_link_libraries(reject_${case} PRIVATE metashift::metashift)
  add_test(NAME reject_${case}
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target reject_${case} --config $<CONFIG>)
  set_tests_properties(reject_${case} PROPERTIES
    PASS_REGULAR_EXPRESSION "metashift: "
    RUN_SERIAL ON)
endforeach()
