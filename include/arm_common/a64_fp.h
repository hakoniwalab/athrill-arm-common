/*
 * The floating-point functions that A64 has beyond arm_fp.h: conversions to
 * and from 64-bit integers, FMULX, the estimates and their steps. As there,
 * they compute in integer arithmetic, and N is the format's width.
 *
 * status is FPCR's control bits (AHP, DN, FZ, RMode, which have the places
 * of FPSCR's) together with FPSR's cumulative exception bits. The arithmetic
 * takes the host's result where arm_fp_host.h guarantees the same one.
 */
#ifndef ARM_COMMON_A64_FP_H
#define ARM_COMMON_A64_FP_H

#include "arm_fp.h"
#include "arm_fp_host.h"
#include "a64_helpers.h"

#define A64_FPCR_CONTROL 0x07C00000U	/* AHP, DN, FZ, RMode */
#define A64_FPSR_CUMULATIVE 0x9FU	/* IDC, IXC, UFC, OFC, DZC, IOC */
#define A64_FPSR_QC (1U << 27U)

/* FPRounding, and the rounding mode of FPCR */
#define A64_ROUNDING_CURRENT 5U

static inline FPRounding A64FPRoundingMode(uint32 rounding, uint32 status)
{
	return (rounding == A64_ROUNDING_CURRENT) ? ArmFPSCRRounding(status) : (FPRounding)rounding;
}

/* An operation of the host, or FALSE: the pseudo-code has to compute it */
static inline bool A64FPHost(ArmFPOp op, uint64 d, uint64 n, uint64 m, uint32 N, uint32 *status, uint64 *result)
{
	return ArmFPHostOperation((uint32)op, d, n, m, N, status, result);
}

/* FPAdd(op1, op2, fpcr) */
static inline uint64 A64FPAdd(uint64 op1, uint64 op2, uint32 N, uint32 *status)
{
	uint64 result;

	if (A64FPHost(ArmFPOp_VADD, 0U, op1, op2, N, status, &result)) {
		return result;
	}
	return FPAdd(op1, op2, N, status);
}

/* FPSub(op1, op2, fpcr) */
static inline uint64 A64FPSub(uint64 op1, uint64 op2, uint32 N, uint32 *status)
{
	uint64 result;

	if (A64FPHost(ArmFPOp_VSUB, 0U, op1, op2, N, status, &result)) {
		return result;
	}
	return FPSub(op1, op2, N, status);
}

/* FPMul(op1, op2, fpcr) */
static inline uint64 A64FPMul(uint64 op1, uint64 op2, uint32 N, uint32 *status)
{
	uint64 result;

	if (A64FPHost(ArmFPOp_VMUL, 0U, op1, op2, N, status, &result)) {
		return result;
	}
	return FPMul(op1, op2, N, status);
}

/* FPDiv(op1, op2, fpcr) */
static inline uint64 A64FPDiv(uint64 op1, uint64 op2, uint32 N, uint32 *status)
{
	uint64 result;

	if (A64FPHost(ArmFPOp_VDIV, 0U, op1, op2, N, status, &result)) {
		return result;
	}
	return FPDiv(op1, op2, N, status);
}

/* FPSqrt(operand, fpcr) */
static inline uint64 A64FPSqrt(uint64 operand, uint32 N, uint32 *status)
{
	uint64 result;

	if (ArmFPHostOperation(ARM_FP_HOST_SQRT, 0U, 0U, operand, N, status, &result)) {
		return result;
	}
	return FPSqrt(operand, N, status);
}

/*
 * The double-precision fused multiply-add of the host. Whether it is exact
 * is not known, so it needs IXC to be set already, and it declines what
 * arm_fp_host.h declines.
 */
static inline bool A64FPHostMulAdd64(uint64 addend, uint64 op1, uint64 op2, uint32 status, uint64 *result)
{
	if (((status & ARM_FPSCR_IXC) == 0U) || (ArmFPSCRRounding(status) != FPRounding_TIEEVEN)) {
		return FALSE;
	}
	if (!ArmFPHostOperand(addend, 64U) || !ArmFPHostOperand(op1, 64U) || !ArmFPHostOperand(op2, 64U)) {
		return FALSE;
	}
	*result = ArmFPHost64_bits(fma(ArmFPHost64_value(op1), ArmFPHost64_value(op2), ArmFPHost64_value(addend)));
	return ArmFPHostResult(*result, 64U, 2U, FALSE);
}

