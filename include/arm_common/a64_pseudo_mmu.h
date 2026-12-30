/*
 * Pseudo-code of the VMSAv8-64 address translation: stage 1 of the EL1&0 and
 * the EL2 regimes in Armv8.0-A, with 4 KiB, 16 KiB and 64 KiB granules, and the
 * address translation instructions (AT).
 *
 * The descriptor's access flag and the permissions are never written by the
 * walk (no FEAT_HAFDBS). Stage 2 is not here: the output is a physical address.
 */
#ifndef ARM_COMMON_A64_PSEUDO_MMU_H
#define ARM_COMMON_A64_PSEUDO_MMU_H

#include "a64_pseudo_exception.h"

/* Fault status codes; the first four take the level of the walk (+ 0 to 3) */
#define A64_FSC_ADDRESS_SIZE 0x00U
#define A64_FSC_TRANSLATION 0x04U
#define A64_FSC_ACCESS_FLAG 0x08U
#define A64_FSC_PERMISSION 0x0CU
#define A64_FSC_EXTERNAL_ON_WALK 0x14U
#define A64_FSC_NONE 0x40U		/* not a code: no fault */

#define A64_SCTLR_M (1ULL << 0U)
#define A64_SCTLR_WXN (1ULL << 19U)
#define A64_TCR_EPD0 (1ULL << 7U)
#define A64_TCR_EPD1 (1ULL << 23U)
#define A64_TCR_TBI0 (1ULL << 37U)
#define A64_TCR_TBI1 (1ULL << 38U)
#define A64_TCR_EL2_TBI (1ULL << 20U)
#define A64_TSZ_MIN 16U
#define A64_TSZ_MAX 39U
#define A64_VA_RANGE_BIT 55U		/* chooses TTBR0_EL1 or TTBR1_EL1 */

#define A64_DESC_VALID (1ULL << 0U)
#define A64_DESC_TABLE (1ULL << 1U)	/* at level 3: a page */
#define A64_DESC_AP1 (1ULL << 6U)	/* EL0 has access */
#define A64_DESC_AP2 (1ULL << 7U)	/* read-only */
#define A64_DESC_AF (1ULL << 10U)
#define A64_DESC_NG (1ULL << 11U)
#define A64_DESC_PXN (1ULL << 53U)
#define A64_DESC_UXN (1ULL << 54U)	/* XN in the EL2 regime */
#define A64_DESC_PXNTABLE (1ULL << 59U)
#define A64_DESC_UXNTABLE (1ULL << 60U)
#define A64_DESC_APTABLE0 (1ULL << 61U)	/* no access from EL0 */
#define A64_DESC_APTABLE1 (1ULL << 62U)	/* read-only */

/* What an access wants. Cache maintenance by address only needs the translation, and at EL0 to be readable. */
typedef enum {
	A64Permission_READ = 0,
	A64Permission_WRITE,
	A64Permission_EXECUTE,
	A64Permission_MAINTENANCE,
} A64PermissionType;

#define A64_ALLOWED(permission) (1U << (uint32)(permission))

typedef struct {
	uint32 fault;		/* A64_FSC_NONE, or why there is no output address */
	uint64 address;		/* the physical address */
	uint64 mask;		/* the low bits that this mapping does not change: its size - 1 */
	uint32 level;		/* of the descriptor */
	uint32 allowed_el0;	/* A64_ALLOWED() of READ, WRITE, EXECUTE */
	uint32 allowed_high;	/* the same for EL1, or for EL2 in its regime */
	uint32 attributes;	/* the byte of MAIR_ELx */
	uint32 shareability;	/* the descriptor's SH */
	std_bool global;	/* for all the ASIDs */
	std_bool disabled;	/* stage 1 is off: the output is the input */
} A64TranslationType;

/* The part of TCR_ELx, TTBRn_ELx and SCTLR_ELx that a walk uses (S1TTWParams) */
typedef struct {
	uint64 ttbr;
	uint32 tsz;
	uint32 granule_bits;
	uint32 output_bits;
	uint32 top_bit;		/* AddrTop() */
	std_bool out_of_range;	/* VAIsOutOfRange(), a TnSZ out of its limits, or EPDn */
	std_bool wxn;
	std_bool el2;
} A64WalkParametersType;

