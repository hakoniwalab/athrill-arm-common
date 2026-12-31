/*
 * Pseudo-code of the AArch64 exceptions: taking one, returning from it, and
 * the instructions that generate one.
 *
 * EL1 and EL2 run AArch64, EL0 can also run AArch32, and there is no EL3. All
 * the functions that take an exception return A64_E_EXCEPTION.
 */
#ifndef ARM_COMMON_A64_PSEUDO_EXCEPTION_H
#define ARM_COMMON_A64_PSEUDO_EXCEPTION_H

#include "a64_system.h"

/* Exception classes (ESR_ELx.EC) */
#define A64_EC_UNKNOWN 0x00U
#define A64_EC_WFX 0x01U
#define A64_EC_FP_ACCESS 0x07U
#define A64_EC_ILLEGAL_STATE 0x0EU
#define A64_EC_SVC32 0x11U
#define A64_EC_SVC 0x15U
#define A64_EC_HVC 0x16U
#define A64_EC_SMC 0x17U
#define A64_EC_SYSTEM 0x18U
#define A64_EC_INSTRUCTION_ABORT 0x20U	/* from a lower level; + 1: from the same */
#define A64_EC_PC_ALIGNMENT 0x22U
#define A64_EC_DATA_ABORT 0x24U		/* from a lower level; + 1: from the same */
#define A64_EC_SP_ALIGNMENT 0x26U
#define A64_EC_BKPT32 0x38U
#define A64_EC_BRK 0x3CU

/* Fault status codes of the aborts (ISS.DFSC, ISS.IFSC) */
#define A64_FSC_EXTERNAL 0x10U
#define A64_FSC_ALIGNMENT 0x21U
#define A64_FSC_UNSUPPORTED_ATOMIC 0x35U

/* Offsets in the vector table, from the entry's group */
#define A64_VECTOR_SYNCHRONOUS 0x000U
#define A64_VECTOR_IRQ 0x080U
#define A64_VECTOR_FIQ 0x100U
#define A64_VECTOR_SERROR 0x180U

/* GetPSRFromPSTATE() */
static inline uint32 a64_nzcv(A64FlagsType flags)
{
	return ((uint32)flags.n << 31U) | ((uint32)flags.z << 30U) | ((uint32)flags.c << 29U) | ((uint32)flags.v << 28U);
}

static inline uint32 a32_apsr(A64PstateType pstate, A64FlagsType flags)
{
	return a64_nzcv(flags) | ((uint32)pstate.q << 27U) | ((uint32)pstate.ge << 16U);
}

static inline uint64 a64_spsr_from_pstate(const TargetCoreType *core)
{
	A64PstateType pstate = A64PSTATE(core);
	A64FlagsType flags = A64Flags(core);
	uint64 spsr;

	spsr = ((uint64)pstate.ss << 21U) | ((uint64)pstate.il << 20U) | ((uint64)pstate.daif << 6U);
	if (pstate.mode != 0U) {
		spsr |= (uint32)pstate.big_endian << 9U;
		spsr |= ((uint32)(pstate.it & 3U) << 25U) | ((uint32)(pstate.it & 0xFCU) << 8U);
		return spsr | a32_apsr(pstate, flags) | ((uint32)pstate.thumb << 5U) | pstate.mode;
	}
	return spsr | a64_nzcv(flags) | ((uint32)pstate.el << 2U) | pstate.sp;
}

/*
 * AArch64.TakeException(target_el, exception, preferred_exception_return, vect_offset)
 *     if UInt(target_el) > UInt(PSTATE.EL) then vect_offset += ELUsingAArch32(target_el - 1) ? 0x600 : 0x400;
 *     elsif PSTATE.SP == '1' then vect_offset += 0x200;
 *     spsr = GetPSRFromPSTATE();
 *     PSTATE.EL = target_el; PSTATE.nRW = '0'; PSTATE.SP = '1';
 *     SPSR_ELx[] = spsr; ELR_ELx[] = preferred_exception_return;
 *     PSTATE.SS = '0'; PSTATE.<D,A,I,F> = '1111'; PSTATE.IL = '0';
 *     BranchTo(VBAR_ELx[]<63:11>:vect_offset<10:0>);
 */
