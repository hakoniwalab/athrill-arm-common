#!/bin/sh
# Code coverage of athrill-arm-common's headers by its tests (clang
# source-based coverage): line, branch and function coverage per header.
#   tools/coverage.sh [build dir]
set -e
cd "$(dirname "$0")/.."
build="${1:-build-coverage}"
if command -v xcrun >/dev/null 2>&1; then
  profdata="xcrun llvm-profdata"
  cov="xcrun llvm-cov"
else
  profdata="llvm-profdata"
  cov="llvm-cov"
fi
cmake -S . -B "$build" -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Debug -DATHRILL_ARM_COMMON_COVERAGE=ON >/dev/null
cmake --build "$build" >/dev/null
rm -f "$build"/*.profraw
for t in test_helpers test_pseudo test_pseudo_ls test_pseudo_misc test_pseudo_system test_pseudo_dsp test_pseudo_fp_move test_fp test_pseudo_fp_instr test_m_exception test_a64 test_a64_system test_a64_mmu test_a64_interrupt test_a64_timer test_a64_fp test_a64_simd test_gicv2; do
  LLVM_PROFILE_FILE="$build/$t.profraw" "$build/$t" >/dev/null
done
$profdata merge -o "$build/tests.profdata" "$build"/*.profraw
$cov report -instr-profile="$build/tests.profdata" "$build/test_pseudo" -object "$build/test_helpers" -object "$build/test_pseudo_ls" -object "$build/test_pseudo_misc" -object "$build/test_pseudo_system" -object "$build/test_pseudo_dsp" -object "$build/test_pseudo_fp_move" -object "$build/test_fp" -object "$build/test_pseudo_fp_instr" -object "$build/test_m_exception" -object "$build/test_a64" -object "$build/test_a64_system" -object "$build/test_a64_mmu" -object "$build/test_a64_interrupt" -object "$build/test_a64_timer" -object "$build/test_a64_fp" -object "$build/test_a64_simd" -object "$build/test_gicv2" \
  include/arm_common/*.h
