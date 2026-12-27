#ifndef ARM_COMMON_ARM_PSEUDO_APSR_H
#define ARM_COMMON_ARM_PSEUDO_APSR_H

#include "arm_profile.h"

#define ARM_APSR_NZCVQ	(ARM_APSR_N | ARM_APSR_Z | ARM_APSR_C | ARM_APSR_V | ARM_APSR_Q)

static inline void ArmWriteAPSRFields(TargetCoreType *core, uint32 value, uint32 mask)
{
	uint32 fields = 0U;

	if (ARM_BIT(mask, 0U)) {
		fields |= ARM_APSR_GE;
	}
	if (ARM_BIT(mask, 1U)) {
		fields |= ARM_APSR_NZCVQ;
	}
	ArmAPSRWrite(core, (ArmAPSR(core) & ~fields) | (value & fields));
}

#endif /* ARM_COMMON_ARM_PSEUDO_APSR_H */
