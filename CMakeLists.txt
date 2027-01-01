cmake_minimum_required(VERSION 3.16)
project(athrill_arm_common C)

# The Athrill core (for std_types.h), next to this checkout as for the targets.
set(ATHRILL_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../athrill" CACHE PATH "Athrill core source tree")

# Header-only: targets add include/ and the core's src/inc to their include path.
add_library(athrill_arm_common INTERFACE)
target_include_directories(athrill_arm_common INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${ATHRILL_SOURCE_DIR}/src/inc")

# Source-based code coverage of the tests (clang), see tools/coverage.sh.
option(ATHRILL_ARM_COMMON_COVERAGE "Build the tests with code coverage" OFF)

include(CTest)
if(BUILD_TESTING)
  add_executable(test_helpers test/test_helpers.c)
  target_link_libraries(test_helpers PRIVATE athrill_arm_common)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_helpers PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME helpers COMMAND test_helpers)

  # Pseudo-code through a test profile (test/profile/arm_target_profile.h).
  add_executable(test_pseudo test/test_pseudo.c)
  target_link_libraries(test_pseudo PRIVATE athrill_arm_common)
  target_include_directories(test_pseudo PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_pseudo PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME pseudo COMMAND test_pseudo)

  # Load and store pseudo-code.
  add_executable(test_pseudo_ls test/test_pseudo_ls.c)
  target_link_libraries(test_pseudo_ls PRIVATE athrill_arm_common)
  target_include_directories(test_pseudo_ls PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_pseudo_ls PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME pseudo-ls COMMAND test_pseudo_ls)

  # Extend, bitfield, bit-operation, multiply and divide pseudo-code.
  add_executable(test_pseudo_misc test/test_pseudo_misc.c)
  target_link_libraries(test_pseudo_misc PRIVATE athrill_arm_common)
  target_include_directories(test_pseudo_misc PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_pseudo_misc PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME pseudo-misc COMMAND test_pseudo_misc)

  # IT, MRS and MSR pseudo-code.
  add_executable(test_pseudo_system test/test_pseudo_system.c)
  target_link_libraries(test_pseudo_system PRIVATE athrill_arm_common)
  target_include_directories(test_pseudo_system PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_pseudo_system PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME pseudo-system COMMAND test_pseudo_system)

  # DSP pseudo-code.
  add_executable(test_pseudo_dsp test/test_pseudo_dsp.c)
  target_link_libraries(test_pseudo_dsp PRIVATE athrill_arm_common)
  target_include_directories(test_pseudo_dsp PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_pseudo_dsp PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME pseudo-dsp COMMAND test_pseudo_dsp)

  # Floating-point moves, loads and stores.
  add_executable(test_pseudo_fp_move test/test_pseudo_fp_move.c)
  target_link_libraries(test_pseudo_fp_move PRIVATE athrill_arm_common)
  target_include_directories(test_pseudo_fp_move PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_pseudo_fp_move PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME pseudo-fp-move COMMAND test_pseudo_fp_move)

  # The floating-point functions (arm_fp.h), against test/model_fp.py.
  add_executable(test_fp test/test_fp.c)
  target_link_libraries(test_fp PRIVATE athrill_arm_common)
  target_include_directories(test_fp PRIVATE test/profile test)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_fp PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME fp COMMAND test_fp)

  # The floating-point instructions around arm_fp.h.
  add_executable(test_pseudo_fp_instr test/test_pseudo_fp_instr.c)
  target_link_libraries(test_pseudo_fp_instr PRIVATE athrill_arm_common m)
  target_include_directories(test_pseudo_fp_instr PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_pseudo_fp_instr PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME pseudo-fp-instr COMMAND test_pseudo_fp_instr)

  # The host fast path of the floating-point arithmetic against the pseudo-code.
  add_executable(test_fp_host test/test_fp_host.c)
  target_link_libraries(test_fp_host PRIVATE athrill_arm_common m)
  target_include_directories(test_fp_host PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_fp_host PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME fp-host COMMAND test_fp_host)

  # The M profile's exception model, its system instructions and its SCS.
  add_executable(test_m_exception test/test_m_exception.c)
  target_link_libraries(test_m_exception PRIVATE athrill_arm_common)
  target_include_directories(test_m_exception PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_m_exception PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME m-exception COMMAND test_m_exception)

  # The A64 pseudo-code (Armv8-A, AArch64).
  add_executable(test_m_mpu test/test_m_mpu.c)
  target_link_libraries(test_m_mpu PRIVATE athrill_arm_common)
  target_include_directories(test_m_mpu PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_m_mpu PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME m-mpu COMMAND test_m_mpu)

  # The A64 pseudo-code (Armv8-A, AArch64).
  add_executable(test_a64 test/test_a64.c)
  target_link_libraries(test_a64 PRIVATE athrill_arm_common)
  target_include_directories(test_a64 PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_a64 PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME a64 COMMAND test_a64)

  # The exceptions and the system instructions of A64.
  add_executable(test_a64_system test/test_a64_system.c)
  target_link_libraries(test_a64_system PRIVATE athrill_arm_common)
  target_include_directories(test_a64_system PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_a64_system PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME a64-system COMMAND test_a64_system)

  # The address translation of A64.
  add_executable(test_a64_mmu test/test_a64_mmu.c)
  target_link_libraries(test_a64_mmu PRIVATE athrill_arm_common)
  target_include_directories(test_a64_mmu PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_a64_mmu PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME a64-mmu COMMAND test_a64_mmu)

  # The scalar floating-point instructions of A64.
  add_executable(test_a64_fp test/test_a64_fp.c)
  target_link_libraries(test_a64_fp PRIVATE athrill_arm_common m)
  target_include_directories(test_a64_fp PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_a64_fp PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME a64-fp COMMAND test_a64_fp)

  # The SIMD instructions of A64, and the loads and stores of their registers.
  add_executable(test_a64_simd test/test_a64_simd.c)
  target_link_libraries(test_a64_simd PRIVATE athrill_arm_common m)
  target_include_directories(test_a64_simd PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_a64_simd PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME a64-simd COMMAND test_a64_simd)

  add_executable(test_a64_interrupt test/test_a64_interrupt.c)
  target_link_libraries(test_a64_interrupt PRIVATE athrill_arm_common)
  target_include_directories(test_a64_interrupt PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_a64_interrupt PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME a64-interrupt COMMAND test_a64_interrupt)

  add_executable(test_a64_timer test/test_a64_timer.c)
  target_link_libraries(test_a64_timer PRIVATE athrill_arm_common)
  target_include_directories(test_a64_timer PRIVATE test/profile)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_a64_timer PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME a64-timer COMMAND test_a64_timer)

  add_executable(test_gicv2 test/test_gicv2.c)
  target_link_libraries(test_gicv2 PRIVATE athrill_arm_common)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(test_gicv2 PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME gicv2 COMMAND test_gicv2)

  if(ATHRILL_ARM_COMMON_COVERAGE)
    foreach(t test_helpers test_pseudo test_pseudo_ls test_pseudo_misc test_pseudo_system test_pseudo_dsp test_pseudo_fp_move test_fp test_pseudo_fp_instr test_m_exception test_m_mpu test_a64 test_a64_system test_a64_mmu test_a64_interrupt test_a64_timer test_a64_fp test_a64_simd test_gicv2)
      target_compile_options(${t} PRIVATE -fprofile-instr-generate -fcoverage-mapping -O0)
      target_link_options(${t} PRIVATE -fprofile-instr-generate)
    endforeach()
  endif()
endif()
