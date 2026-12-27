#ifndef ARM_COMMON_ARM_PSEUDO_IT_H
#define ARM_COMMON_ARM_PSEUDO_IT_H

#include "arm_profile.h"

/*
 * IT
 */
typedef struct {
	const char *instrName;
	uint32 firstcond;
	uint32 mask;
} arm_it_input_type;

/*
 * EncodingSpecificOperations();
 * ITSTATE.IT<7:0> = firstcond:mask;
 *
 * (IT is not conditional. The encoding makes mask == '0000', firstcond ==
 * '1111', firstcond == '1110' with more than one instruction, and IT in an
 * IT block UNPREDICTABLE.)
 */
static inline Std_ReturnType arm_pseudo_it(TargetCoreType *core, const arm_it_input_type *in)
{
	ArmITStateWrite(core, ((in->firstcond & 0xFU) << 4) | (in->mask & 0xFU));
	return STD_E_OK;
}

#endif /* ARM_COMMON_ARM_PSEUDO_IT_H */
