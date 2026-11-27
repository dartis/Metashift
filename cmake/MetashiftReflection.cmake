# Finds the flag that turns on C++26 reflection (P2996) for the active compiler and
# provides metashift_enable_reflection(<target>) to apply it as a usage requirement.

include_guard(GLOBAL)
include(CheckCXXSourceCompiles)

function(_metashift_detect_reflection)
  if(DEFINED CACHE{METASHIFT_REFLECTION_FLAG})
    return()
  endif()

  set(source [[
    #include <meta>
    struct point { int x; int y; };
    static_assert(std::meta::nonstatic_data_members_of(
                      ^^point, std::meta::access_context::unchecked()).size() == 2);
    int main() {}
  ]])
  # GCC 16+, the Clang P2996 branch, then compilers that need no flag.
  set(candidates "-freflection" "-freflection-latest" "")
  set(CMAKE_REQUIRED_QUIET ON)
  set(CMAKE_CXX_STANDARD 26)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)  # compile only; no link step needed
  foreach(flag IN LISTS candidates)
    string(MAKE_C_IDENTIFIER "METASHIFT_HAS_REFLECTION${flag}" result)
    set(CMAKE_REQUIRED_FLAGS "${flag}")
    check_cxx_source_compiles("${source}" ${result})
    if(${result})
      set(METASHIFT_REFLECTION_FLAG "${flag}" CACHE STRING "Compiler flag that enables C++26 reflection")
      mark_as_advanced(METASHIFT_REFLECTION_FLAG)
      return()
    endif()
  endforeach()

  message(FATAL_ERROR
    "metashift needs a compiler with C++26 reflection (P2996), for example GCC 16 or newer.\n"
    "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION} did not compile a reflection test. "
    "If your compiler needs a special flag, pass -DMETASHIFT_REFLECTION_FLAG=<flag>.")
endfunction()

# Adds the reflection flag to <target> and to everything that links to it.
function(metashift_enable_reflection target)
  _metashift_detect_reflection()
  if(METASHIFT_REFLECTION_FLAG)
    target_compile_options(${target} PUBLIC "${METASHIFT_REFLECTION_FLAG}")
  endif()
endfunction()