static inline void a64_take_exception(TargetCoreType *core, uint32 target_el, uint64 preferred_return, uint32 vect_offset)
{
	A64PstateType pstate = A64PSTATE(core);
	uint64 spsr = a64_spsr_from_pstate(core);
	std_bool to_el2 = (target_el == 2U);
	uint64 vbar;

	if (target_el > pstate.el) {
		vect_offset += (!to_el2 && (pstate.mode != 0U)) ? 0x600U : 0x400U;
	}
	else if (pstate.sp == 1U) {
		vect_offset += 0x200U;
	}
	pstate.el = (uint8)target_el;
	pstate.sp = 1U;
	pstate.daif = 0xFU;
	pstate.il = 0U;
	pstate.ss = 0U;
	pstate.mode = 0U;
	pstate.thumb = 0U;
	pstate.it = 0U;
	pstate.q = 0U;
	pstate.ge = 0U;
	pstate.big_endian = 0U;
	A64PSTATEWrite(core, pstate);
	A64SysRegWrite(core, to_el2 ? A64_SYSREG_SPSR_EL2 : A64_SYSREG_SPSR_EL1, spsr);
	A64SysRegWrite(core, to_el2 ? A64_SYSREG_ELR_EL2 : A64_SYSREG_ELR_EL1, preferred_return);
	vbar = A64SysReg(core, to_el2 ? A64_SYSREG_VBAR_EL2 : A64_SYSREG_VBAR_EL1);
	A64BranchTo(core, (vbar & ~0x7FFULL) + vect_offset);
}

/*
 * A synchronous exception: AArch64.ReportException(), then TakeException().
 * IL is 1 for an unknown exception, an Instruction Abort or a Data Abort
 * without a valid instruction syndrome, even for a narrow Thumb instruction.
 */
static inline Std_ReturnType a64_synchronous_exception(TargetCoreType *core, uint32 target_el, uint32 ec, uint32 iss,
	uint64 preferred_return)
{
	uint64 esr = ((uint64)ec << 26U) | iss;

	if ((ec == A64_EC_UNKNOWN) || (ec == A64_EC_ILLEGAL_STATE) || (ec == A64_EC_INSTRUCTION_ABORT)
		|| (ec == A64_EC_DATA_ABORT) || (A64InstructionLength(core) == 4U)) {
		esr |= 1ULL << 25U;
	}

	A64SysRegWrite(core, (target_el == 2U) ? A64_SYSREG_ESR_EL2 : A64_SYSREG_ESR_EL1, esr);
	a64_take_exception(core, target_el, preferred_return, A64_VECTOR_SYNCHRONOUS);
	return A64_E_EXCEPTION;
}

/* The level that handles this level's own exceptions: from EL0 it is EL1, or EL2 with HCR_EL2.TGE */
static inline uint32 a64_exception_target(const TargetCoreType *core)
{
	uint32 el = A64PSTATE(core).el;

	if (el != 0U) {
		return el;
	}
	return ((A64SysReg(core, A64_SYSREG_HCR_EL2) & A64_HCR_TGE) != 0U) ? 2U : 1U;
}

/* AArch64.Undefined() */
static inline Std_ReturnType a64_undefined(TargetCoreType *core)
{
	return a64_synchronous_exception(core, a64_exception_target(core), A64_EC_UNKNOWN, 0U, A64PC(core));
}

/* AArch64.IllegalState(), checked before an instruction executes */
static inline Std_ReturnType a64_illegal_state(TargetCoreType *core)
{
	return a64_synchronous_exception(core, a64_exception_target(core), A64_EC_ILLEGAL_STATE, 0U, A64PC(core));
}

/* AArch64.SPAlignmentFault() */
static inline Std_ReturnType a64_sp_alignment_fault(TargetCoreType *core)
{
	return a64_synchronous_exception(core, a64_exception_target(core), A64_EC_SP_ALIGNMENT, 0U, A64PC(core));
}

/* An exception that gives its address in FAR_ELx */
static inline Std_ReturnType a64_address_exception(TargetCoreType *core, uint32 ec, uint32 iss, uint64 address)
{
	uint32 target_el = a64_exception_target(core);

	A64SysRegWrite(core, (target_el == 2U) ? A64_SYSREG_FAR_EL2 : A64_SYSREG_FAR_EL1, address);
	return a64_synchronous_exception(core, target_el, ec, iss, A64PC(core));
}

