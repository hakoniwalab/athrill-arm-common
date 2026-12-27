/*
 * The table of the system registers and system instructions that
 * tools/generate_a64_sysreg.py generates, and what its access rules use.
 */
#ifndef ARM_COMMON_A64_SYSTEM_H
#define ARM_COMMON_A64_SYSTEM_H

#include "a64_profile.h"

/*
 * What an access does, as an access rule gives it: go on, with the register
 * itself or with another one; or an exception.
 */
#define A64_ACCESS_SELF 0U
#define A64_ACCESS_UNDEFINED 0x10000000U
#define A64_ACCESS_TRAP(target_el, ec) (0x20000000U | ((target_el) << 8U) | (ec))
#define A64_ACCESS_REGISTER(id) (0x30000000U | (uint32)(id))
#define A64_ACCESS_KIND(access) ((access) & 0xF0000000U)
#define A64_ACCESS_NUMBER(access) ((access) & 0x0FFFFFFFU)

typedef uint32 (*A64AccessRule)(const TargetCoreType *core, uint32 el);

typedef struct {
	uint32 encoding;	/* A64_SYSTEM_ENCODING() */
	uint32 id;		/* A64SystemId */
	const char *name;
	A64AccessRule read;	/* NULL: undefined */
	A64AccessRule write;
	uint64 defined;		/* the bits with a meaning */
	uint64 ones;		/* the reserved bits that read as one */
} A64SystemEntryType;

#define A64_SYSTEM_ENCODING(op0, op1, crn, crm, op2) \
	(((op0) << 14U) | ((op1) << 11U) | ((crn) << 7U) | ((crm) << 3U) | (op2))

/* The entry of an encoding (generated); NULL: unallocated */
const A64SystemEntryType *a64_find_system(uint32 encoding);

/* The entry of an A64SystemId (generated) */
const A64SystemEntryType *a64_system_entry(uint32 id);

#define A64_HCR_HCD (1ULL << 29U)
#define A64_HCR_TGE (1ULL << 27U)
#define A64_HCR_TSC (1ULL << 19U)
#define A64_HCR_TWE (1ULL << 14U)
#define A64_HCR_TWI (1ULL << 13U)
#define A64_MDCR_TDE (1ULL << 8U)
#define A64_SCTLR_SED (1ULL << 8U)
#define A64_SCTLR_E0E (1ULL << 24U)
#define A64_SCTLR_NTWE (1ULL << 18U)
#define A64_SCTLR_NTWI (1ULL << 16U)

/* AArch64.SystemAccessTraptoEL1orEL2(): to EL2 from EL0 when HCR_EL2.TGE is set */
static inline uint32 a64_trap_to_el1_or_el2(const TargetCoreType *core, uint32 el, uint32 ec)
{
	if ((el == 0U) && ((A64SysReg(core, A64_SYSREG_HCR_EL2) & A64_HCR_TGE) != 0U)) {
		return A64_ACCESS_TRAP(2U, ec);
	}
	return A64_ACCESS_TRAP(1U, ec);
}

/* GetNumEventCountersAccessible(): below EL2 only the first MDCR_EL2.HPMN ones */
static inline uint32 a64_event_counters_accessible(const TargetCoreType *core, uint32 el, uint32 counters)
{
	uint32 hpmn = (uint32)(A64SysReg(core, A64_SYSREG_MDCR_EL2) & 0x1FU);

	return ((el < 2U) && (hpmn < counters)) ? hpmn : counters;
}

#endif /* ARM_COMMON_A64_SYSTEM_H */
