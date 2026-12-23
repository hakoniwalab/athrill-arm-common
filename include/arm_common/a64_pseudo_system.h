/*
 * Pseudo-code of the A64 system instructions: MRS, MSR, SYS, and the waits
 * and events.
 */
#ifndef ARM_COMMON_A64_PSEUDO_SYSTEM_H
#define ARM_COMMON_A64_PSEUDO_SYSTEM_H

#include "a64_pseudo_interrupt.h"

#define A64_ISS_COND_ALWAYS 0x01E00000U	/* ISS.CV = 1, ISS.COND = '1110' */

typedef struct {
	uint32 op0;
	uint32 op1;
	uint32 crn;
	uint32 crm;
	uint32 op2;
	uint32 t;
} a64_system_input_type;

/*
 * AArch64.SystemAccessTrap(target_el, ec): the exception of an access that
 * EL1 or EL2 traps. Its syndrome names the encoding (EC 0x18), or is that of
 * the floating-point trap; EC 0 reports an undefined instruction.
 */
static inline Std_ReturnType a64_system_access_trap(TargetCoreType *core, uint32 access, const a64_system_input_type *in,
	std_bool read)
{
	uint32 target_el = (access >> 8U) & 3U;
	uint32 ec = access & 0xFFU;
	uint32 iss = 0U;

	if (ec == A64_EC_SYSTEM) {
		iss = (in->op0 << 20U) | (in->op2 << 17U) | (in->op1 << 14U) | (in->crn << 10U) | (in->t << 5U)
			| (in->crm << 1U) | (read ? 1U : 0U);
	}
	else if (ec == A64_EC_FP_ACCESS) {
		iss = A64_ISS_COND_ALWAYS;
	}
	return a64_synchronous_exception(core, target_el, ec, iss, A64PC(core));
}

/*
 * The access rule of an encoding. STD_E_OK: the access goes on, with the
 * register *id.
 */
static inline Std_ReturnType a64_system_access(TargetCoreType *core, const A64SystemEntryType *entry,
	const a64_system_input_type *in, std_bool read, uint32 *id)
{
	A64AccessRule rule = NULL;
	uint32 access;

	if (entry != NULL) {
		rule = read ? entry->read : entry->write;
	}
	if (rule == NULL) {
		return a64_undefined(core);
	}
	access = rule(core, A64PSTATE(core).el);
	switch (A64_ACCESS_KIND(access)) {
	case A64_ACCESS_UNDEFINED:
		return a64_undefined(core);
	case A64_ACCESS_KIND(A64_ACCESS_TRAP(0U, 0U)):
		return a64_system_access_trap(core, access, in, read);
	case A64_ACCESS_KIND(A64_ACCESS_REGISTER(0U)):
		*id = A64_ACCESS_NUMBER(access);
		return STD_E_OK;
	default:
		*id = entry->id;
		return STD_E_OK;
	}
}

/* The fields of PSTATE as registers; the others are the target's. */
static inline Std_ReturnType a64_system_read(TargetCoreType *core, uint32 id, uint64 *value)
{
	A64PstateType pstate = A64PSTATE(core);
	A64FlagsType flags = A64Flags(core);

	switch (id) {
	case A64_SYSREG_NZCV:
		*value = ((uint64)flags.n << 31U) | ((uint64)flags.z << 30U) | ((uint64)flags.c << 29U) | ((uint64)flags.v << 28U);
		return STD_E_OK;
	case A64_SYSREG_DAIF:
		*value = (uint64)pstate.daif << 6U;
		return STD_E_OK;
	case A64_SYSREG_CurrentEL:
		*value = (uint64)pstate.el << 2U;
		return STD_E_OK;
	case A64_SYSREG_SPSel:
		*value = pstate.sp;
		return STD_E_OK;
	default:
		return A64SystemRead(core, id, value);
	}
}

static inline Std_ReturnType a64_system_write(TargetCoreType *core, uint32 id, uint64 value)
{
	A64PstateType pstate = A64PSTATE(core);
	A64FlagsType flags;

	switch (id) {
	case A64_SYSREG_NZCV:
		flags.n = (uint8)((value >> 31U) & 1U);
		flags.z = (uint8)((value >> 30U) & 1U);
		flags.c = (uint8)((value >> 29U) & 1U);
		flags.v = (uint8)((value >> 28U) & 1U);
		A64FlagsWrite(core, flags);
		return STD_E_OK;
	case A64_SYSREG_DAIF:
		pstate.daif = (uint8)((value >> 6U) & 0xFU);
		break;
	case A64_SYSREG_SPSel:
	case A64_SYSOP_PSTATE_SPSel:
		pstate.sp = (uint8)(value & 1U);
		break;
	case A64_SYSOP_PSTATE_DAIFSet:
		pstate.daif |= (uint8)value;
		break;
	case A64_SYSOP_PSTATE_DAIFClr:
		pstate.daif &= (uint8)~value;
		break;
	default:
		return A64SystemWrite(core, id, value);
	}
	A64PSTATEWrite(core, pstate);
	return STD_E_OK;
}

