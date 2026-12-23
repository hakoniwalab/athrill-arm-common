/*
 * The elements of the SIMD registers and the integer operations on them.
 * An element of esize bits is in the low bits of a uint64, the rest zero;
 * the functions read no processor state. saturated is set where the
 * pseudo-code sets FPSR.QC, and left alone otherwise.
 */
#ifndef ARM_COMMON_A64_VECTOR_H
#define ARM_COMMON_A64_VECTOR_H

#include "a64_helpers.h"

/* Elem[vector, e, esize] */
static inline uint64 A64Elem(const A64VectorType *vector, uint32 e, uint32 esize)
{
	uint32 bit = e * esize;

	return (vector->part[bit / 64U] >> (bit % 64U)) & A64Ones(esize);
}

/* Elem[vector, e, esize] = value */
static inline void A64ElemWrite(A64VectorType *vector, uint32 e, uint32 esize, uint64 value)
{
	uint32 bit = e * esize;
	uint64 *part = &vector->part[bit / 64U];
	uint64 mask = A64Ones(esize) << (bit % 64U);

	*part = (*part & ~mask) | ((value << (bit % 64U)) & mask);
}

static inline A64VectorType A64VectorZero(void)
{
	A64VectorType vector = { { 0U, 0U } };

	return vector;
}

/* A scalar: the rest of the register is zero */
static inline A64VectorType A64VectorScalar(uint64 value)
{
	A64VectorType vector = { { 0U, 0U } };

	vector.part[0] = value;
	return vector;
}

/* SInt(value<esize-1:0>) */
static inline sint64 A64SInt(uint64 value, uint32 esize)
{
	return (sint64)A64SignExtend(value, esize, 64U);
}

/* Extend(value<esize-1:0>, 64, unsigned) */
static inline uint64 A64Extend(uint64 value, uint32 esize, std_bool is_unsigned)
{
	return is_unsigned ? (value & A64Ones(esize)) : A64SignExtend(value, esize, 64U);
}

/*
 * SatQ(Int(a, unsigned) + Int(b, unsigned), esize, unsigned), and with
 * subtract a - b. The operands are moved to the top of 64 bits, where every
 * size overflows in the same way.
 */
static inline uint64 A64SaturatingAdd(uint64 a, uint64 b, std_bool subtract, uint32 esize, std_bool is_unsigned,
	std_bool *saturated)
{
	uint32 shift = 64U - esize;
	uint64 x = a << shift;
	uint64 y = b << shift;
	uint64 result = subtract ? (x - y) : (x + y);
	uint64 limit;
	std_bool overflow;

	if (is_unsigned) {
		overflow = subtract ? (x < y) : (result < x);
		limit = subtract ? 0U : A64Ones(64U);
	}
	else {
		overflow = ((((x ^ result) & (subtract ? (x ^ y) : ~(x ^ y))) >> 63U) != 0U);
		limit = ((x >> 63U) != 0U) ? (1ULL << 63U) : A64Ones(63U);
	}
	if (overflow) {
		*saturated = TRUE;
		result = limit;
	}
	return result >> shift;
}

/* SUQADD: SatQ(UInt(n) + SInt(d), esize, FALSE) */
static inline uint64 A64SignedAddUnsigned(uint64 d, uint64 n, uint32 esize, std_bool *saturated)
{
	uint32 shift = 64U - esize;
	uint64 x = d << shift;
	uint64 y = n << shift;

	if (y > (A64Ones(63U) - x)) {	/* the room above d, modulo 2^64 */
		*saturated = TRUE;
		return A64Ones(esize - 1U);
	}
	return (x + y) >> shift;
}

/* USQADD: SatQ(SInt(n) + UInt(d), esize, TRUE) */
static inline uint64 A64UnsignedAddSigned(uint64 d, uint64 n, uint32 esize, std_bool *saturated)
{
	if (A64SInt(n, esize) >= 0) {
		return A64SaturatingAdd(d, n, FALSE, esize, TRUE, saturated);
	}
	return A64SaturatingAdd(d, (0U - n) & A64Ones(esize), TRUE, esize, TRUE, saturated);
}

/*
 * (Int(value, unsigned) + round_const) >> amount for any amount from 0:
 *     round_const = if rounding then 1 << (amount - 1) else 0;
 * The result is extended to 64 bits.
 */