static inline uint64 a64_bits(uint64 value, uint32 high, uint32 low)
{
	return (value >> low) & A64Ones((high - low) + 1U);
}

/* AArch64.PhysicalAddressSize(): of TCR_ELx.IPS, PS or ID_AA64MMFR0_EL1.PARange */
static inline uint32 a64_physical_address_bits(const TargetCoreType *core, uint32 encoded)
{
	static const uint8 bits[] = { 32U, 36U, 40U, 42U, 44U, 48U, 48U, 48U };
	uint32 implemented = bits[A64SysReg(core, A64_SYSREG_ID_AA64MMFR0_EL1) & 7U];

	return (bits[encoded & 7U] < implemented) ? bits[encoded & 7U] : implemented;
}

/* The upper of the bits an address uses: 63, or 55 when the top byte is ignored */
static inline uint32 a64_top_bit(const TargetCoreType *core, std_bool el2, uint64 address)
{
	uint64 tbi;

	if (el2) {
		tbi = A64SysReg(core, A64_SYSREG_TCR_EL2) & A64_TCR_EL2_TBI;
	}
	else if (a64_bits(address, A64_VA_RANGE_BIT, A64_VA_RANGE_BIT) != 0U) {
		tbi = A64SysReg(core, A64_SYSREG_TCR_EL1) & A64_TCR_TBI1;
	}
	else {
		tbi = A64SysReg(core, A64_SYSREG_TCR_EL1) & A64_TCR_TBI0;
	}
	return (tbi != 0U) ? 55U : 63U;
}

/*
 * AArch64.BranchAddr(vaddress, el): where a branch goes with an ignored top byte
 *     if (el IN {EL0, EL1}) && vaddress<msbit> == '1' then
 *         return SignExtend(vaddress<msbit:0>, 64);
 *     else
 *         return ZeroExtend(vaddress<msbit:0>, 64);
 */
static inline uint64 a64_branch_address(const TargetCoreType *core, uint64 address)
{
	std_bool el2 = (A64PSTATE(core).el == 2U);
	uint32 top_bit = a64_top_bit(core, el2, address);

	if (top_bit == 63U) {
		return address;
	}
	if (!el2 && (a64_bits(address, top_bit, top_bit) != 0U)) {
		return address | ~A64Ones(top_bit + 1U);
	}
	return address & A64Ones(top_bit + 1U);
}

/* TG0 (4 KiB, 64 KiB, 16 KiB) and TG1 (reserved, 16 KiB, 4 KiB, 64 KiB); one that is not implemented is 4 KiB */
static inline uint32 a64_granule_bits(const TargetCoreType *core, uint32 tg, std_bool upper)
{
	if ((tg == (upper ? 1U : 2U)) && (a64_bits(A64SysReg(core, A64_SYSREG_ID_AA64MMFR0_EL1), 23U, 20U) != 0U)) {
		return 14U;
	}
	return (tg == (upper ? 3U : 1U)) ? 16U : 12U;
}