/* MRS: X[t, 64] = the register */
static inline Std_ReturnType a64_pseudo_mrs(TargetCoreType *core, const a64_system_input_type *in)
{
	const A64SystemEntryType *entry = a64_find_system(A64_SYSTEM_ENCODING(in->op0, in->op1, in->crn, in->crm, in->op2));
	uint32 id = 0U;
	uint64 value = 0U;
	Std_ReturnType err;

	err = a64_system_access(core, entry, in, TRUE, &id);
	if (err != STD_E_OK) {
		return err;
	}
	err = a64_system_read(core, id, &value);
	if (err != STD_E_OK) {
		return err;
	}
	A64XZRWrite(core, in->t, 64U, value);
	return STD_E_OK;
}

/* MSR (register): the register = X[t, 64]. SYS: the instruction with the operand X[t, 64]. */
static inline Std_ReturnType a64_pseudo_msr(TargetCoreType *core, const a64_system_input_type *in)
{
	const A64SystemEntryType *entry = a64_find_system(A64_SYSTEM_ENCODING(in->op0, in->op1, in->crn, in->crm, in->op2));
	uint32 id = 0U;
	Std_ReturnType err;

	err = a64_system_access(core, entry, in, FALSE, &id);
	if (err != STD_E_OK) {
		return err;
	}
	return a64_system_write(core, id, A64XZR(core, in->t, 64U));
}

/* MSR (immediate): a field of PSTATE from CRm, which is not a part of the encoding */
static inline Std_ReturnType a64_pseudo_msr_imm(TargetCoreType *core, const a64_system_input_type *in)
{
	const A64SystemEntryType *entry = a64_find_system(A64_SYSTEM_ENCODING(0U, in->op1, 4U, 0U, in->op2));
	uint32 id = 0U;
	Std_ReturnType err;

	err = a64_system_access(core, entry, in, FALSE, &id);
	if (err != STD_E_OK) {
		return err;
	}
	return a64_system_write(core, id, in->crm);
}

/*
 * AArch64.CheckForWFxTrap(), for EL1 and then for EL2.
 * ISS.TI is 0 for WFI, 1 for WFE.
 */
static inline Std_ReturnType a64_check_wfx_trap(TargetCoreType *core, std_bool wfe)
{
	uint32 el = A64PSTATE(core).el;
	uint32 iss = A64_ISS_COND_ALWAYS | (wfe ? 1U : 0U);

	if ((el == 0U) && ((A64SysReg(core, A64_SYSREG_SCTLR_EL1) & (wfe ? A64_SCTLR_NTWE : A64_SCTLR_NTWI)) == 0U)) {
		return a64_synchronous_exception(core, a64_exception_target(core), A64_EC_WFX, iss, A64PC(core));
	}
	if ((el < 2U) && ((A64SysReg(core, A64_SYSREG_HCR_EL2) & (wfe ? A64_HCR_TWE : A64_HCR_TWI)) != 0U)) {
		return a64_synchronous_exception(core, 2U, A64_EC_WFX, iss, A64PC(core));
	}
	return STD_E_OK;
}

/*
 * WFI: if !InterruptPending() then the traps, then WaitForInterrupt()
 */
static inline Std_ReturnType a64_pseudo_wfi(TargetCoreType *core)
{
	Std_ReturnType err;

	if (a64_interrupt_pending(core)) {
		return STD_E_OK;
	}
	err = a64_check_wfx_trap(core, FALSE);
	if (err == STD_E_OK) {
		A64WaitForInterrupt(core);
	}
	return err;
}

/*
 * WFE: if IsEventRegisterSet() then ClearEventRegister(); else the traps,
 * then WaitForEvent()
 */
static inline Std_ReturnType a64_pseudo_wfe(TargetCoreType *core)
{
	Std_ReturnType err;

	if (A64EventRegister(core)) {
		A64EventRegisterWrite(core, FALSE);
		return STD_E_OK;
	}
	err = a64_check_wfx_trap(core, TRUE);
	if (err == STD_E_OK) {
		A64WaitForEvent(core);
	}
	return err;
}

/* SEV: SendEvent(), to every PE */
static inline Std_ReturnType a64_pseudo_sev(TargetCoreType *core)
{
	A64SendEvent(core);
	return STD_E_OK;
}

/* SEVL: SendEventLocal() */
static inline Std_ReturnType a64_pseudo_sevl(TargetCoreType *core)
{
	A64EventRegisterWrite(core, TRUE);
	return STD_E_OK;
}

#endif /* ARM_COMMON_A64_PSEUDO_SYSTEM_H */