static inline uint64 A64ShiftRight(uint64 value, uint32 amount, uint32 esize, std_bool is_unsigned, std_bool rounding)
{
	uint64 x = A64Extend(value, esize, is_unsigned);
	uint64 round = 0U;
	uint64 result;

	if (amount == 0U) {
		return x;
	}
	if (amount > 64U) {
		return (is_unsigned || rounding) ? 0U : (uint64)((sint64)x >> 63U);
	}
	if (rounding) {
		round = (x >> (amount - 1U)) & 1U;
	}
	if (amount == 64U) {
		result = is_unsigned ? 0U : (uint64)((sint64)x >> 63U);
	}
	else {
		result = is_unsigned ? (x >> amount) : (uint64)((sint64)x >> amount);
	}
	return result + round;
}

/* value << amount for any amount, without saturation */
static inline uint64 A64ShiftLeft(uint64 value, uint32 amount, uint32 esize)
{
	return (amount >= 64U) ? 0U : ((value << amount) & A64Ones(esize));
}

/* SatQ(Int(value, unsigned) << amount, esize, unsigned) */
static inline uint64 A64SaturatingShiftLeft(uint64 value, uint32 amount, uint32 esize, std_bool is_unsigned,
	std_bool *saturated)
{
	std_bool negative = !is_unsigned && (((value >> (esize - 1U)) & 1U) != 0U);
	uint64 magnitude = negative ? ((0U - value) & A64Ones(esize)) : value;
	uint64 limit = is_unsigned ? A64Ones(esize) : (A64Ones(esize - 1U) + (negative ? 1U : 0U));

	if (value == 0U) {
		return 0U;
	}
	if ((amount >= esize) || (magnitude > (limit >> amount))) {
		*saturated = TRUE;
		return limit;	/* of a negative value the lowest one, 1 << (esize - 1) */
	}
	return (value << amount) & A64Ones(esize);
}

/* SQSHLU: UnsignedSatQ(SInt(value) << amount, esize) */
static inline uint64 A64SaturatingShiftLeftUnsigned(uint64 value, uint32 amount, uint32 esize, std_bool *saturated)
{
	if (((value >> (esize - 1U)) & 1U) != 0U) {
		*saturated = TRUE;
		return 0U;
	}
	return A64SaturatingShiftLeft(value, amount, esize, TRUE, saturated);
}

/*
 * SSHL, USHL and their rounding and saturating forms
 *     shift = SInt(Elem[operand2, e, esize]<7:0>);
 *     if shift >= 0 then the element << shift, saturated or not
 *     else (element + round_const) >> -shift
 */
static inline uint64 A64ShiftByRegister(uint64 value, uint64 shift_element, uint32 esize, std_bool is_unsigned,
	std_bool rounding, std_bool saturating, std_bool *saturated)
{
	sint32 shift = (sint32)A64SInt(shift_element, 8U);

	if (shift < 0) {
		return A64ShiftRight(value, (uint32)(-shift), esize, is_unsigned, rounding) & A64Ones(esize);
	}
	if (saturating) {
		return A64SaturatingShiftLeft(value, (uint32)shift, esize, is_unsigned, saturated);
	}
	return A64ShiftLeft(value, (uint32)shift, esize);
}

/* How an element is made narrower */
typedef enum {
	A64Narrow_TRUNCATE = 0,		/* XTN, SHRN */
	A64Narrow_SIGNED,		/* SQXTN: SignedSatQ(SInt()) */
	A64Narrow_UNSIGNED,		/* UQXTN: UnsignedSatQ(UInt()) */
	A64Narrow_SIGNED_TO_UNSIGNED,	/* SQXTUN: UnsignedSatQ(SInt()) */
} A64NarrowType;

/* The value, extended to 64 bits as the narrowing asks for, in esize bits */
static inline uint64 A64NarrowTo(uint64 value, uint32 esize, A64NarrowType narrow, std_bool *saturated)
{
	sint64 x = (sint64)value;
	sint64 highest = (sint64)A64Ones(esize - 1U);

	switch (narrow) {
	case A64Narrow_SIGNED:
		if (x > highest) {
			*saturated = TRUE;
			x = highest;
		}
		else if (x < (-highest - 1)) {
			*saturated = TRUE;
			x = -highest - 1;
		}
		return (uint64)x & A64Ones(esize);
	case A64Narrow_SIGNED_TO_UNSIGNED:
		if (x < 0) {
			*saturated = TRUE;
			return 0U;
		}
		break;
	case A64Narrow_UNSIGNED:
		break;
	default:
		return value & A64Ones(esize);
	}
	if (value > A64Ones(esize)) {
		*saturated = TRUE;
		return A64Ones(esize);
	}
	return value;
}

