/*
 * Pseudo-code of the AArch64 interrupts: which one is taken, where to, and
 * what is pending (without EL3 and the Virtualization Host Extensions).
 *
 * Interrupts are written as their bits in PSTATE.<A,I,F>. The target tells of
 * the interrupt controller's lines; the virtual ones are bits of HCR_EL2.
 */
#ifndef ARM_COMMON_A64_PSEUDO_INTERRUPT_H
#define ARM_COMMON_A64_PSEUDO_INTERRUPT_H

#include "a64_pseudo_exception.h"

#define A64_INTERRUPT_FIQ 1U
#define A64_INTERRUPT_IRQ 2U
#define A64_INTERRUPT_SERROR 4U

#define A64_HCR_FMO (1ULL << 3U)
#define A64_HCR_IMO (1ULL << 4U)
#define A64_HCR_AMO (1ULL << 5U)
#define A64_HCR_VF (1ULL << 6U)
#define A64_HCR_VI (1ULL << 7U)
#define A64_HCR_VSE (1ULL << 8U)

#define A64_EC_SERROR 0x2FU

/* The interrupts that EL2 takes from below: HCR_EL2.<AMO,IMO,FMO>; TGE counts as all of them. */
static inline uint32 a64_interrupts_routed_to_el2(const TargetCoreType *core)
{
	uint64 hcr = A64SysReg(core, A64_SYSREG_HCR_EL2);

	if ((hcr & A64_HCR_TGE) != 0U) {
		return A64_INTERRUPT_SERROR | A64_INTERRUPT_IRQ | A64_INTERRUPT_FIQ;
	}
	return (uint32)(hcr / A64_HCR_FMO) & 7U;
}

/*
 * The virtual interrupts that EL0 and EL1 have pending:
 *     HCR_EL2.<VSE,VI,VF> where <AMO,IMO,FMO> is 1 and TGE is 0
 */
static inline uint32 a64_virtual_interrupts(const TargetCoreType *core)
{
	uint64 hcr = A64SysReg(core, A64_SYSREG_HCR_EL2);

	if (((hcr & A64_HCR_TGE) != 0U) || (A64PSTATE(core).el == 2U)) {
		return 0U;
	}
	return (uint32)((hcr / A64_HCR_VF) & (hcr / A64_HCR_FMO)) & 7U;
}

/* InterruptPending(): one that ends a WFI, whether PSTATE masks it or not */
static inline std_bool a64_interrupt_pending(const TargetCoreType *core)
{
	return (A64InterruptLines(core) | a64_virtual_interrupts(core)) != 0U;
}

/*
 * ISR_EL1: at EL1 the virtual interrupt instead of the physical one that EL2 takes
 */
static inline uint64 a64_isr_el1(const TargetCoreType *core)
{
	uint32 pending = A64InterruptLines(core);
	uint32 to_el2 = (uint32)(A64SysReg(core, A64_SYSREG_HCR_EL2) / A64_HCR_FMO) & 7U;

	if (A64PSTATE(core).el == 1U) {
		pending = (pending & ~to_el2) | a64_virtual_interrupts(core);
	}
	return (uint64)pending << 6U;
}

/*
 * The physical interrupts that can be taken now.
 *     Below EL2, one that goes to EL2 is not masked by PSTATE.
 *     At EL2, one that goes to EL1 stays pending.
 */
static inline uint32 a64_physical_interrupts_taken(const TargetCoreType *core)
{
	A64PstateType pstate = A64PSTATE(core);
	uint32 lines = A64InterruptLines(core);
	uint32 to_el2 = a64_interrupts_routed_to_el2(core);

	if (pstate.el == 2U) {
		return lines & to_el2 & ~(uint32)pstate.daif;
	}
	return lines & (to_el2 | ~(uint32)pstate.daif);
}

/* The first of several: FIQ, then IRQ, then SError (the implementation's choice) */
static inline uint32 a64_first_interrupt(uint32 interrupts)
{
	if ((interrupts & A64_INTERRUPT_FIQ) != 0U) {
		return A64_INTERRUPT_FIQ;
	}
	return ((interrupts & A64_INTERRUPT_IRQ) != 0U) ? A64_INTERRUPT_IRQ : A64_INTERRUPT_SERROR;
}

static inline uint32 a64_interrupt_vector(uint32 interrupt)
{
	if (interrupt == A64_INTERRUPT_FIQ) {
		return A64_VECTOR_FIQ;
	}
	return (interrupt == A64_INTERRUPT_IRQ) ? A64_VECTOR_IRQ : A64_VECTOR_SERROR;
}

/*
 * Between two instructions: AArch64.TakePhysicalIRQException() and the like,
 * physical interrupts before virtual ones. TRUE: an exception was taken.
 * The target has no source of a physical SError, which would need a syndrome.
 */
static inline std_bool a64_take_interrupt(TargetCoreType *core)
{
	uint32 interrupts = a64_physical_interrupts_taken(core);
	uint32 interrupt;

	if (interrupts != 0U) {
		interrupt = a64_first_interrupt(interrupts);
		a64_take_exception(core, ((a64_interrupts_routed_to_el2(core) & interrupt) != 0U) ? 2U : 1U, A64PC(core),
			a64_interrupt_vector(interrupt));
		return TRUE;
	}
	interrupts = a64_virtual_interrupts(core) & ~(uint32)A64PSTATE(core).daif;
	if (interrupts == 0U) {
		return FALSE;
	}
	interrupt = a64_first_interrupt(interrupts);
	if (interrupt == A64_INTERRUPT_SERROR) {	/* ClearPendingVirtualSError(); the syndrome is 0 */
		A64SysRegWrite(core, A64_SYSREG_HCR_EL2, A64SysReg(core, A64_SYSREG_HCR_EL2) & ~A64_HCR_VSE);
		A64SysRegWrite(core, A64_SYSREG_ESR_EL1, ((uint64)A64_EC_SERROR << 26U) | (1ULL << 25U));
	}
	a64_take_exception(core, 1U, A64PC(core), a64_interrupt_vector(interrupt));
	return TRUE;
}

#endif /* ARM_COMMON_A64_PSEUDO_INTERRUPT_H */
