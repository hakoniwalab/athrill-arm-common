/*
 * Pseudo-code of the A64 scalar floating-point instructions, and what the
 * SIMD instructions share with them: the check that FP and SIMD are enabled,
 * and the status of the floating-point functions.
 *
 * An UNDEFINED combination of operands comes before that check.
 */
#ifndef ARM_COMMON_A64_PSEUDO_FP_H
#define ARM_COMMON_A64_PSEUDO_FP_H

#include "a64_fp.h"
#include "a64_vector.h"
#include "a64_pseudo_exception.h"

#define A64_CPTR_TFP (1ULL << 10U)
#define A64_ISS_CONDITION 0x1E00000U	/* ConditionSyndrome(): CV = 1, COND = 14 */

/*
 * CheckFPAdvSIMDEnabled64()
 *     if PSTATE.EL IN {EL0, EL1} then
 *         case CPACR_EL1.FPEN of
 *             when 'x0' disabled = TRUE;
 *             when '01' disabled = PSTATE.EL == EL0;
 *             when '11' disabled = FALSE;
 *         if disabled then AArch64.AdvSIMDFPAccessTrap(EL1);
 *     if CPTR_EL2.TFP == '1' then AArch64.AdvSIMDFPAccessTrap(EL2);
 * AArch64.AdvSIMDFPAccessTrap(EL1) goes to EL2 as an Undefined Instruction
 * exception when HCR_EL2.TGE is set.
 */
static inline Std_ReturnType a64_check_fp_enabled(TargetCoreType *core)
{
	uint32 el = A64PSTATE(core).el;
	uint32 fpen = (uint32)(A64SysReg(core, A64_SYSREG_CPACR_EL1) >> 20U) & 3U;

	if ((el < 2U) && (((fpen & 1U) == 0U) || ((fpen == 1U) && (el == 0U)))) {
		if ((A64SysReg(core, A64_SYSREG_HCR_EL2) & A64_HCR_TGE) != 0U) {
			return a64_synchronous_exception(core, 2U, A64_EC_UNKNOWN, 0U, A64PC(core));
		}
		return a64_synchronous_exception(core, 1U, A64_EC_FP_ACCESS, A64_ISS_CONDITION, A64PC(core));
	}
	if ((A64SysReg(core, A64_SYSREG_CPTR_EL2) & A64_CPTR_TFP) != 0U) {
		return a64_synchronous_exception(core, 2U, A64_EC_FP_ACCESS, A64_ISS_CONDITION, A64PC(core));
	}
	return STD_E_OK;
}

/* The status for a64_fp.h: FPCR's control bits, FPSR's exception bits so far */
static inline uint32 A64FPStatus(const TargetCoreType *core)
{
	return ((uint32)A64SysReg(core, A64_SYSREG_FPCR) & A64_FPCR_CONTROL)
		| ((uint32)A64SysReg(core, A64_SYSREG_FPSR) & A64_FPSR_CUMULATIVE);
}

/* FPSR with the exception bits that the functions have set */
static inline void A64FPStatusWrite(TargetCoreType *core, uint32 status)
{
	A64SysRegWrite(core, A64_SYSREG_FPSR, A64SysReg(core, A64_SYSREG_FPSR) | (status & A64_FPSR_CUMULATIVE));
}

/* if sat then FPSR.QC = '1'; */
static inline void A64SaturatedWrite(TargetCoreType *core, std_bool saturated)
{
	if (saturated) {
		A64SysRegWrite(core, A64_SYSREG_FPSR, A64SysReg(core, A64_SYSREG_FPSR) | A64_FPSR_QC);
	}
}

/* V[n, N] of a scalar */
static inline uint64 A64VScalar(const TargetCoreType *core, uint32 n, uint32 N)
{
	return A64V(core, n).part[0] & A64Ones(N);
}

/* V[d, N] = value: the rest of the register becomes zero */
static inline void A64VScalarWrite(TargetCoreType *core, uint32 d, uint64 value)
{
	A64VWrite(core, d, A64VectorScalar(value));
}