/* FPMulAdd(addend, op1, op2, fpcr) */
static inline uint64 A64FPMulAdd(uint64 addend, uint64 op1, uint64 op2, uint32 N, uint32 *status)
{
	uint64 result;

	if (N == 64U) {
		if (A64FPHostMulAdd64(addend, op1, op2, *status, &result)) {
			return result;
		}
	}
	else if (A64FPHost(ArmFPOp_VFMA, addend, op1, op2, N, status, &result)) {
		return result;
	}
	return FPMulAdd(addend, op1, op2, N, status);
}

/* A power of two, or 1.5: sign : exponent : fraction */
static inline uint64 A64FPConstant(bool sign, uint32 exponent_above_bias, uint64 top_fraction_bit, uint32 N)
{
	uint64 bias = ArmFPOnes(ArmFPExpBits(N) - 1U);

	return FPZero(sign, N) | ((bias + exponent_above_bias) << ArmFPFracBits(N))
		| (top_fraction_bit << (ArmFPFracBits(N) - 1U));
}

/* FPTwo(sign, N) */
static inline uint64 FPTwo(bool sign, uint32 N)
{
	return A64FPConstant(sign, 1U, 0U, N);
}

/* FPOnePointFive(sign, N) */
static inline uint64 FPOnePointFive(bool sign, uint32 N)
{
	return A64FPConstant(sign, 0U, 1U, N);
}

/* An infinity times a zero */
static inline bool A64FPInfTimesZero(uint64 op1, uint64 op2, uint32 N, uint32 *status)
{
	FPType type1 = FPUnpack(op1, N, status).type;
	FPType type2 = FPUnpack(op2, N, status).type;

	return ((type1 == FPType_Infinity) && (type2 == FPType_Zero))
		|| ((type1 == FPType_Zero) && (type2 == FPType_Infinity));
}

/*
 * FPMulX(op1, op2, fpcr): FPMul, but
 *     if (inf1 && zero2) || (zero1 && inf2) then result = FPTwo(sign1 EOR sign2);
 */
static inline uint64 FPMulX(uint64 op1, uint64 op2, uint32 N, uint32 *status)
{
	if (A64FPInfTimesZero(op1, op2, N, status)) {
		return FPTwo((((op1 ^ op2) >> (N - 1U)) & 1U) != 0U, N);
	}
	return A64FPMul(op1, op2, N, status);
}

/*
 * FPRecipStepFused(op1, op2): 2.0 - op1 * op2, rounded once
 *     op1 = FPNeg(op1);
 *     (done, result) = FPProcessNaNs(type1, type2, op1, op2, fpcr);
 *     if !done then
 *         if (inf1 && zero2) || (zero1 && inf2) then result = FPTwo('0');
 *         elsif inf1 || inf2 then result = FPInfinity(sign1 EOR sign2);
 *         else result = FPRound(2.0 + (value1 * value2), fpcr);    // zero: by the rounding mode
 * With the NaNs and the invalid product taken out, that is FPMulAdd() of 2.0.
 */
static inline uint64 FPRecipStepFused(uint64 op1, uint64 op2, uint32 N, uint32 *status)
{
	uint64 negated = FPNeg(op1, N);

	if (A64FPInfTimesZero(negated, op2, N, status)) {
		return FPTwo(FALSE, N);
	}
	return A64FPMulAdd(FPTwo(FALSE, N), negated, op2, N, status);
}

/*
 * FPRSqrtStepFused(op1, op2): (3.0 - op1 * op2) / 2.0, rounded once
 *     as FPRecipStepFused(), with FPOnePointFive('0') for the invalid product and
 *         result = FPRound((3.0 + (value1 * value2)) / 2.0, fpcr);
 */
static inline uint64 FPRSqrtStepFused(uint64 op1, uint64 op2, uint32 N, uint32 *status)
{
	uint64 negated = FPNeg(op1, N);
	ArmFPValue v1 = FPUnpack(negated, N, status);
	ArmFPValue v2 = FPUnpack(op2, N, status);
	bool product_sign = v1.sign != v2.sign;
	uint64 result;
	bool sign;
	ArmU128 mant;
	sint32 exp;

	if (FPProcessNaNs(v1.type, v2.type, negated, op2, N, status, &result)) {
		return result;
	}
	if (A64FPInfTimesZero(negated, op2, N, status)) {
		return FPOnePointFive(FALSE, N);
	}
	if ((v1.type == FPType_Infinity) || (v2.type == FPType_Infinity)) {
		return FPInfinity(product_sign, N);
	}
	if ((v1.type == FPType_Zero) || (v2.type == FPType_Zero)) {
		return FPOnePointFive(FALSE, N);
	}
	if (!ArmFPAddExact(FALSE, ArmU128Make(0U, 3U), 0, product_sign, ArmU128Mul64(v1.mant, v2.mant), v1.exp + v2.exp,
		&sign, &mant, &exp)) {
		return ArmFPZeroSum(N, *status);
	}
	return FPRound(sign, mant, exp - 1, N, status);
}