/* AArch64.PCAlignmentFault() */
static inline Std_ReturnType a64_pc_alignment_fault(TargetCoreType *core)
{
	return a64_address_exception(core, A64_EC_PC_ALIGNMENT, 0U, A64PC(core));
}

static inline uint32 a64_same_level(const TargetCoreType *core)
{
	return (a64_exception_target(core) == A64PSTATE(core).el) ? 1U : 0U;
}

/* AArch64.InstructionAbort(), of the instruction at the pc */
static inline Std_ReturnType a64_instruction_abort(TargetCoreType *core, uint32 fault_status)
{
	return a64_address_exception(core, A64_EC_INSTRUCTION_ABORT + a64_same_level(core), fault_status, A64PC(core));
}

/* AArch64.DataAbort(): ISS.WnR and ISS.DFSC */
static inline Std_ReturnType a64_data_abort(TargetCoreType *core, uint64 address, uint32 fault_status, std_bool write)
{
	uint32 iss = (write ? (1U << 6U) : 0U) | fault_status;

	return a64_address_exception(core, A64_EC_DATA_ABORT + a64_same_level(core), iss, address);
}

typedef struct {
	uint32 imm16;
} a64_exception_input_type;

/* SVC: AArch64.CallSupervisor(imm16); it returns behind the instruction. */
static inline Std_ReturnType a64_pseudo_svc(TargetCoreType *core, const a64_exception_input_type *in)
{
	return a64_synchronous_exception(core, a64_exception_target(core), A64_EC_SVC, in->imm16, A64PC(core) + 4U);
}

/*
 * HVC
 *     if PSTATE.EL == EL0 then UNDEFINED;
 *     hvc_enable = NOT(HCR_EL2.HCD);	(without EL3)
 *     if hvc_enable == '0' then UNDEFINED;
 *     AArch64.CallHypervisor(imm16);
 */
static inline Std_ReturnType a64_pseudo_hvc(TargetCoreType *core, const a64_exception_input_type *in)
{
	if ((A64PSTATE(core).el == 0U) || ((A64SysReg(core, A64_SYSREG_HCR_EL2) & A64_HCR_HCD) != 0U)) {
		return a64_undefined(core);
	}
	return a64_synchronous_exception(core, 2U, A64_EC_HVC, in->imm16, A64PC(core) + 4U);
}

/*
 * SMC: undefined without EL3, except that EL2 can trap it from EL1:
 *     if PSTATE.EL == EL1 && EL2Enabled() && HCR_EL2.TSC == '1' then
 *         the SMC instruction exception to EL2, which returns to the SMC
 */
static inline Std_ReturnType a64_pseudo_smc(TargetCoreType *core, const a64_exception_input_type *in)
{
	if ((A64PSTATE(core).el == 1U) && ((A64SysReg(core, A64_SYSREG_HCR_EL2) & A64_HCR_TSC) != 0U)) {
		return a64_synchronous_exception(core, 2U, A64_EC_SMC, in->imm16, A64PC(core));
	}
	return a64_undefined(core);
}

/*
 * BRK: AArch64.SoftwareBreakpoint(imm16)
 *     route_to_el2 = (PSTATE.EL IN {EL0, EL1} && EL2Enabled() &&
 *                     (HCR_EL2.TGE == '1' || MDCR_EL2.TDE == '1'));
 */
static inline Std_ReturnType a64_breakpoint(TargetCoreType *core, uint32 ec, uint32 imm16)
{
	uint32 target_el = a64_exception_target(core);

	if (((A64SysReg(core, A64_SYSREG_HCR_EL2) & A64_HCR_TGE) != 0U)
		|| ((A64SysReg(core, A64_SYSREG_MDCR_EL2) & A64_MDCR_TDE) != 0U)) {
		target_el = 2U;
	}
	return a64_synchronous_exception(core, target_el, ec, imm16, A64PC(core));
}

static inline Std_ReturnType a64_pseudo_brk(TargetCoreType *core, const a64_exception_input_type *in)
{
	return a64_breakpoint(core, A64_EC_BRK, in->imm16);
}

/*
 * IllegalExceptionReturn(spsr): an unavailable execution state or mode; a reserved or missing level; a
 * higher level than this one; EL0 with a stack pointer of its own; EL1 when
 * HCR_EL2.TGE makes EL2 its host.
 */