/* The operations on two values (and the destination's old one) */
typedef enum {
	A64FPOp_ADD = 0,
	A64FPOp_SUB,
	A64FPOp_MUL,
	A64FPOp_NMUL,
	A64FPOp_MULX,
	A64FPOp_DIV,
	A64FPOp_MAX,
	A64FPOp_MIN,
	A64FPOp_MAXNM,
	A64FPOp_MINNM,
	A64FPOp_MLA,
	A64FPOp_MLS,
	A64FPOp_ABD,
	A64FPOp_RECPS,
	A64FPOp_RSQRTS,
	A64FPOp_CMEQ,
	A64FPOp_CMGE,
	A64FPOp_CMGT,
	A64FPOp_ACGE,
	A64FPOp_ACGT,
} A64FPOp;

/* FPAbs(op) */
static inline uint64 A64FPAbs(uint64 op, uint32 N)
{
	return op & A64Ones(N - 1U);
}

/* FPCompareGE(op1, op2, fpcr), and with or_equal FALSE FPCompareGT(): NZCV.C, and not .V (a NaN) */
static inline std_bool A64FPIsGreater(uint64 op1, uint64 op2, std_bool or_equal, uint32 N, uint32 *status)
{
	uint32 nzcv = FPCompare(op1, op2, TRUE, N, status);

	return (nzcv == 0x2U) || (or_equal && (nzcv == 0x6U));
}

/* The result of op on element1 (a), element2 (b) and the destination's element (d) */
static inline uint64 A64FPOperation(A64FPOp op, uint64 a, uint64 b, uint64 d, uint32 N, uint32 *status)
{
	uint64 ones = A64Ones(N);

	switch (op) {
	case A64FPOp_ADD:
		return A64FPAdd(a, b, N, status);
	case A64FPOp_SUB:
		return A64FPSub(a, b, N, status);
	case A64FPOp_MUL:
		return A64FPMul(a, b, N, status);
	case A64FPOp_NMUL:
		return FPNeg(A64FPMul(a, b, N, status), N);
	case A64FPOp_MULX:
		return FPMulX(a, b, N, status);
	case A64FPOp_DIV:
		return A64FPDiv(a, b, N, status);
	case A64FPOp_MAX:
		return ArmFPMaxMin(a, b, TRUE, N, status);
	case A64FPOp_MIN:
		return ArmFPMaxMin(a, b, FALSE, N, status);
	case A64FPOp_MAXNM:
		return FPMaxNum(a, b, N, status);
	case A64FPOp_MINNM:
		return FPMinNum(a, b, N, status);
	case A64FPOp_MLA:
		return A64FPMulAdd(d, a, b, N, status);
	case A64FPOp_MLS:
		return A64FPMulAdd(d, FPNeg(a, N), b, N, status);
	case A64FPOp_ABD:
		return A64FPAbs(A64FPSub(a, b, N, status), N);
	case A64FPOp_RECPS:
		return FPRecipStepFused(a, b, N, status);
	case A64FPOp_RSQRTS:
		return FPRSqrtStepFused(a, b, N, status);
	case A64FPOp_CMEQ:
		return (FPCompare(a, b, FALSE, N, status) == 0x6U) ? ones : 0U;
	case A64FPOp_CMGE:
		return A64FPIsGreater(a, b, TRUE, N, status) ? ones : 0U;
	case A64FPOp_CMGT:
		return A64FPIsGreater(a, b, FALSE, N, status) ? ones : 0U;
	case A64FPOp_ACGE:
		return A64FPIsGreater(A64FPAbs(a, N), A64FPAbs(b, N), TRUE, N, status) ? ones : 0U;
	default:
		return A64FPIsGreater(A64FPAbs(a, N), A64FPAbs(b, N), FALSE, N, status) ? ones : 0U;
	}
}

