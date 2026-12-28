/* SWP and SWPB on a single core. The address and source are captured
 * before the read, so a shared source and destination works too. */
#ifndef ARM_COMMON_ARM_PSEUDO_SWAP_H
#define ARM_COMMON_ARM_PSEUDO_SWAP_H

#include "arm_pseudo_ls.h"

typedef struct {
	PseudoCodeConditionDataType cond;
	PseudoCodeRegisterDataType Rn;
	PseudoCodeRegisterDataType Rt;
	PseudoCodeRegisterDataType Rm;
} arm_ls_swap_input_type;

static inline Std_ReturnType ArmSwap(TargetCoreType *core, const arm_ls_swap_input_type *in,
	uint32 size, arm_ls_output_type *out)
{
	uint32 data;
	Std_ReturnType err;

	if (!ArmLoadStoreBegin(core, in->cond, &in->Rt, &in->Rn, out)) {
		return STD_E_OK;
	}
	out->address = in->Rn.regData;
	err = ArmMemU_R(core, out->address, size, &data);
	if (err != STD_E_OK) {
		return err;
	}
	err = ArmMemU_W(core, out->address, size, in->Rm.regData);
	if (err == STD_E_OK) {
		ArmRWrite(core, in->Rt.regId, data);
		out->Rt.regData = data;
	}
	return err;
}

static inline Std_ReturnType arm_pseudo_swp(TargetCoreType *core, const arm_ls_swap_input_type *in,
	arm_ls_output_type *out)
{
	return ArmSwap(core, in, 4U, out);
}

static inline Std_ReturnType arm_pseudo_swpb(TargetCoreType *core, const arm_ls_swap_input_type *in,
	arm_ls_output_type *out)
{
	return ArmSwap(core, in, 1U, out);
}

#endif