/* PolynomialMult(a, b) of 8-bit elements */
static inline uint64 A64PolynomialMult8(uint64 a, uint64 b)
{
	uint64 result = 0U;
	uint32 i;

	for (i = 0U; i < 8U; i++) {
		if (((a >> i) & 1U) != 0U) {
			result ^= b << i;
		}
	}
	return result;
}

/*
 * SQDMULH, SQRDMULH, for elements of 16 and 32 bits
 *     round_const = if rounding then 1 << (esize - 1) else 0;
 *     product = (2 * element1 * element2) + round_const;
 *     (result, sat) = SignedSatQ(product >> esize, esize);
 * Only the lowest value times itself saturates.
 */
static inline uint64 A64DoublingMultiplyHigh(uint64 a, uint64 b, uint32 esize, std_bool rounding, std_bool *saturated)
{
	uint64 lowest = 1ULL << (esize - 1U);
	sint64 product;

	if ((a == lowest) && (b == lowest)) {
		*saturated = TRUE;
		return A64Ones(esize - 1U);
	}
	product = A64SInt(a, esize) * A64SInt(b, esize) * 2;
	if (rounding) {
		product += (sint64)1 << (esize - 1U);
	}
	return (uint64)(product >> esize) & A64Ones(esize);
}

/* SQDMULL: SignedSatQ(2 * element1 * element2, 2 * esize) */
static inline uint64 A64DoublingMultiplyLong(uint64 a, uint64 b, uint32 esize, std_bool *saturated)
{
	uint64 lowest = 1ULL << (esize - 1U);

	if ((a == lowest) && (b == lowest)) {
		*saturated = TRUE;
		return A64Ones((2U * esize) - 1U);
	}
	return (uint64)(A64SInt(a, esize) * A64SInt(b, esize) * 2) & A64Ones(2U * esize);
}

/* element1 > element2 */
static inline std_bool A64IsGreater(uint64 a, uint64 b, uint32 esize, std_bool is_unsigned)
{
	if (is_unsigned) {
		return a > b;
	}
	return A64SInt(a, esize) > A64SInt(b, esize);
}

/* Abs(element1 - element2) */
static inline uint64 A64AbsoluteDifference(uint64 a, uint64 b, uint32 esize, std_bool is_unsigned)
{
	uint64 difference = A64IsGreater(a, b, esize, is_unsigned) ? (a - b) : (b - a);

	return difference & A64Ones(esize);
}

/* The operations on two elements of one size (and the destination's old one) */
typedef enum {
	A64IntegerOp_ADD = 0,
	A64IntegerOp_SUB,
	A64IntegerOp_MUL,
	A64IntegerOp_MLA,
	A64IntegerOp_MLS,
	A64IntegerOp_PMUL,
	A64IntegerOp_HADD,
	A64IntegerOp_RHADD,
	A64IntegerOp_HSUB,
	A64IntegerOp_QADD,
	A64IntegerOp_QSUB,
	A64IntegerOp_CMGT,
	A64IntegerOp_CMGE,
	A64IntegerOp_CMEQ,
	A64IntegerOp_CMTST,
	A64IntegerOp_SHL,
	A64IntegerOp_QSHL,
	A64IntegerOp_RSHL,
	A64IntegerOp_QRSHL,
	A64IntegerOp_MAX,
	A64IntegerOp_MIN,
	A64IntegerOp_ABD,
	A64IntegerOp_ABA,
	A64IntegerOp_QDMULH,
	A64IntegerOp_QRDMULH,
} A64IntegerOp;

