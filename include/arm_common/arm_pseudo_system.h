/*
 * Pseudo-code of IT and of the M profile's MRS and MSR for the program
 * status registers (SYSm<7:3> == '00000': APSR, IAPSR, EAPSR, XPSR, IPSR,
 * EPSR, IEPSR). The other special registers of MRS and MSR (stack pointers,
 * PRIMASK, BASEPRI, FAULTMASK, CONTROL) belong to the exception model and
 * are not here.
 */
#ifndef ARM_COMMON_ARM_PSEUDO_SYSTEM_H
#define ARM_COMMON_ARM_PSEUDO_SYSTEM_H

#include "arm_pseudo_dp.h"

#include "arm_pseudo_it.h"
#include "arm_pseudo_apsr.h"

/*
 * MRS, MSR (program status registers)
 */
typedef struct {
	const char *instrName;
	PseudoCodeConditionDataType cond;
	PseudoCodeRegisterDataType Rd;
	uint32 SYSm;	/* 0..7 */
} arm_mrs_input_type;

typedef struct {
	const char *instrName;
	PseudoCodeConditionDataType cond;
	PseudoCodeRegisterDataType Rn;
	uint32 SYSm;	/* 0..7 */
	uint32 mask;	/* mask<1:0> */
} arm_msr_input_type;

/*
 * if ConditionPassed() then
 *     EncodingSpecificOperations();
 *     R[d] = Zeros(32);
 *     case SYSm<7:3> of
 *         when '00000'
 *             if SYSm<0> == '1' then
 *                 R[d]<8:0> = IPSR<8:0>;
 *             if SYSm<1> == '1' then
 *                 R[d]<26:24> = '000';      // EPSR reads as zero
 *                 R[d]<15:10> = '000000';
 *             if SYSm<2> == '0' then
 *                 R[d]<31:27> = APSR<31:27>;
 *                 if HaveDSPExt() then
 *                     R[d]<19:16> = APSR<19:16>;
 */
static inline Std_ReturnType arm_pseudo_mrs_xpsr(TargetCoreType *core, const arm_mrs_input_type *in, arm_dp_output_type *out)
{
	uint32 result;

	if (!ArmDataProcessingBegin(core, in->cond, &in->Rd, out)) {
		return STD_E_OK;
	}
	result = 0U;
	if (ARM_BIT(in->SYSm, 0U)) {
		result |= ArmIPSR(core) & 0x1FFU;
	}
	if (ARM_BIT(in->SYSm, 2U) == 0U) {
		result |= ArmAPSR(core) & ARM_APSR_NZCVQ;
		if (ArmHaveDSPExt(core)) {
			result |= ArmAPSR(core) & ARM_APSR_GE;
		}
	}
	return ArmResultWrite(core, in->Rd.regId, result, out);
}

/*
 * if ConditionPassed() then
 *     EncodingSpecificOperations();
 *     case SYSm<7:3> of
 *         when '00000'
 *             if SYSm<2> == '0' then        // Include APSR
 *                 if mask<0> == '1' then    // GE<3:0> bits
 *                     if !HaveDSPExt() then
 *                         UNPREDICTABLE;
 *                     else
 *                         APSR<19:16> = R[n]<19:16>;
 *                 if mask<1> == '1' then    // N, Z, C, V, Q bits
 *                     APSR<31:27> = R[n]<31:27>;
 * (IPSR and EPSR are not written.)
 */
static inline Std_ReturnType arm_pseudo_msr_xpsr(TargetCoreType *core, const arm_msr_input_type *in, arm_dp_output_type *out)
{
	ARM_NO_REG(out, Rd);
	out->status_flag = ApsrFlags(ArmAPSR(core));
	out->passed = ConditionHolds(in->cond, ArmAPSR(core));
	if (!out->passed) {
		return STD_E_OK;
	}
	if (ARM_BIT(in->SYSm, 2U) != 0U) {
		return STD_E_OK;
	}
	if (ARM_BIT(in->mask, 0U) && !ArmHaveDSPExt(core)) {
		return STD_E_INVALID;
	}
	ArmWriteAPSRFields(core, in->Rn.regData, in->mask);
	return STD_E_OK;
}

#endif /* ARM_COMMON_ARM_PSEUDO_SYSTEM_H */