static inline std_bool a64_illegal_exception_return(const TargetCoreType *core, uint64 spsr)
{
	uint32 mode = (uint32)(spsr & 0x1FU);
	uint32 target_el = (mode >> 2U) & 3U;

	if ((mode & 0x10U) != 0U) {
		return (mode != 0x10U) || !A64AArch32EL0(core);
	}
	if ((mode & 2U) != 0U) {
		return TRUE;
	}
	if (target_el > A64PSTATE(core).el) {	/* EL3 is among these */
		return TRUE;
	}
	if ((target_el == 0U) && ((mode & 1U) != 0U)) {
		return TRUE;
	}
	return (target_el == 1U) && ((A64SysReg(core, A64_SYSREG_HCR_EL2) & A64_HCR_TGE) != 0U);
}

/* RestoredITBits(): A32, a reserved mask, or a multi-instruction block with ITD set. */
static inline uint8 a32_restored_it(const TargetCoreType *core, uint64 spsr)
{
	uint8 it = (uint8)(((spsr >> 25U) & 3U) | ((spsr >> 8U) & 0xFCU));

	if (((spsr & 0x20U) == 0U) || ((it & 15U) == 0U)
		|| (((it & 7U) != 0U) && ((A64SysReg(core, A64_SYSREG_SCTLR_EL1) & 0x80U) != 0U))) {
		return 0U;
	}
	return it;
}

/*
 * ERET
 *     if PSTATE.EL == EL0 then UNDEFINED;
 *     AArch64.ExceptionReturn(ELR_ELx[], SPSR_ELx[]):
 *         SetPSTATEFromPSR(spsr);	an illegal one keeps EL and SP, and sets IL
 *         ClearExclusiveLocal(ProcessorID());
 *         SendEventLocal();
 *         BranchTo(new_pc);
 */
static inline Std_ReturnType a64_pseudo_eret(TargetCoreType *core)
{
	A64PstateType pstate = A64PSTATE(core);
	A64FlagsType flags;
	uint64 new_pc;
	uint64 spsr;

	if (pstate.el == 0U) {
		return a64_undefined(core);
	}
	new_pc = A64SysReg(core, (pstate.el == 2U) ? A64_SYSREG_ELR_EL2 : A64_SYSREG_ELR_EL1);
	spsr = A64SysReg(core, (pstate.el == 2U) ? A64_SYSREG_SPSR_EL2 : A64_SYSREG_SPSR_EL1);
	pstate.ss = 0U;		/* DebugExceptionReturnSS(): no software step */
	if (a64_illegal_exception_return(core, spsr)) {
		pstate.il = 1U;
	}
	else if ((spsr & 0x10U) != 0U) {
		pstate.el = 0U;
		pstate.sp = 0U;
		pstate.mode = 0x10U;
		pstate.il = (uint8)((spsr >> 20U) & 1U);
		pstate.thumb = (uint8)((spsr >> 5U) & 1U);
		pstate.it = a32_restored_it(core, spsr);
		pstate.big_endian = (uint8)((spsr >> 9U) & 1U);
		pstate.q = (uint8)((spsr >> 27U) & 1U);
		pstate.ge = (uint8)((spsr >> 16U) & 0xFU);
		new_pc = (uint32)new_pc & (pstate.thumb ? ~1U : ~3U);
	}
	else {
		pstate.il = (uint8)((spsr >> 20U) & 1U);
		pstate.el = (uint8)((spsr >> 2U) & 3U);
		pstate.sp = (uint8)(spsr & 1U);
	}
	pstate.daif = (uint8)((spsr >> 6U) & (pstate.mode ? 7U : 0xFU));
	flags.n = (uint8)((spsr >> 31U) & 1U);
	flags.z = (uint8)((spsr >> 30U) & 1U);
	flags.c = (uint8)((spsr >> 29U) & 1U);
	flags.v = (uint8)((spsr >> 28U) & 1U);
	A64PSTATEWrite(core, pstate);
	A64FlagsWrite(core, flags);
	A64ClearExclusiveLocal(core);
	A64EventRegisterWrite(core, TRUE);
	A64BranchTo(core, new_pc);
	return STD_E_OK;
}

#endif /* ARM_COMMON_A64_PSEUDO_EXCEPTION_H */
