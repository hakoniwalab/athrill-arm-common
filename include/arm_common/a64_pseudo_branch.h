/*
 * Pseudo-code of the A64 branch instructions.
 */
#ifndef ARM_COMMON_A64_PSEUDO_BRANCH_H
#define ARM_COMMON_A64_PSEUDO_BRANCH_H

#include "a64_profile.h"

typedef struct {
	uint64 offset;		/* sign-extended */
} a64_b_input_type;

/* B: BranchTo(PC64[] + offset); */
static inline Std_ReturnType a64_pseudo_b(TargetCoreType *core, const a64_b_input_type *in)
{
	A64BranchTo(core, A64PC(core) + in->offset);
	return STD_E_OK;
}

/* BL: X[30, 64] = PC64[] + 4; BranchTo(PC64[] + offset); */
static inline Std_ReturnType a64_pseudo_bl(TargetCoreType *core, const a64_b_input_type *in)
{
	A64XWrite(core, A64_REG_LR, A64PC(core) + 4U);
	A64BranchTo(core, A64PC(core) + in->offset);
	return STD_E_OK;
}

typedef struct {
	uint32 cond;
	uint64 offset;
} a64_bcond_input_type;

/* B.cond: if ConditionHolds(cond) then BranchTo(PC64[] + offset); */
static inline Std_ReturnType a64_pseudo_bcond(TargetCoreType *core, const a64_bcond_input_type *in)
{
	A64FlagsType flags = A64Flags(core);

	if (A64ConditionHolds(in->cond, &flags)) {
		A64BranchTo(core, A64PC(core) + in->offset);
	}
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 t;
	uint64 offset;
	std_bool iszero;	/* CBZ; FALSE: CBNZ */
} a64_cb_input_type;

/* CBZ, CBNZ: if IsZero(X[t, datasize]) == iszero then BranchTo(PC64[] + offset); */
static inline Std_ReturnType a64_pseudo_cb(TargetCoreType *core, const a64_cb_input_type *in)
{
	std_bool zero = (A64XZR(core, in->t, in->datasize) == 0U);

	if (zero == in->iszero) {
		A64BranchTo(core, A64PC(core) + in->offset);
	}
	return STD_E_OK;
}

typedef struct {
	uint32 t;
	uint32 bit_pos;		/* UInt(b5:b40) */
	uint64 offset;
	uint32 bit_val;		/* 0: TBZ, 1: TBNZ */
} a64_tb_input_type;

/* TBZ, TBNZ: if X[t, datasize]<bit_pos> == bit_val then BranchTo(PC64[] + offset); */
static inline Std_ReturnType a64_pseudo_tb(TargetCoreType *core, const a64_tb_input_type *in)
{
	if (((A64XZR(core, in->t, 64U) >> in->bit_pos) & 1U) == in->bit_val) {
		A64BranchTo(core, A64PC(core) + in->offset);
	}
	return STD_E_OK;
}

typedef struct {
	uint32 n;
} a64_br_input_type;

/* BR, RET: BranchTo(X[n, 64]); */
static inline Std_ReturnType a64_pseudo_br(TargetCoreType *core, const a64_br_input_type *in)
{
	A64BranchTo(core, A64XZR(core, in->n, 64U));
	return STD_E_OK;
}

/* BLR: target = X[n, 64]; X[30, 64] = PC64[] + 4; BranchTo(target); */
static inline Std_ReturnType a64_pseudo_blr(TargetCoreType *core, const a64_br_input_type *in)
{
	uint64 target = A64XZR(core, in->n, 64U);

	A64XWrite(core, A64_REG_LR, A64PC(core) + 4U);
	A64BranchTo(core, target);
	return STD_E_OK;
}

#endif /* ARM_COMMON_A64_PSEUDO_BRANCH_H */