/* The operations on one value */
typedef enum {
	A64FPUnaryOp_MOV = 0,
	A64FPUnaryOp_ABS,
	A64FPUnaryOp_NEG,
	A64FPUnaryOp_SQRT,
	A64FPUnaryOp_RINT,	/* FPRoundInt(op, fpcr, rounding, FALSE) */
	A64FPUnaryOp_RINTX,	/* FPRoundInt(op, fpcr, rounding, TRUE) */
	A64FPUnaryOp_RECPE,
	A64FPUnaryOp_RSQRTE,
	A64FPUnaryOp_RECPX,
	A64FPUnaryOp_URECPE,	/* on 32-bit integers */
	A64FPUnaryOp_URSQRTE,
} A64FPUnaryOp;

static inline uint64 A64FPUnaryOperation(A64FPUnaryOp op, uint64 a, uint32 rounding, uint32 N, uint32 *status)
{
	switch (op) {
	case A64FPUnaryOp_MOV:
		return a;
	case A64FPUnaryOp_ABS:
		return A64FPAbs(a, N);
	case A64FPUnaryOp_NEG:
		return FPNeg(a, N);
	case A64FPUnaryOp_SQRT:
		return A64FPSqrt(a, N, status);
	case A64FPUnaryOp_RINT:
		return FPRoundInt(a, N, A64FPRoundingMode(rounding, *status), FALSE, status);
	case A64FPUnaryOp_RINTX:
		return FPRoundInt(a, N, A64FPRoundingMode(rounding, *status), TRUE, status);
	case A64FPUnaryOp_RECPE:
		return FPRecipEstimate(a, N, status);
	case A64FPUnaryOp_RSQRTE:
		return FPRSqrtEstimate(a, N, status);
	case A64FPUnaryOp_RECPX:
		return FPRecpX(a, N, status);
	case A64FPUnaryOp_URECPE:
		return UnsignedRecipEstimate((uint32)a);
	default:
		return UnsignedRSqrtEstimate((uint32)a);
	}
}

typedef struct {
	A64FPOp op;
	uint32 fltsize;		/* 32 or 64 */
	uint32 d;
	uint32 n;
	uint32 m;
} a64_fp_binary_input_type;

/*
 * FMUL, FNMUL, FDIV, FADD, FSUB, FMAX, FMIN, FMAXNM, FMINNM (scalar)
 *     CheckFPAdvSIMDEnabled64();
 *     V[d, fltsize] = op(V[n, fltsize], V[m, fltsize], FPCR);
 */
static inline Std_ReturnType a64_pseudo_fp_binary(TargetCoreType *core, const a64_fp_binary_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	uint32 status;
	uint64 result;

	if (err != STD_E_OK) {
		return err;
	}
	status = A64FPStatus(core);
	result = A64FPOperation(in->op, A64VScalar(core, in->n, in->fltsize), A64VScalar(core, in->m, in->fltsize), 0U,
		in->fltsize, &status);
	A64FPStatusWrite(core, status);
	A64VScalarWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	uint32 fltsize;
	std_bool negate_a;
	std_bool negate_n;
	uint32 d;
	uint32 n;
	uint32 m;
	uint32 a;
} a64_fp_muladd_input_type;

/*
 * FMADD, FMSUB, FNMADD, FNMSUB
 *     if opa_neg then operanda = FPNeg(operanda);
 *     if op1_neg then operand1 = FPNeg(operand1);
 *     V[d, fltsize] = FPMulAdd(operanda, operand1, operand2, FPCR);
 */
static inline Std_ReturnType a64_pseudo_fp_muladd(TargetCoreType *core, const a64_fp_muladd_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	uint64 addend = A64VScalar(core, in->a, in->fltsize);
	uint64 operand1 = A64VScalar(core, in->n, in->fltsize);
	uint32 status;
	uint64 result;

	if (err != STD_E_OK) {
		return err;
	}
	if (in->negate_a) {
		addend = FPNeg(addend, in->fltsize);
	}
	if (in->negate_n) {
		operand1 = FPNeg(operand1, in->fltsize);
	}
	status = A64FPStatus(core);
	result = A64FPMulAdd(addend, operand1, A64VScalar(core, in->m, in->fltsize), in->fltsize, &status);
	A64FPStatusWrite(core, status);
	A64VScalarWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	A64FPUnaryOp op;
	uint32 rounding;	/* FPRounding, or A64_ROUNDING_CURRENT */
	uint32 fltsize;
	uint32 d;
	uint32 n;
} a64_fp_unary_input_type;

