/*
 * The A64 profile interface: how the A64 pseudo-code reaches the processor.
 *
 * A target provides "a64_target_profile.h" on its include path, which
 * defines TargetCoreType and the operations below (static inline, so they
 * fold into the pseudo-code).
 *
 *   uint64 A64X(const TargetCoreType *core, uint32 n)
 *   void A64XWrite(TargetCoreType *core, uint32 n, uint64 value)
 *       X[n, 64] for n = 0..30. Number 31 does not reach the target.
 *   A64VectorType A64V(const TargetCoreType *core, uint32 n)
 *   void A64VWrite(TargetCoreType *core, uint32 n, A64VectorType value)
 *       V[n, 128] for n = 0..31.
 *   uint64 A64SP(const TargetCoreType *core)
 *   void A64SPWrite(TargetCoreType *core, uint64 value)
 *       The current stack pointer.
 *   uint64 A64PC(const TargetCoreType *core)
 *       The address of this instruction.
 *   void A64BranchTo(TargetCoreType *core, uint64 address)
 *       BranchTo(): the address of the next instruction. Without it, the next
 *       instruction is the following one.
 *   A64FlagsType A64Flags(const TargetCoreType *core)
 *   void A64FlagsWrite(TargetCoreType *core, A64FlagsType flags)
 *       PSTATE.N, Z, C, V.
 *   Std_ReturnType A64CheckSPAlignment(TargetCoreType *core)
 *       CheckSPAlignment(), before a memory access with SP as its base.
 *   Std_ReturnType A64MemRead(TargetCoreType *core, uint64 address, uint32 size, A64AccessType type, uint64 *value)
 *   Std_ReturnType A64MemWrite(TargetCoreType *core, uint64 address, uint32 size, A64AccessType type, uint64 value)
 *       Mem[address, size, accdesc] for size 1, 2, 4 or 8, little endian
 *       (alignment checks, translation, bus).
 *   Std_ReturnType A64MemAtomic(TargetCoreType *core, uint64 address, uint32 size, A64MemAtomicOp op,
 *       const uint64 operand[2], const uint64 expected[2], uint64 old[2])
 *       One atomic access of 1, 2, 4, 8 or 16 bytes. The low bits come first.
 *       Only CAS uses expected. On success old holds the zero-extended data.
 *   Std_ReturnType A64PhysicalRead64(TargetCoreType *core, uint64 address, uint64 *value)
 *       A translation table descriptor at a physical address; an error when
 *       the memory system aborts (no exception is taken here).
 *   Std_ReturnType A64AlignmentFault(TargetCoreType *core, uint64 address, std_bool write)
 *       The Alignment fault of an access at that address (an error).
 *   void A64SetExclusiveMonitors(TargetCoreType *core, uint64 address, uint32 size)
 *   std_bool A64ExclusiveMonitorsPass(TargetCoreType *core, uint64 address, uint32 size)
 *   void A64ClearExclusiveLocal(TargetCoreType *core)
 *       The exclusive monitors, size up to 16.
 *
 * For the exceptions and the system registers. "a64_sysreg.h", on the
 * target's include path too, has their numbers (generate_a64_sysreg.py):
 *
 *   A64PstateType A64PSTATE(const TargetCoreType *core)
 *   void A64PSTATEWrite(TargetCoreType *core, A64PstateType pstate)
 *       PSTATE without the flags. A write that changes EL or SP changes the
 *       current stack pointer.
 *   std_bool A64AArch32EL0(const TargetCoreType *core)
 *       Whether ERET may select AArch32 User state.
 *   uint32 A64InstructionLength(const TargetCoreType *core)
 *       The length in bytes for an exception reporting the instruction's size.
 *   uint64 A64SysReg(const TargetCoreType *core, uint32 id)
 *   void A64SysRegWrite(TargetCoreType *core, uint32 id, uint64 value)
 *       The register's stored value, without any access rule or effect.
 *   Std_ReturnType A64SystemRead(TargetCoreType *core, uint32 id, uint64 *value)
 *   Std_ReturnType A64SystemWrite(TargetCoreType *core, uint32 id, uint64 value)
 *       What an MRS, MSR or SYS does that is allowed; PSTATE's fields do not
 *       reach the target.
 *   std_bool A64EventRegister(const TargetCoreType *core)
 *   void A64EventRegisterWrite(TargetCoreType *core, std_bool set)
 *       The event register of WFE.
 *   void A64SendEvent(TargetCoreType *core)
 *       SEV: sets the event register of every core, this one included.
 *   void A64WaitForEvent(TargetCoreType *core)
 *       WFE waits: the target may let the core go on at any time.
 *   uint32 A64InterruptLines(const TargetCoreType *core)
 *       The physical interrupts that are pending, as bits of PSTATE.<A,I,F>.
 *   void A64WaitForInterrupt(TargetCoreType *core)
 *       WFI waits: the target may stop the core until a64_interrupt_pending().
 *   uint64 A64PhysicalCounter(const TargetCoreType *core)
 *       The system counter's value now (CNTPCT_EL0).
 *
 * An operation that faults returns an error; the pseudo-code stops there and
 * returns it. The pseudo-code itself returns STD_E_DECODE for an UNDEFINED
 * combination of operands.
 */
#ifndef ARM_COMMON_A64_PROFILE_H
#define ARM_COMMON_A64_PROFILE_H

#include "a64_helpers.h"
#include "a64_sysreg.h"
#include "a64_target_profile.h"

/* X[n, N] with XZR for number 31 */
static inline uint64 A64XZR(const TargetCoreType *core, uint32 n, uint32 N)
{
	if (n == A64_REG_ZR) {
		return 0U;
	}
	return A64X(core, n) & A64Ones(N);
}

/* X[n, N] = value (zero-extended to 64 bits), ignored for XZR */
static inline void A64XZRWrite(TargetCoreType *core, uint32 n, uint32 N, uint64 value)
{
	if (n != A64_REG_ZR) {
		A64XWrite(core, n, value & A64Ones(N));
	}
}

/* if n == 31 then SP[]<N-1:0> else X[n, N] */
static inline uint64 A64XSP(const TargetCoreType *core, uint32 n, uint32 N)
{
	if (n == A64_REG_ZR) {
		return A64SP(core) & A64Ones(N);
	}
	return A64X(core, n) & A64Ones(N);
}

/* if d == 31 then SP[] = ZeroExtend(value, 64) else X[d, N] = value */
static inline void A64XSPWrite(TargetCoreType *core, uint32 d, uint32 N, uint64 value)
{
	if (d == A64_REG_ZR) {
		A64SPWrite(core, value & A64Ones(N));
	}
	else {
		A64XWrite(core, d, value & A64Ones(N));
	}
}

#endif /* ARM_COMMON_A64_PROFILE_H */