/*
 * RecipEstimate(a), 256 <= a < 512, the estimate of 1/a
 *     a = a*2+1;    // round to nearest
 *     b = (2 ^ 19) DIV a;
 *     r = (b+1) DIV 2;
 */
static inline uint32 RecipEstimate(uint32 a)
{
	uint32 b = (1U << 19U) / ((a * 2U) + 1U);

	return (b + 1U) / 2U;
}

/*
 * RecipSqrtEstimate(a), 128 <= a < 512
 *     if a < 256 then a = a*2+1; else a = (a >> 1) << 1; a = (a+1)*2;
 *     b = 512;
 *     while a*(b+1)*(b+1) < 2^28 do b = b+1;
 *     r = (b+1) DIV 2;
 */
static inline uint32 RecipSqrtEstimate(uint32 a)
{
	uint32 b = 512U;

	if (a < 256U) {
		a = (a * 2U) + 1U;
	}
	else {
		a = (((a >> 1U) << 1U) + 1U) * 2U;
	}
	while (((uint64)a * (b + 1U) * (b + 1U)) < (1ULL << 28U)) {
		b++;
	}
	return (b + 1U) / 2U;
}

/* The operand's fraction as fraction<51:0>, and its exponent field */
static inline uint64 A64FPEstimateFraction(uint64 operand, uint32 N, sint32 *exp)
{
	uint32 F = ArmFPFracBits(N);

	*exp = (sint32)((operand >> F) & ArmFPOnes(ArmFPExpBits(N)));
	return (operand & ArmFPOnes(F)) << (52U - F);
}

/*
 * FPRecipEstimate(operand, fpcr)
 *     if NaN then FPProcessNaN(); elsif infinity then FPZero(sign);
 *     elsif zero then result = FPInfinity(sign); FPProcessException(FPExc_DivideByZero, fpcr);
 *     elsif Abs(value) < 2.0^-128 (N == 64: 2.0^-1024) then
 *         case FPRoundingMode(fpcr) of
 *             when FPRounding_TIEEVEN overflow_to_inf = TRUE;
 *             when FPRounding_POSINF  overflow_to_inf = (sign == '0');
 *             when FPRounding_NEGINF  overflow_to_inf = (sign == '1');
 *             when FPRounding_ZERO    overflow_to_inf = FALSE;
 *         result = if overflow_to_inf then FPInfinity(sign) else FPMaxNormal(sign);
 *         FPProcessException(FPExc_Overflow, fpcr); FPProcessException(FPExc_Inexact, fpcr);
 *     elsif fpcr.FZ == '1' && Abs(value) >= 2.0^126 (N == 64: 2.0^1022) then
 *         result = FPZero(sign); FPSR.UFC = '1';
 *     else
 *         if exp == 0 then    // a denormal
 *             if fraction<51> == '0' then exp = -1; fraction = fraction<49:0>:'00';
 *             else fraction = fraction<50:0>:'0';
 *         scaled = UInt('1':fraction<51:44>);
 *         result_exp = 253 - exp (N == 64: 2045 - exp);
 *         fraction = RecipEstimate(scaled)<7:0>:Zeros(44);
 *         if result_exp == 0 then fraction = '1':fraction<51:1>;
 *         elsif result_exp == -1 then fraction = '01':fraction<51:2>; result_exp = 0;
 *         result = sign:result_exp:fraction<51:52-F>;
 */
