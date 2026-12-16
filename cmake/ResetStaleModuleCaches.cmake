# Clang module precompiled files (*.pcm) embed the MSVC target version
# (x86_64-pc-windows-msvc19.52.37029) and the compiler's module format. A
# Visual Studio update changes the MSVC headers without touching any project
# source, so ninja keeps the old .pcm files and the build fails with
# "precompiled file was compiled for target ... but the current translation
# unit is being compiled for target ...". The IDE's "Delete Cache and
# Reconfigure" does not remove build outputs either, so the stale files
# survive it too.
#
# Remember the toolchain in a stamp file at the build root and wipe every
# *.pcm when it changes (clang version or the MSVC target version reported by
# the compiler). The stamp lives outside CMakeCache/CMakeFiles, so deleting
# the CMake cache and reconfiguring still sees the change; on a fresh build
# directory there are no .pcm files to remove.

if (NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  return()
endif ()

set(_unblock_toolchain_probe "${CMAKE_BINARY_DIR}/CMakeFiles/unblock_toolchain_probe.cpp")
file(WRITE "${_unblock_toolchain_probe}" "#include <vcruntime.h>\n")

# Including vcruntime.h makes clang resolve the installed MSVC toolchain the
# same way the real compile does; _MSC_FULL_VER gives the exact target version
# that ends up in the .pcm and in the mismatch diagnostic.
execute_process(
  COMMAND "${CMAKE_CXX_COMPILER}" -E -dM -x c++ "${_unblock_toolchain_probe}"
  RESULT_VARIABLE _unblock_toolchain_result
  OUTPUT_VARIABLE _unblock_toolchain_macros
  ERROR_QUIET
  OUTPUT_STRIP_TRAILING_WHITESPACE
)

set(_unblock_msvc_full_ver "unknown")
if (_unblock_toolchain_result EQUAL 0 AND _unblock_toolchain_macros MATCHES "#define _MSC_FULL_VER ([0-9]+)")
  set(_unblock_msvc_full_ver "${CMAKE_MATCH_1}")
endif ()

set(_unblock_toolchain_id "clang=${CMAKE_CXX_COMPILER_VERSION};msvc=${_unblock_msvc_full_ver}")
set(_unblock_toolchain_stamp "${CMAKE_BINARY_DIR}/unblock_toolchain.stamp")

if (EXISTS "${_unblock_toolchain_stamp}")
  file(READ "${_unblock_toolchain_stamp}" _unblock_toolchain_prev)
  string(STRIP "${_unblock_toolchain_prev}" _unblock_toolchain_prev)
  if (NOT _unblock_toolchain_prev STREQUAL _unblock_toolchain_id)
    message(STATUS "Toolchain changed (${_unblock_toolchain_prev} -> ${_unblock_toolchain_id}); removing stale C++ module caches (*.pcm)")
    file(GLOB_RECURSE _unblock_stale_pcms "${CMAKE_BINARY_DIR}/*.pcm")
    if (_unblock_stale_pcms)
      file(REMOVE ${_unblock_stale_pcms})
    endif ()
  endif ()
endif ()

file(WRITE "${_unblock_toolchain_stamp}" "${_unblock_toolchain_id}\n")