/* AArch64.GetS1TTWParams() and AArch64.VAIsOutOfRange() */
static inline A64WalkParametersType a64_walk_parameters(const TargetCoreType *core, std_bool el2, uint64 address)
{
	uint64 tcr = A64SysReg(core, el2 ? A64_SYSREG_TCR_EL2 : A64_SYSREG_TCR_EL1);
	std_bool upper = !el2 && (a64_bits(address, A64_VA_RANGE_BIT, A64_VA_RANGE_BIT) != 0U);
	A64WalkParametersType params;
	uint32 input_bits;
	uint64 top;

	params.el2 = el2;
	params.top_bit = a64_top_bit(core, el2, address);
	params.wxn = (A64SysReg(core, el2 ? A64_SYSREG_SCTLR_EL2 : A64_SYSREG_SCTLR_EL1) & A64_SCTLR_WXN) != 0U;
	if (upper) {
		params.ttbr = A64SysReg(core, A64_SYSREG_TTBR1_EL1);
		params.tsz = (uint32)a64_bits(tcr, 21U, 16U);
		params.granule_bits = a64_granule_bits(core, (uint32)a64_bits(tcr, 31U, 30U), TRUE);
		params.out_of_range = (tcr & A64_TCR_EPD1) != 0U;
	}
	else {
		params.ttbr = A64SysReg(core, el2 ? A64_SYSREG_TTBR0_EL2 : A64_SYSREG_TTBR0_EL1);
		params.tsz = (uint32)a64_bits(tcr, 5U, 0U);
		params.granule_bits = a64_granule_bits(core, (uint32)a64_bits(tcr, 15U, 14U), FALSE);
		params.out_of_range = !el2 && ((tcr & A64_TCR_EPD0) != 0U);
	}
	params.output_bits = a64_physical_address_bits(core, (uint32)(el2 ? a64_bits(tcr, 18U, 16U) : a64_bits(tcr, 34U, 32U)));
	if ((params.tsz < A64_TSZ_MIN) || (params.tsz > A64_TSZ_MAX)) {
		params.out_of_range = TRUE;
		return params;
	}
	input_bits = 64U - params.tsz;
	top = a64_bits(address, params.top_bit, input_bits);
	if (top != (upper ? A64Ones((params.top_bit - input_bits) + 1U) : 0U)) {
		params.out_of_range = TRUE;
	}
	return params;
}

/*
 * AArch64.S1DirectBasePermissions(), with the tables' limits and WXN applied:
 * EL1 does not execute what EL0 can write.
 */
static inline void a64_stage1_permissions(A64TranslationType *out, const A64WalkParametersType *params, uint64 descriptor)
{
	uint32 rw = A64_ALLOWED(A64Permission_READ);

	if ((descriptor & A64_DESC_AP2) == 0U) {
		rw |= A64_ALLOWED(A64Permission_WRITE);
	}
	out->allowed_high = rw;
	out->allowed_el0 = (!params->el2 && ((descriptor & A64_DESC_AP1) != 0U)) ? rw : 0U;
	if (params->el2) {
		if ((descriptor & A64_DESC_UXN) == 0U) {
			out->allowed_high |= A64_ALLOWED(A64Permission_EXECUTE);
		}
	}
	else {
		if ((descriptor & A64_DESC_UXN) == 0U) {
			out->allowed_el0 |= A64_ALLOWED(A64Permission_EXECUTE);
		}
		if (((descriptor & A64_DESC_PXN) == 0U) && ((out->allowed_el0 & A64_ALLOWED(A64Permission_WRITE)) == 0U)) {
			out->allowed_high |= A64_ALLOWED(A64Permission_EXECUTE);
		}
	}
	if (params->wxn) {
		if ((out->allowed_high & A64_ALLOWED(A64Permission_WRITE)) != 0U) {
			out->allowed_high &= ~A64_ALLOWED(A64Permission_EXECUTE);
		}
		if ((out->allowed_el0 & A64_ALLOWED(A64Permission_WRITE)) != 0U) {
			out->allowed_el0 &= ~A64_ALLOWED(A64Permission_EXECUTE);
		}
	}
}

/*
 * AArch64.S1Walk()
 *     each level: the descriptor at base + index * 8; an abort is reported
 *     with its level, an invalid one is a Translation fault, an address
 *     beyond TCR_ELx.IPS an Address size fault; the last one needs its
 *     access flag set.
 */