static inline uint64 FPRecipEstimate(uint64 operand, uint32 N, uint32 *status)
{
	ArmFPValue v = FPUnpack(operand, N, status);
	uint32 F = ArmFPFracBits(N);
	sint32 bias = (sint32)ArmFPOnes(ArmFPExpBits(N) - 1U);
	FPRounding rounding = ArmFPSCRRounding(*status);
	uint64 fraction;
	bool overflow_to_inf;
	sint32 magnitude;
	sint32 exp;

	if (ArmFPIsNaN(v.type)) {
		return FPProcessNaN(v.type, operand, N, status);
	}
	if (v.type == FPType_Infinity) {
		return FPZero(v.sign, N);
	}
	if (v.type == FPType_Zero) {
		FPProcessException(ARM_FPSCR_DZC, status);
		return FPInfinity(v.sign, N);
	}
	magnitude = v.exp + (sint32)ArmMsb64(v.mant);
	if (magnitude < -(bias + 1)) {
		overflow_to_inf = (rounding == FPRounding_TIEEVEN) || (rounding == (v.sign ? FPRounding_NEGINF : FPRounding_POSINF));
		FPProcessException(ARM_FPSCR_OFC | ARM_FPSCR_IXC, status);
		return overflow_to_inf ? FPInfinity(v.sign, N) : FPMaxNormal(v.sign, N);
	}
	if (((*status & ARM_FPSCR_FZ) != 0U) && (magnitude >= (bias - 1))) {
		FPProcessException(ARM_FPSCR_UFC, status);
		return FPZero(v.sign, N);
	}
	fraction = A64FPEstimateFraction(operand, N, &exp);
	if (exp == 0) {
		if ((fraction >> 51U) == 0U) {
			exp = -1;
			fraction <<= 1U;
		}
		fraction = (fraction << 1U) & A64Ones(52U);
	}
	fraction = (uint64)(RecipEstimate(256U | (uint32)(fraction >> 44U)) & 0xFFU) << 44U;
	exp = ((2 * bias) - 1) - exp;
	if (exp == 0) {
		fraction = (1ULL << 51U) | (fraction >> 1U);
	}
	else if (exp == -1) {
		fraction = (1ULL << 50U) | (fraction >> 2U);
		exp = 0;
	}
	return FPZero(v.sign, N) | ((uint64)exp << F) | (fraction >> (52U - F));
}

/*
 * FPRSqrtEstimate(operand, fpcr)
 *     if NaN then FPProcessNaN();
 *     elsif zero then result = FPInfinity(sign); FPProcessException(FPExc_DivideByZero, fpcr);
 *     elsif sign == '1' then result = FPDefaultNaN(); FPProcessException(FPExc_InvalidOp, fpcr);
 *     elsif infinity then result = FPZero('0');
 *     else
 *         if exp == 0 then
 *             while fraction<51> == '0' do fraction = fraction<50:0>:'0'; exp = exp - 1;
 *             fraction = fraction<50:0>:'0';
 *         if exp<0> == '0' then scaled = UInt('1':fraction<51:44>); else scaled = UInt('01':fraction<51:45>);
 *         result_exp = (380 - exp) DIV 2 (N == 64: (3068 - exp) DIV 2);
 *         result = '0':result_exp:RecipSqrtEstimate(scaled)<7:0>:Zeros();
 */
static inline uint64 FPRSqrtEstimate(uint64 operand, uint32 N, uint32 *status)
{
	ArmFPValue v = FPUnpack(operand, N, status);
	uint32 F = ArmFPFracBits(N);
	sint32 bias = (sint32)ArmFPOnes(ArmFPExpBits(N) - 1U);
	uint64 fraction;
	uint32 scaled;
	sint32 exp;

	if (ArmFPIsNaN(v.type)) {
		return FPProcessNaN(v.type, operand, N, status);
	}
	if (v.type == FPType_Zero) {
		FPProcessException(ARM_FPSCR_DZC, status);
		return FPInfinity(v.sign, N);
	}
	if (v.sign) {
		FPProcessException(ARM_FPSCR_IOC, status);
		return FPDefaultNaN(N);
	}
	if (v.type == FPType_Infinity) {
		return FPZero(FALSE, N);
	}
	fraction = A64FPEstimateFraction(operand, N, &exp);
	if (exp == 0) {
		while ((fraction >> 51U) == 0U) {
			fraction <<= 1U;
			exp--;
		}
		fraction = (fraction << 1U) & A64Ones(52U);
	}
	if ((exp & 1) == 0) {
		scaled = 256U | (uint32)(fraction >> 44U);
	}
	else {
		scaled = 128U | (uint32)(fraction >> 45U);
	}
	exp = (((3 * bias) - 1) - exp) / 2;
	return ((uint64)exp << F) | ((uint64)(RecipSqrtEstimate(scaled) & 0xFFU) << (F - 8U));
}

/*
 * FPRecpX(op, fpcr): a power of two near 1/op
 *     if NaN then FPProcessNaN();
 *     else
 *         if IsZero(exp) then result = sign:Ones(E-1):'0':Zeros(F);    // zero and denormals
 *         else result = sign:NOT(exp):Zeros(F);
 */