/* FMOV (register), FABS, FNEG, FSQRT, FRINT<r> (scalar): V[d, fltsize] = op(V[n, fltsize]); */
static inline Std_ReturnType a64_pseudo_fp_unary(TargetCoreType *core, const a64_fp_unary_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	uint32 status;
	uint64 result;

	if (err != STD_E_OK) {
		return err;
	}
	status = A64FPStatus(core);
	result = A64FPUnaryOperation(in->op, A64VScalar(core, in->n, in->fltsize), in->rounding, in->fltsize, &status);
	A64FPStatusWrite(core, status);
	A64VScalarWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	uint32 srcsize;
	uint32 dstsize;
	uint32 d;
	uint32 n;
} a64_fp_precision_input_type;

/* FCVT: V[d, dstsize] = FPConvert(V[n, srcsize], FPCR, dstsize); */
static inline Std_ReturnType a64_pseudo_fcvt(TargetCoreType *core, const a64_fp_precision_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	uint32 status;
	uint64 result;

	if (err != STD_E_OK) {
		return err;
	}
	status = A64FPStatus(core);
	result = FPConvert(A64VScalar(core, in->n, in->srcsize), in->srcsize, in->dstsize, &status);
	A64FPStatusWrite(core, status);
	A64VScalarWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	uint32 intsize;
	uint32 fltsize;
	std_bool is_unsigned;
	uint32 rounding;
	uint32 fraction_bits;
	uint32 d;
	uint32 n;
} a64_fp_integer_input_type;

/*
 * FCVT<r>S, FCVT<r>U to a general register, FCVTZS and FCVTZU also with fraction bits
 *     if sf == '0' && scale<5> == '0' then UNDEFINED;    // more fraction bits than bits
 *     X[d, intsize] = FPToFixed(V[n, fltsize], fracbits, unsigned, FPCR, rounding, intsize);
 */
static inline Std_ReturnType a64_pseudo_fp_to_integer(TargetCoreType *core, const a64_fp_integer_input_type *in)
{
	Std_ReturnType err;
	uint32 status;
	uint64 result;

	if (in->fraction_bits > in->intsize) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	status = A64FPStatus(core);
	result = A64FPToFixed(A64VScalar(core, in->n, in->fltsize), in->fltsize, in->intsize, in->fraction_bits,
		in->is_unsigned, A64FPRoundingMode(in->rounding, status), &status);
	A64FPStatusWrite(core, status);
	A64XZRWrite(core, in->d, in->intsize, result);
	return STD_E_OK;
}

/*
 * SCVTF, UCVTF from a general register
 *     V[d, fltsize] = FixedToFP(X[n, intsize], fracbits, unsigned, FPCR, FPRoundingMode(FPCR), fltsize);
 */
static inline Std_ReturnType a64_pseudo_integer_to_fp(TargetCoreType *core, const a64_fp_integer_input_type *in)
{
	Std_ReturnType err;
	uint32 status;
	uint64 result;

	if (in->fraction_bits > in->intsize) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	status = A64FPStatus(core);
	result = A64FixedToFP(A64XZR(core, in->n, in->intsize), in->intsize, in->fltsize, in->fraction_bits, in->is_unsigned,
		&status);
	A64FPStatusWrite(core, status);
	A64VScalarWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	uint32 size;		/* 32 or 64 */
	uint32 part;		/* 1: the upper half of the SIMD&FP register */
	uint32 d;
	uint32 n;
} a64_fp_transfer_input_type;