/* The result of op on element1 (a), element2 (b) and the destination's element (d) */
static inline uint64 A64IntegerOperation(A64IntegerOp op, uint64 a, uint64 b, uint64 d, uint32 esize, std_bool is_unsigned,
	std_bool *saturated)
{
	uint64 ones = A64Ones(esize);
	uint64 x = A64Extend(a, esize, is_unsigned);
	uint64 y = A64Extend(b, esize, is_unsigned);

	switch (op) {
	case A64IntegerOp_ADD:
		return (a + b) & ones;
	case A64IntegerOp_SUB:
		return (a - b) & ones;
	case A64IntegerOp_MUL:
		return (a * b) & ones;
	case A64IntegerOp_MLA:
		return (d + (a * b)) & ones;
	case A64IntegerOp_MLS:
		return (d - (a * b)) & ones;
	case A64IntegerOp_PMUL:
		return A64PolynomialMult8(a, b) & ones;
	/* the halving ones have at most 32 bits: no carry is lost */
	case A64IntegerOp_HADD:
		return ((x + y) >> 1U) & ones;
	case A64IntegerOp_RHADD:
		return ((x + y + 1U) >> 1U) & ones;
	case A64IntegerOp_HSUB:
		return ((x - y) >> 1U) & ones;
	case A64IntegerOp_QADD:
		return A64SaturatingAdd(a, b, FALSE, esize, is_unsigned, saturated);
	case A64IntegerOp_QSUB:
		return A64SaturatingAdd(a, b, TRUE, esize, is_unsigned, saturated);
	case A64IntegerOp_CMGT:
		return A64IsGreater(a, b, esize, is_unsigned) ? ones : 0U;
	case A64IntegerOp_CMGE:
		return A64IsGreater(b, a, esize, is_unsigned) ? 0U : ones;
	case A64IntegerOp_CMEQ:
		return (a == b) ? ones : 0U;
	case A64IntegerOp_CMTST:
		return ((a & b) != 0U) ? ones : 0U;
	case A64IntegerOp_SHL:
		return A64ShiftByRegister(a, b, esize, is_unsigned, FALSE, FALSE, saturated);
	case A64IntegerOp_QSHL:
		return A64ShiftByRegister(a, b, esize, is_unsigned, FALSE, TRUE, saturated);
	case A64IntegerOp_RSHL:
		return A64ShiftByRegister(a, b, esize, is_unsigned, TRUE, FALSE, saturated);
	case A64IntegerOp_QRSHL:
		return A64ShiftByRegister(a, b, esize, is_unsigned, TRUE, TRUE, saturated);
	case A64IntegerOp_MAX:
		return A64IsGreater(a, b, esize, is_unsigned) ? a : b;
	case A64IntegerOp_MIN:
		return A64IsGreater(a, b, esize, is_unsigned) ? b : a;
	case A64IntegerOp_ABD:
		return A64AbsoluteDifference(a, b, esize, is_unsigned);
	case A64IntegerOp_ABA:
		return (d + A64AbsoluteDifference(a, b, esize, is_unsigned)) & ones;
	case A64IntegerOp_QDMULH:
		return A64DoublingMultiplyHigh(a, b, esize, FALSE, saturated);
	default:
		return A64DoublingMultiplyHigh(a, b, esize, TRUE, saturated);
	}
}

/* The operations on two elements that give one of twice the size */
typedef enum {
	A64LongOp_ADDL = 0,
	A64LongOp_SUBL,
	A64LongOp_ABDL,
	A64LongOp_ABAL,
	A64LongOp_MULL,
	A64LongOp_MLAL,
	A64LongOp_MLSL,
	A64LongOp_PMULL,
	A64LongOp_QDMULL,
	A64LongOp_QDMLAL,
	A64LongOp_QDMLSL,
} A64LongOp;

/* The result of 2 * esize bits; esize is at most 32 */
static inline uint64 A64LongOperation(A64LongOp op, uint64 a, uint64 b, uint64 d, uint32 esize, std_bool is_unsigned,
	std_bool *saturated)
{
	uint64 ones = A64Ones(2U * esize);
	uint64 x = A64Extend(a, esize, is_unsigned);
	uint64 y = A64Extend(b, esize, is_unsigned);

	switch (op) {
	case A64LongOp_ADDL:
		return (x + y) & ones;
	case A64LongOp_SUBL:
		return (x - y) & ones;
	case A64LongOp_ABDL:
		return A64AbsoluteDifference(a, b, esize, is_unsigned);
	case A64LongOp_ABAL:
		return (d + A64AbsoluteDifference(a, b, esize, is_unsigned)) & ones;
	case A64LongOp_MULL:
		return (x * y) & ones;
	case A64LongOp_MLAL:
		return (d + (x * y)) & ones;
	case A64LongOp_MLSL:
		return (d - (x * y)) & ones;
	case A64LongOp_PMULL:
		return A64PolynomialMult8(a, b);
	case A64LongOp_QDMULL:
		return A64DoublingMultiplyLong(a, b, esize, saturated);
	case A64LongOp_QDMLAL:
		return A64SaturatingAdd(d, A64DoublingMultiplyLong(a, b, esize, saturated), FALSE, 2U * esize, FALSE, saturated);
	default:
		return A64SaturatingAdd(d, A64DoublingMultiplyLong(a, b, esize, saturated), TRUE, 2U * esize, FALSE, saturated);
	}
}

