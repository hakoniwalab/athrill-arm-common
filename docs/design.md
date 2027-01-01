# Design

athrill-arm-common holds what Athrill's Arm targets share: the meaning of
each instruction as Arm's pseudo-code gives it, the pseudo-code's helper
functions, and the decoder generator. A target is then a combination: its
decoders, the glue from each encoding to the pseudo-code, a profile (A or M)
and its SoC's devices.

## Where it comes from

The structure is the one of
[athrill-target-ARMv7-A](https://github.com/toppers/athrill-target-ARMv7-A),
which splits an instruction into three layers:

1. the decoder, one entry per encoding (ADD immediate A1, ...);
2. the encoding glue, which turns the encoding's fields into the
   pseudo-code's inputs (ARMExpandImm, DecodeImmShift, register reads);
3. the pseudo-code function, the instruction's meaning, with its inputs and
   outputs in structures that the trace output also prints; and the helper
   library under it (AddWithCarry, Shift, ConditionPassed, MemA/MemU, ...).

Layer 3 does not depend on the encoding: ADD immediate means the same in A32
(A1) and in T32 (T3, T4). It is the common part. Code taken from
athrill-target-ARMv7-A is used under this repository's MIT licence with the
permission of its author.

## What is common

| Part | Common | Per target |
|---|---|---|
| Decoder generator (AARCHMRS) | the generator and its Armv7 rules | the generated decoders, the profile's rules (for example Cortex-M7) |
| Encoding glue | ExpandImm, DecodeImmShift and other decode helpers | the glue functions, one per encoding |
| Instruction meaning | pseudo-code functions with input/output structures | |
| Helpers | shifts, AddWithCarry, saturation, bit counts, condition test, flag update | |
| Floating point (VFP) | the VFP pseudo-code | which instructions the FPU has (FPv5 adds VSEL, VRINT, ...) |
| Profile | the profile interface (below) | its implementation: registers, PC, exceptions, memory |
| Devices | | interrupt controller (GIC, NVIC), SoC peripherals |

## Profile interface

The pseudo-code reaches the processor only through these operations, which
each target defines (static inline, so the compiler folds them into the
pseudo-code). Everything that differs between the A and M profiles, or
between the ARM and Thumb states, is behind them.

| Operation | A profile (ARMv7-A) | M profile (Cortex-M) |
|---|---|---|
| Read and write R0-R14 | banked by mode | SP is MSP or PSP |
| APSR flags (N Z C V Q, GE) | in CPSR | in xPSR; same bit positions |
| Address of this instruction, its length | length 4 (ARM) or 2/4 (Thumb) | length 2 or 4 |
| Value read from PC | this + 8 (ARM), this + 4 (Thumb) | this + 4 |
| BranchWritePC | aligns by the state | clears bit 0 |
| BXWritePC, LoadWritePC | selects ARM or Thumb by bit 0 | bit 0 = 0 is a UsageFault (INVSTATE); EXC_RETURN in handler mode returns from the exception |
| BLXWritePC | BXWritePC | BXWritePC without the exception return |
| ALUWritePC | BXWritePC in ARM, BranchWritePC in Thumb | BranchWritePC |
| CurrentInstrSet() | ARM or Thumb | Thumb |
| Condition of this instruction | the cond field (ARM), the IT state (Thumb) | the IT state, or the cond field of B |
| MemA, MemU (with privilege) | MMU or MPU, alignment rules | MPU, alignment rules |
| Undefined, UNPREDICTABLE, faults | Undefined exception | UsageFault (UNDEFINSTR, NOCP, INVSTATE) |
| Status registers by instruction (MRS, MSR, CPS) | CPSR, SPSR, modes | SYSm registers, PRIMASK, BASEPRI, CONTROL |
| Exception entry and return | modes, vectors | stacking, NVIC, EXC_RETURN |

In C (`include/arm_common/arm_profile.h` lists the signatures): `ArmR`,
`ArmRWrite`, `ArmPC`, `ArmCurrentInstrSet`, `ArmAPSR`, `ArmAPSRWrite`,
`ArmBranchWritePC`, `ArmBXWritePC`, `ArmBLXWritePC`, `ArmLoadWritePC`,
`ArmALUWritePC`, `ArmIntegerZeroDivideTrappingEnabled`,
`ArmGenerateIntegerZeroDivide`, `ArmITStateWrite`, `ArmIPSR`, `ArmHaveDSPExt`,
`ArmS`, `ArmSWrite`, `ArmD`, `ArmDWrite`, `ArmFPSCR`, `ArmFPSCRWrite`, `ArmMemU_R/W` and
`ArmMemA_R/W`, defined by the target's `arm_target_profile.h`. A write to PC
sets the address of the next instruction; without one the target goes on to
the following instruction. An operation returns an error for a fault, and the
pseudo-code stops and returns it; the pseudo-code itself returns
`STD_E_INVALID` for an UNPREDICTABLE case it detects. The condition is not an
operation: the encoding glue puts it in the input structure (the cond field,
or the IT state in Thumb state), and the pseudo-code tests it with
`ConditionHolds` on the APSR.

The last two rows are not pseudo-code the profiles share: each profile has
its own instructions for them (MRS/MSR differ in encoding and meaning) and
implements them in the target.

## Layout

```
include/arm_common/
  arm_types.h          register, flag and shift types of the pseudo-code
  arm_helpers.h        pure helpers (shifts, AddWithCarry, ExpandImm, ...)
  arm_profile.h        the profile interface: what a target must define
  arm_pseudo_*.h       pseudo-code functions, by group (arithmetic, load, ...)
tools/                 decoder generator (AARCHMRS), cross-check tools
test/                  helper and pseudo-code tests
test/profile/          the test profile (A profile in ARM state, or M profile)
```

A target finds this repository next to its checkout (`../athrill-arm-common`),
as it finds the Athrill core, and includes `arm_profile.h` after defining its
`TargetCore`.

## Rules

- The pseudo-code functions follow Arm's pseudo-code line by line, with the
  pseudo-code in a comment above the C, as athrill-target-ARMv7-A does. One
  statement per line.
- A pseudo-code function takes the core, its input structure and its output
  structure. The trace prints both; with trace off they cost nothing, since
  the functions are inline.
- A behaviour that only one profile has does not go into a common function
  as a branch on the profile; it goes behind the profile interface.
- Instruction tests check results against values worked out from Arm's
  pseudo-code, not against the implementation's own output.

## Helpers

`arm_helpers.h` has the pseudo-code's helpers on 32-bit values: the shifts
(LSL_C ... RRX, Shift_C, DecodeImmShift, DecodeRegShift), the modified
immediates (ARMExpandImm_C, ThumbExpandImm_C), AddWithCarry, SignedSatQ and
UnsignedSatQ, the bit functions (SignExtend, ZeroExtend, BitCount,
LowestSetBit, HighestSetBit, CountLeadingZeroBits, Align), ConditionHolds and
the APSR flag update. They read no processor state: the operands and the APSR
are passed in, so both profiles use them as they are. The width N of the
pseudo-code is always 32 and is not a parameter.

They were rewritten from the pseudo-code rather than copied from
athrill-target-ARMv7-A, whose versions differ from the pseudo-code in some
cases (found while writing the tests below):

| Helper | athrill-target-ARMv7-A | Pseudo-code |
|---|---|---|
| LSL_C carry | x<31> | x<32-shift> |
| LSR_C, ASR_C carry | x<0> | x<shift-1> |
| ROR_C by 32 or more | asserts shift < 32 | any amount (register-shifted forms give up to 255) |
| CountLeadingZeroBits | trailing zeros | leading zeros |
| OpSignExtend | sets one bit | sign-extends |

`test/test_helpers.c` checks them against a second implementation of the
pseudo-code written on bitstrings (`x : Zeros(shift)`, `extended_x<shift-1>`)
for every shift amount from 1 to 255, and against values worked out by hand
(conditions for all NZCV values, expanded immediates, saturation, flags).

## Data processing

The data-processing instructions share `arm_pseudo_dp.h`: an input structure
per operand form (immediate with the expansion's carry, register with a
shift, register-shifted register), one output structure, and the steps every
one of them has (`ArmDataProcessingBegin`: the condition;
`ArmDataProcessingWrite`: R[d] or ALUWritePC, then N, Z, C, V when setflags;
`ArmDataProcessingFlags`: the flags of a compare or test). An instruction is
then its own pseudo-code line: `AddWithCarry(R[n], NOT(imm32), '1')` for SUB,
`R[n] AND shifted` with the shifter's carry for AND. The representatives, one
per kind, are in `arm_pseudo_arith.h` (ADD, SUB, CMP), `arm_pseudo_logic.h`
(AND) and `arm_pseudo_move.h` (MOV immediate and register, and the shifts as
MOV); the other instructions follow the same pattern.

## Loads and stores

`arm_pseudo_ls.h` holds what the single loads and stores share: an input
structure per addressing form (immediate, register, literal), one output
structure, and the address steps of the pseudo-code (`offset_addr`,
`address`, write-back, `Align(PC,4)`). Each instruction follows its own
pseudo-code on top of them (`arm_pseudo_load.h`, `arm_pseudo_store.h`: LDR,
LDRB, LDRH, LDRSB, LDRSH, STR, STRB, STRH, and the unprivileged forms), as
do LDRD/STRD and LDM/LDMDB/STM/STMDB (`arm_pseudo_multiple.h`; PUSH and POP
are STMDB and LDM on SP), the exclusive instructions
(`arm_pseudo_exclusive.h`) and TBB/TBH (`arm_pseudo_branch.h`, with B, BL,
BLX (register), CBZ and CBNZ).

The extend instructions (`arm_pseudo_extend.h`), the bitfield instructions
and REV/REV16/REVSH/RBIT/CLZ (`arm_pseudo_bitfield.h`) and the multiply and
divide instructions (`arm_pseudo_multiply.h`) write a register that may not
be PC (`ArmResultWrite` returns `STD_E_INVALID` for it). Division by zero
asks the profile (`ArmIntegerZeroDivideTrappingEnabled`,
`ArmGenerateIntegerZeroDivide`: the M profile's CCR.DIV_0_TRP). ADR is in
`arm_pseudo_arith.h`, MOVT in `arm_pseudo_move.h`. Their unit tests
(`test/test_pseudo_misc.c`) take the expected values from an independent
model in Python (`test/model_misc.py`).

IT writes the IT state through the profile (`ArmITStateWrite`); the IT state
helpers (`ArmInITBlock`, `ArmLastInITBlock`, `ArmITCondition`, `ArmITAdvance`
in `arm_helpers.h`) let the target take an instruction's condition from it
and advance it after every instruction but IT. `arm_pseudo_system.h` also
has the M profile's MRS and MSR for the program status registers
(SYSm<7:3> == '00000'); the other special registers belong to the exception
model, which is not in the common code yet.

The DSP extension: the parallel additions and subtractions share one
function (`ArmParallel` in `arm_pseudo_parallel.h`: the operation by halfword
or byte, and the prefix S, U, Q, UQ, SH, UH) behind one function per
instruction, with SEL; `arm_pseudo_saturate.h` has SSAT, USAT, SSAT16,
USAT16, QADD, QSUB, QDADD, QDSUB and PKHBT/PKHTB; `arm_pseudo_dsp_multiply.h`
the DSP multiplies (SMUL/SMLA on halfwords, SMULW/SMLAW, the dual SMUAD,
SMLAD, SMUSD, SMLSD, SMLALD, SMLSLD, SMMUL/SMMLA/SMMLS, USAD8/USADA8, UMAAL).
The unit tests (`test/test_pseudo_dsp.c`) take their expected values from
`test/model_dsp.py`. The profile
adds MemU_unpriv[] and the exclusive monitors for them. LDM loads every
word before it writes a register, so a fault in the middle of the list
leaves the registers as they were.

## Coverage

`tools/coverage.sh` measures the headers' code coverage by the unit tests
(clang source-based coverage: regions, functions, lines, branches). The
pseudo-code headers are kept at 100%; every function has a test with a
failing condition, and with and without setflags.

## Decoder tools

`tools/` generates a target's T32 decoders from Arm's machine-readable
architecture data (AARCHMRS) and cross-checks them against GNU objdump and
llvm-objdump:

| File | What it does |
|---|---|
| `aarchmrs.py` | reads the data: encodings, fields, decode conditions (in Python or as C), the licence notice of derived files |
| `rules_<profile>.py` | the profile's rules: what it does not have, what it executes as another instruction, extra fixed bits |
| `generate_t32_decoder16.py` | a two-level table for every 16-bit encoding |
| `generate_t32_decoder32.py` | C code from the 32-bit tree, one function per group |
| `crosscheck_t32_decoder16.py`, `crosscheck_t32_decoder32.py` | the comparison with the disassemblers, every difference put in an explained class |

A target runs them with its rules and its output directory, for example
`generate_t32_decoder32.py armv7m Instructions.json <package> src/cpu/decoder`,
and keeps the generated files. `rules_armv7m.py` is Cortex-M7's (Armv7E-M,
FPv5-D16); athrill-target-stm32's `docs/decoder.md` explains each rule and
has the cross-check results. A32 (ARMv7-A) is in the same data and would take
an A32 generator and an A-profile rules module.

## First steps

1. Helpers and types from athrill-target-ARMv7-A, made independent of the
   A profile (no CPSR modes, no instruction-set state inside them), with
   tests.
2. Three instructions through the STM32 target: ADD (immediate), LDR
   (immediate) and B, each in its 16- and 32-bit encodings. Done:
   `arm_pseudo_arith.h`, `arm_pseudo_load.h` and `arm_pseudo_branch.h`, tested
   here through a test profile that behaves as the A profile (ARM state) or
   the M profile (`test/profile`, `test/test_pseudo.c`), and in
   athrill-target-stm32 by a bare-metal program run on Athrill.
3. The decoder generator moves here from athrill-target-stm32. Done: the
   regenerated decoders are identical to the ones before the move (but for
   the "Generated by" line) and the cross-checks give the same results.
4. athrill-target-ARMv7-A on the common part, when its maintainers decide to
   take it in.

## Floating point

The floating-point registers are behind the profile (`ArmS`, `ArmD`: with 16
double registers D[n] is S[2n+1]:S[2n]; with 32 the upper ones stand
alone), and so is FPSCR, whose write keeps the bits the profile implements.
An instruction names its floating-point registers by number; whether they
are S or D registers is its `dp_operation` (or `single_regs`).
`arm_pseudo_fp_move.h` has the moves (VMOV in all its forms, VABS, VNEG,
VSEL, VMRS, VMSR), `arm_pseudo_fp_ls.h` the loads and stores (VLDR, VSTR,
VLDM, VSTM).

`arm_fp.h` has the floating-point functions of the pseudo-code: FPUnpack,
FPRound, the NaN handling (FPProcessNaN, FPProcessNaNs, FPProcessNaNs3),
FPAdd, FPSub, FPMul, FPDiv, FPSqrt, FPMulAdd, FPCompare, FPConvert,
FPToFixed, FixedToFP, FPRoundInt, FPMax/FPMin and FPMaxNum/FPMinNum, for
16-, 32- and 64-bit values. They do not use the host's floating point: a
real value is an integer significand of up to 128 bits times a power of
two, and where an exact result needs more bits (an addition of far apart
values, a quotient, a square root) the bits that do not fit are folded into
the lowest bit, well below the rounding position, so that FPRound rounds
the exact value once, as the pseudo-code does. The result, the rounding
modes, flush-to-zero, default NaN, the alternative half-precision format
and the cumulative exception bits are then the same on every host. The
instructions are in `arm_pseudo_fp_arith.h` (VADD ... VFNMS, VSQRT, VCMP,
VCMPE) and `arm_pseudo_fp_convert.h` (VCVT in its forms, VCVTB/VCVTT,
VCVTR, VCVTA/N/P/M, VRINT*, VMAXNM, VMINNM).

`test/model_fp.py` is an independent model of the same pseudo-code in exact
rational arithmetic (Python's fractions); `test/test_fp.c` checks every
function against its cases (results and FPSCR), with directed cases for
exact ties, a denormal rounding up to the smallest normal, FMA's quiet NaN
with infinity times zero, and square roots whose remainder decides the
rounding. The branches arm_fp.h's tests do not reach are combinations the
pseudo-code's chains of conditions rule out (an infinity of the other sign
after its own case has returned).

## The M profile's exception model

`arm_m_exception.h` is the exception model of Armv7-M (B1.5) as its
pseudo-code has it: the modes, the two stack pointers (R[13] is the selected
one; the other is kept in the state and swapped in when the selection
changes), PRIMASK, FAULTMASK, BASEPRI, CONTROL, the exceptions' pending,
active, enabled and priority state, ExecutionPriority (with AIRCR.PRIGROUP),
the choice of the exception to take, PushStack and ExceptionTaken,
ExceptionReturn and PopStack (with its UsageFaults INVPC), the
floating-point context with its lazy preservation (UpdateFPCCR,
PreserveFPState, ExecuteFPCheck), and the escalation of a synchronous
exception to HardFault (or lockup). Its state is `ArmMStateType`
(`arm_m_types.h`), held by the target in its core and reached through the
profile (`ArmMState`). Exceptions are taken between instructions: the target
asks for the exception to take before each one (`ArmMPendingToTake`), and
after one it does what the instruction asked for: an exception return (an
EXC_RETURN value written to PC in Handler mode: the target's BXWritePC
records it) or a synchronous exception (`ArmCallSupervisor`, a fault).

`arm_m_scs.h` is the System Control Space over that state: the NVIC, the
System Control Block, the floating-point context registers and SysTick,
read and written by offset with a byte mask; SysTick counts any number of
its clocks in one step (`ArmMSysTickClock`), so a target can bring it up to
the current clock after a skip of the halted CPU. `arm_pseudo_m_system.h`
has MRS and MSR for all the special registers, CPS and SVC.

`arm_m_mpu.h` models PMSAv7 region selection, permission spans and
MemManage status. The SCS exposes MPU_TYPE through MPU_RASR_A3 and MMFAR.
The target supplies the region count and invalidates cached permissions
on changes. `test/test_m_mpu.c` checks register values, faults and the
permission spans against a byte-by-byte reference. Memory attributes are
stored without modelling their cache or ordering effects.

The floating-point instructions call the profile's `ArmExecuteFPCheck` once
their condition passes (`ArmFPBegin`): in the M profile, the lazy
preservation of a stacked context happens there, before the instruction
changes a register.

`test/test_m_exception.c` checks the model with values worked out by hand
(frames, alignment, EXC_RETURN values, nested and invalid returns, the FP
context at once and lazily, escalation, the special registers, the SCS
registers, SysTick at once against tick by tick); the target's exception
test runs scenarios against QEMU.

## A64 (Armv8-A, AArch64)

A64 has its own headers beside the 32-bit ones, because its operands are 32 or
64 bits wide, number 31 is XZR or SP depending on the instruction, and only
branches are conditional:

| Header | What |
|---|---|
| `a64_types.h` | flags, shift, extend and access types |
| `a64_helpers.h` | AddWithCarry, DecodeBitMasks, ConditionHolds, CRC32, ... for N bits |
| `a64_profile.h` | the operations a target provides in `a64_target_profile.h` |
| `a64_pseudo_dp.h` | integer data processing |
| `a64_pseudo_branch.h` | branches |
| `a64_pseudo_ls.h` | loads and stores of the general registers, exclusives included |
| `a64_fp.h` | what A64 has beyond `arm_fp.h`: 64-bit integers, FMULX, the estimates and their steps; the host's arithmetic where it gives the same result |
| `a64_vector.h` | elements of a SIMD register, and the operations on them |
| `a64_pseudo_fp.h` | scalar floating point; the check that it is enabled |
| `a64_pseudo_simd.h` | SIMD: arithmetic on integers and floating-point numbers, moves and permutations |
| `a64_pseudo_simd_ls.h` | loads and stores of the SIMD&FP registers, LD1 to LD4 and ST1 to ST4 included |
| `a64_system.h` | the system register table's types, and what its access rules ask |
| `a64_pseudo_exception.h` | taking an exception, ERET, SVC, HVC, SMC, BRK, aborts and alignment faults |
| `a64_pseudo_mmu.h` | the stage 1 address translation of EL1&0 and EL2 (4, 16 and 64 KiB granules), AT, PAR_EL1 |
| `a64_pseudo_interrupt.h` | routing, masking and taking of interrupts, the virtual ones of HCR_EL2, ISR_EL1 |
| `a64_pseudo_timer.h` | the Generic Timer's registers: CNTP, CNTV, CNTHP and the counters |
| `a64_pseudo_system.h` | MRS, MSR, SYS, SYSL and MSR (immediate) with their traps, WFI, WFE, SEV |

For a 16 KiB granule the walk checks `ID_AA64MMFR0_EL1.TGran16` on the core.
When the field is zero the walk uses 4 KiB. With 16 KiB each full table uses
11 address bits. A 48-bit input starts at level 0 with two entries. Only
level 2 can map a block, of 32 MiB.

A function returns an error when an access faults, before any register is
written, and `STD_E_DECODE` for operands the architecture leaves UNDEFINED.
The exception model has EL0, EL1 and EL2 with AArch64 only, and no EL3; a
function that takes an exception returns `A64_E_EXCEPTION`. `test/test_a64*.c`
cover every line and branch of the integer and system instructions, and every
function of the floating-point and SIMD ones, whose values the target compares
with QEMU and a processor.

`arm_gicv2.h` is the interrupt controller GIC-400 as Non-secure software sees
it: the state, the registers and the choice of the interrupt for up to eight
CPUs. The target connects it to its bus and its cores. `test/test_gicv2.c`
covers every line and branch.

`tools/generate_a64_decoder.py` generates the decoder from the same Arm data
as the Thumb ones; `tools/rules_armv8a.py` says which features the processor
has (a Raspberry Pi 4's Cortex-A72: Armv8.0-A, floating point, SIMD, CRC32).
`tools/crosscheck_a64_decoder.py` compares it with GNU objdump and
llvm-objdump. `tools/generate_a64_sysreg.py` generates the system registers from the same
package's `Registers.json`: encodings, defined bits, and each access rule as a
C function. First user:
[athrill-target-armv8a](https://github.com/hakoniwalab/athrill-target-armv8a).