/* FMOV to a general register: X[d, size] = V[n, size], or Vpart[n, 1, 64] */
static inline Std_ReturnType a64_pseudo_fmov_to_general(TargetCoreType *core, const a64_fp_transfer_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);

	if (err != STD_E_OK) {
		return err;
	}
	A64XZRWrite(core, in->d, in->size, A64V(core, in->n).part[in->part]);
	return STD_E_OK;
}

/* FMOV from a general register: V[d, size] = X[n, size]; or Vpart[d, 1, 64], with the lower half as it was */
static inline Std_ReturnType a64_pseudo_fmov_from_general(TargetCoreType *core, const a64_fp_transfer_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	A64VectorType result = A64VectorZero();

	if (err != STD_E_OK) {
		return err;
	}
	if (in->part == 1U) {
		result = A64V(core, in->d);
	}
	result.part[in->part] = A64XZR(core, in->n, in->size);
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	uint32 fltsize;
	uint32 imm8;
	uint32 d;
} a64_fp_imm_input_type;

/* FMOV (scalar, immediate): V[d, fltsize] = VFPExpandImm(imm8, fltsize); */
static inline Std_ReturnType a64_pseudo_fmov_imm(TargetCoreType *core, const a64_fp_imm_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);

	if (err != STD_E_OK) {
		return err;
	}
	A64VScalarWrite(core, in->d, A64VFPExpandImm(in->imm8, in->fltsize));
	return STD_E_OK;
}

typedef struct {
	uint32 fltsize;
	std_bool signal_all_nans;	/* FCMPE, FCCMPE */
	std_bool with_zero;
	uint32 n;
	uint32 m;
	uint32 cond;			/* 14 (always) for FCMP */
	uint32 nzcv;
} a64_fp_compare_input_type;

/*
 * FCMP, FCMPE, FCCMP, FCCMPE
 *     operand2 = if cmp_with_zero then FPZero('0') else V[m, datasize];
 *     if ConditionHolds(cond) then flags = FPCompare(operand1, operand2, signal_all_nans, FPCR);
 *     PSTATE.<N,Z,C,V> = flags;    // else nzcv
 */
static inline Std_ReturnType a64_pseudo_fp_compare(TargetCoreType *core, const a64_fp_compare_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	A64FlagsType flags = A64Flags(core);
	uint64 operand2 = in->with_zero ? 0U : A64VScalar(core, in->m, in->fltsize);
	uint32 nzcv = in->nzcv;
	uint32 status;

	if (err != STD_E_OK) {
		return err;
	}
	if (A64ConditionHolds(in->cond, &flags)) {
		status = A64FPStatus(core);
		nzcv = FPCompare(A64VScalar(core, in->n, in->fltsize), operand2, in->signal_all_nans, in->fltsize, &status);
		A64FPStatusWrite(core, status);
	}
	flags.n = (uint8)((nzcv >> 3U) & 1U);
	flags.z = (uint8)((nzcv >> 2U) & 1U);
	flags.c = (uint8)((nzcv >> 1U) & 1U);
	flags.v = (uint8)(nzcv & 1U);
	A64FlagsWrite(core, flags);
	return STD_E_OK;
}

typedef struct {
	uint32 fltsize;
	uint32 d;
	uint32 n;
	uint32 m;
	uint32 cond;
} a64_fp_select_input_type;

/* FCSEL: V[d, fltsize] = if ConditionHolds(cond) then V[n, fltsize] else V[m, fltsize]; */
static inline Std_ReturnType a64_pseudo_fcsel(TargetCoreType *core, const a64_fp_select_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	A64FlagsType flags = A64Flags(core);
	uint32 source = A64ConditionHolds(in->cond, &flags) ? in->n : in->m;

	if (err != STD_E_OK) {
		return err;
	}
	A64VScalarWrite(core, in->d, A64VScalar(core, source, in->fltsize));
	return STD_E_OK;
}

#endif /* ARM_COMMON_A64_PSEUDO_FP_H */