/* The operations on one element (and the destination's old one) */
typedef enum {
	A64UnaryOp_ABS = 0,
	A64UnaryOp_NEG,
	A64UnaryOp_QABS,
	A64UnaryOp_QNEG,
	A64UnaryOp_CLS,
	A64UnaryOp_CLZ,
	A64UnaryOp_CNT,
	A64UnaryOp_NOT,
	A64UnaryOp_RBIT,
	A64UnaryOp_SUQADD,
	A64UnaryOp_USQADD,
	A64UnaryOp_CMGT0,
	A64UnaryOp_CMGE0,
	A64UnaryOp_CMEQ0,
	A64UnaryOp_CMLE0,
	A64UnaryOp_CMLT0,
} A64UnaryOp;

/* BitCount(x) */
static inline uint32 A64BitCount(uint64 x)
{
	uint32 count = 0U;

	while (x != 0U) {
		x &= x - 1U;
		count++;
	}
	return count;
}

/* The result of op on the element (a) and the destination's element (d) */
static inline uint64 A64UnaryOperation(A64UnaryOp op, uint64 a, uint64 d, uint32 esize, std_bool *saturated)
{
	uint64 ones = A64Ones(esize);
	sint64 x = A64SInt(a, esize);

	switch (op) {
	case A64UnaryOp_ABS:
		return ((x < 0) ? (0U - a) : a) & ones;
	case A64UnaryOp_NEG:
		return (0U - a) & ones;
	case A64UnaryOp_QABS:
		return (x < 0) ? A64SaturatingAdd(0U, a, TRUE, esize, FALSE, saturated) : a;
	case A64UnaryOp_QNEG:
		return A64SaturatingAdd(0U, a, TRUE, esize, FALSE, saturated);
	case A64UnaryOp_CLS:
		return A64CountLeadingSignBits(esize, a);
	case A64UnaryOp_CLZ:
		return A64CountLeadingZeroBits(esize, a);
	case A64UnaryOp_CNT:
		return A64BitCount(a);
	case A64UnaryOp_NOT:
		return ~a & ones;
	case A64UnaryOp_RBIT:
		return A64BitReverse(esize, a);
	case A64UnaryOp_SUQADD:
		return A64SignedAddUnsigned(d, a, esize, saturated);
	case A64UnaryOp_USQADD:
		return A64UnsignedAddSigned(d, a, esize, saturated);
	case A64UnaryOp_CMGT0:
		return (x > 0) ? ones : 0U;
	case A64UnaryOp_CMGE0:
		return (x >= 0) ? ones : 0U;
	case A64UnaryOp_CMEQ0:
		return (x == 0) ? ones : 0U;
	case A64UnaryOp_CMLE0:
		return (x <= 0) ? ones : 0U;
	default:
		return (x < 0) ? ones : 0U;
	}
}

/*
 * AdvSIMDExpandImm(op, cmode, imm8), 64 bits
 */
static inline uint64 A64ExpandImm(uint32 op, uint32 cmode, uint64 imm8)
{
	uint64 b = (imm8 >> 6U) & 1U;
	uint64 result = 0U;
	uint32 i;

	switch (cmode >> 1U) {
	case 0U:
	case 1U:
	case 2U:
	case 3U:
		return A64Replicate(imm8 << (8U * (cmode >> 1U)), 32U);
	case 4U:
	case 5U:
		return A64Replicate(imm8 << (8U * ((cmode >> 1U) & 1U)), 16U);
	case 6U:	/* ones shifted in */
		if ((cmode & 1U) == 0U) {
			return A64Replicate((imm8 << 8U) | 0xFFU, 32U);
		}
		return A64Replicate((imm8 << 16U) | 0xFFFFU, 32U);
	default:
		break;
	}
	if ((cmode & 1U) == 0U) {
		if (op == 0U) {
			return A64Replicate(imm8, 8U);
		}
		for (i = 0U; i < 8U; i++) {	/* a byte for each bit */
			result |= (((imm8 >> i) & 1U) * 0xFFU) << (8U * i);
		}
		return result;
	}
	if (op == 0U) {
		return A64Replicate(((imm8 >> 7U) << 31U) | ((b ^ 1U) << 30U) | ((b * 0x1FU) << 25U) | ((imm8 & 0x3FU) << 19U), 32U);
	}
	return ((imm8 >> 7U) << 63U) | ((b ^ 1U) << 62U) | ((b * 0xFFU) << 54U) | ((imm8 & 0x3FU) << 48U);
}

/* VFPExpandImm(imm8, N) of FMOV (scalar, immediate) */
static inline uint64 A64VFPExpandImm(uint64 imm8, uint32 N)
{
	return A64ExpandImm((N == 64U) ? 1U : 0U, 15U, imm8) & A64Ones(N);
}

#endif /* ARM_COMMON_A64_VECTOR_H */