static inline void a64_stage1_walk(TargetCoreType *core, const A64WalkParametersType *params, uint64 address,
	A64TranslationType *out)
{
	uint32 stride = params->granule_bits - 3U;
	uint32 input_bits = 64U - params->tsz;
	uint32 level = 4U - (((input_bits - params->granule_bits) + (stride - 1U)) / stride);
	uint32 shift = params->granule_bits + ((3U - level) * stride);
	uint32 block_level = (params->granule_bits == 12U) ? 1U : 2U;
	uint64 page_bits = A64Ones(48U) & ~A64Ones(params->granule_bits);
	uint64 base = params->ttbr & A64Ones(48U) & ~A64Ones((input_bits - shift) + 3U);
	uint64 limits = 0U;		/* the tables' APTable, UXNTable and PXNTable as a descriptor's bits */
	uint32 index_top = input_bits - 1U;
	uint64 descriptor;
	std_bool table;

	out->level = 0U;
	if ((base >> params->output_bits) != 0U) {
		out->fault = A64_FSC_ADDRESS_SIZE;
		return;
	}
	for (;;) {
		out->level = level;
		if (A64PhysicalRead64(core, base | (a64_bits(address, index_top, shift) << 3U), &descriptor) != STD_E_OK) {
			out->fault = A64_FSC_EXTERNAL_ON_WALK + level;
			return;
		}
		table = (descriptor & A64_DESC_TABLE) != 0U;
		if (((descriptor & A64_DESC_VALID) == 0U) || (!table && ((level == 3U) || (level < block_level)))) {
			out->fault = A64_FSC_TRANSLATION + level;
			return;
		}
		if (!table || (level == 3U)) {
			break;
		}
		base = descriptor & page_bits;
		if ((base >> params->output_bits) != 0U) {
			out->fault = A64_FSC_ADDRESS_SIZE + level;
			return;
		}
		if ((descriptor & A64_DESC_APTABLE1) != 0U) {
			limits |= A64_DESC_AP2;
		}
		if ((descriptor & A64_DESC_APTABLE0) != 0U) {
			limits |= A64_DESC_AP1;
		}
		if ((descriptor & A64_DESC_UXNTABLE) != 0U) {
			limits |= A64_DESC_UXN;
		}
		if ((descriptor & A64_DESC_PXNTABLE) != 0U) {
			limits |= A64_DESC_PXN;
		}
		index_top = shift - 1U;
		shift -= stride;
		level++;
	}
	out->mask = A64Ones(shift);
	base = descriptor & page_bits & ~out->mask;
	if ((base >> params->output_bits) != 0U) {
		out->fault = A64_FSC_ADDRESS_SIZE + level;
		return;
	}
	if ((descriptor & A64_DESC_AF) == 0U) {
		out->fault = A64_FSC_ACCESS_FLAG + level;
		return;
	}
	out->address = base | (address & out->mask);
	out->global = params->el2 || ((descriptor & A64_DESC_NG) == 0U);
	out->shareability = (uint32)a64_bits(descriptor, 9U, 8U);
	out->attributes = (uint32)(A64SysReg(core, params->el2 ? A64_SYSREG_MAIR_EL2 : A64_SYSREG_MAIR_EL1)
		>> (8U * a64_bits(descriptor, 4U, 2U))) & 0xFFU;
	if ((limits & A64_DESC_AP1) != 0U) {
		descriptor &= ~A64_DESC_AP1;	/* APTable<0> takes EL0's access away */
	}
	a64_stage1_permissions(out, params, descriptor | (limits & ~A64_DESC_AP1));
}

/*
 * AArch64.S1DisabledOutput(): the address itself, as Device-nGnRnE memory
 *     if !IsZero(va<addrtop:PAMax>) then Address size fault, level 0
 */
static inline void a64_stage1_disabled(const TargetCoreType *core, std_bool el2, uint64 address, A64TranslationType *out)
{
	uint32 top_bit = a64_top_bit(core, el2, address);
	uint32 output_bits = a64_physical_address_bits(core, 7U);

	out->disabled = TRUE;
	out->mask = A64Ones(12U);
	out->global = TRUE;
	out->shareability = 2U;
	out->allowed_high = A64_ALLOWED(A64Permission_READ) | A64_ALLOWED(A64Permission_WRITE) | A64_ALLOWED(A64Permission_EXECUTE);
	out->allowed_el0 = out->allowed_high;
	if (a64_bits(address, top_bit, output_bits) != 0U) {
		out->fault = A64_FSC_ADDRESS_SIZE;
		return;
	}
	out->address = address & A64Ones(output_bits);
}