static inline uint64 FPRecpX(uint64 op, uint32 N, uint32 *status)
{
	ArmFPValue v = FPUnpack(op, N, status);
	uint32 F = ArmFPFracBits(N);
	uint64 ones = ArmFPOnes(ArmFPExpBits(N));
	uint64 exp = (op >> F) & ones;

	if (ArmFPIsNaN(v.type)) {
		return FPProcessNaN(v.type, op, N, status);
	}
	exp = (exp == 0U) ? (ones - 1U) : (exp ^ ones);
	return FPZero(v.sign, N) | (exp << F);
}

/*
 * UnsignedRecipEstimate(operand)
 *     if operand<31> == '0' then result = Ones(32);
 *     else result = RecipEstimate(UInt(operand<31:23>))<8:0>:Zeros(23);
 */
static inline uint32 UnsignedRecipEstimate(uint32 operand)
{
	if ((operand >> 31U) == 0U) {
		return 0xFFFFFFFFU;
	}
	return RecipEstimate(operand >> 23U) << 23U;
}

/*
 * UnsignedRSqrtEstimate(operand)
 *     if operand<31:30> == '00' then result = Ones(32);
 *     else result = RecipSqrtEstimate(UInt(operand<31:23>))<8:0>:Zeros(23);
 */
static inline uint32 UnsignedRSqrtEstimate(uint32 operand)
{
	if ((operand >> 30U) == 0U) {
		return 0xFFFFFFFFU;
	}
	return RecipSqrtEstimate(operand >> 23U) << 23U;
}

/*
 * FPConvert(op, fpcr, FPRounding_ODD) of FCVTXN: rounded towards zero, and
 *     if error != 0.0 then int_mant<0> = '1';
 */
static inline uint64 A64FPConvertOdd(uint64 operand, uint32 M, uint32 N, uint32 *status)
{
	uint32 towards_zero = (*status & (A64_FPCR_CONTROL & ~(3U << ARM_FPSCR_BITPOS_RMODE)))
		| ((uint32)FPRounding_ZERO << ARM_FPSCR_BITPOS_RMODE);
	uint64 result = FPConvert(operand, M, N, &towards_zero);

	if ((towards_zero & ARM_FPSCR_IXC) != 0U) {
		result |= 1U;
	}
	*status |= towards_zero & A64_FPSR_CUMULATIVE;
	return result;
}

/*
 * FPToFixed(op, fbits, unsigned, fpcr, rounding, M), as arm_fp.h's but for M
 * up to 64: the integer is a sign and a magnitude, saturated here.
 */
static inline uint64 A64FPToFixed(uint64 op, uint32 N, uint32 M, uint32 fbits, bool is_unsigned, FPRounding rounding,
	uint32 *status)
{
	ArmFPValue v = FPUnpack(op, N, status);
	uint64 magnitude = 0U;
	uint64 limit;
	bool half = FALSE;
	bool rest = FALSE;
	bool fits = TRUE;

	if (ArmFPIsNaN(v.type)) {
		FPProcessException(ARM_FPSCR_IOC, status);
		return 0U;
	}
	if (v.type == FPType_Infinity) {
		fits = FALSE;
	}
	else if (v.type == FPType_Nonzero) {
		fits = ArmFPIntegerPart(v.mant, v.exp + (sint32)fbits, &magnitude, &half, &rest);
		magnitude = fits ? ArmFPRoundMagnitude(magnitude, half, rest, v.sign, rounding) : 0U;
	}
	if (is_unsigned) {
		limit = v.sign ? 0U : A64Ones(M);
	}
	else {
		limit = A64Ones(M - 1U) + (v.sign ? 1U : 0U);
	}
	if (!fits || (magnitude > limit)) {
		FPProcessException(ARM_FPSCR_IOC, status);
		magnitude = limit;
	}
	else if (half || rest) {
		FPProcessException(ARM_FPSCR_IXC, status);
	}
	return (v.sign ? (0U - magnitude) : magnitude) & A64Ones(M);
}

/* FixedToFP(op, fbits, unsigned, fpcr, rounding, N), for M up to 64 */
static inline uint64 A64FixedToFP(uint64 op, uint32 M, uint32 N, uint32 fbits, bool is_unsigned, uint32 *status)
{
	uint64 value = op & A64Ones(M);
	bool sign = !is_unsigned && (((value >> (M - 1U)) & 1U) != 0U);

	if (sign) {
		value = (0U - value) & A64Ones(M);
	}
	if (value == 0U) {
		return FPZero(FALSE, N);
	}
	return FPRound(sign, ArmU128Make(0U, value), -(sint32)fbits, N, status);
}

#endif /* ARM_COMMON_A64_FP_H */