/*
 * AArch64.S1Translate(), without the permission check: el is the level the
 * access is made for. With HCR_EL2.TGE, EL0 has no stage 1.
 */
static inline void a64_translate(TargetCoreType *core, uint32 el, uint64 address, A64TranslationType *out)
{
	static const A64TranslationType nothing = { .fault = A64_FSC_NONE };
	std_bool el2 = (el == 2U);
	std_bool enabled = (A64SysReg(core, el2 ? A64_SYSREG_SCTLR_EL2 : A64_SYSREG_SCTLR_EL1) & A64_SCTLR_M) != 0U;
	A64WalkParametersType params;

	*out = nothing;
	if (!el2 && ((A64SysReg(core, A64_SYSREG_HCR_EL2) & A64_HCR_TGE) != 0U)) {
		enabled = FALSE;
	}
	if (!enabled) {
		a64_stage1_disabled(core, el2, address, out);
		return;
	}
	params = a64_walk_parameters(core, el2, address);
	if (params.out_of_range) {
		out->fault = A64_FSC_TRANSLATION;
		return;
	}
	a64_stage1_walk(core, &params, address, out);
}

/* AArch64.S1HasPermissionsFault(): the fault of this access, or A64_FSC_NONE */
static inline uint32 a64_access_fault(const A64TranslationType *translation, uint32 el, A64PermissionType permission)
{
	uint32 allowed = (el == 0U) ? translation->allowed_el0 : translation->allowed_high;

	if (translation->fault != A64_FSC_NONE) {
		return translation->fault;
	}
	if (permission == A64Permission_MAINTENANCE) {
		if (el != 0U) {
			return A64_FSC_NONE;
		}
		permission = A64Permission_READ;
	}
	if ((allowed & A64_ALLOWED(permission)) != 0U) {
		return A64_FSC_NONE;
	}
	return A64_FSC_PERMISSION + translation->level;
}

/* Device memory, whose accesses have to be aligned */
static inline std_bool a64_is_device_memory(const A64TranslationType *translation)
{
	return (translation->attributes & 0xF0U) == 0U;
}

/* The abort of a cache maintenance or AT instruction: ISS.CM and ISS.WnR are 1. */
static inline Std_ReturnType a64_maintenance_abort(TargetCoreType *core, uint64 address, uint32 fault_status)
{
	return a64_data_abort(core, address, (1U << 8U) | fault_status, TRUE);
}

/*
 * AArch64.EncodePAR(): of a success ATTR, the address and SH (Outer Shareable
 * for Device and Non-cacheable memory), of a fault FST and F; bit 11 is one.
 */
static inline uint64 a64_encode_par(const A64TranslationType *translation, uint32 fault)
{
	uint32 shareability = translation->shareability;

	if (fault != A64_FSC_NONE) {
		return (1ULL << 11U) | ((uint64)fault << 1U) | 1U;
	}
	if (a64_is_device_memory(translation) || (translation->attributes == 0x44U)) {
		shareability = 2U;
	}
	return ((uint64)translation->attributes << 56U) | (translation->address & A64Ones(48U) & ~A64Ones(12U))
		| (1ULL << 11U) | ((uint64)shareability << 7U);
}

/*
 * AT S1E0R, S1E0W, S1E1R, S1E1W, S1E2R, S1E2W: AArch64.AT(address, stage, el, access)
 * The result goes to PAR_EL1; an abort of the walk itself is taken as one.
 */
static inline Std_ReturnType a64_pseudo_at(TargetCoreType *core, uint32 el, std_bool write, uint64 address)
{
	A64TranslationType translation;
	uint32 fault;

	a64_translate(core, el, address, &translation);
	fault = a64_access_fault(&translation, el, write ? A64Permission_WRITE : A64Permission_READ);
	if ((fault & ~3U) == A64_FSC_EXTERNAL_ON_WALK) {
		return a64_maintenance_abort(core, address, fault);
	}
	A64SysRegWrite(core, A64_SYSREG_PAR_EL1, a64_encode_par(&translation, fault));
	return STD_E_OK;
}

#endif /* ARM_COMMON_A64_PSEUDO_MMU_H */
