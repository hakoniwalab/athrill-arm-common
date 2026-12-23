/*
 * Helper functions of the A64 pseudo-code. N is the pseudo-code's operand
 * width in bits; values are in the low N bits of a uint64, the rest zero.
 * They read no processor state.
 */
#ifndef ARM_COMMON_A64_HELPERS_H
#define ARM_COMMON_A64_HELPERS_H

#include "a64_types.h"

/* Ones(N) */
static inline uint64 A64Ones(uint32 N)
{
	if (N >= 64U) {
		return 0xFFFFFFFFFFFFFFFFULL;
	}
	return (1ULL << N) - 1ULL;
}

/* SignExtend(value<M-1:0>, N) */
static inline uint64 A64SignExtend(uint64 value, uint32 M, uint32 N)
{
	uint64 sign = 1ULL << (M - 1U);
	uint64 bits = value & A64Ones(M);

	return ((bits ^ sign) - sign) & A64Ones(N);
}

/*
 * AddWithCarry(x, y, carry_in)
 *     unsigned_sum = UInt(x) + UInt(y) + UInt(carry_in);
 *     signed_sum = SInt(x) + SInt(y) + UInt(carry_in);
 *     result = unsigned_sum<N-1:0>;
 *     n = result<N-1>; z = IsZero(result);
 *     c = if UInt(result) == unsigned_sum then '0' else '1';
 *     v = if SInt(result) == signed_sum then '0' else '1';
 */
static inline uint64 A64AddWithCarry(uint32 N, uint64 x, uint64 y, uint8 carry_in, A64FlagsType *flags)
{
	uint64 result = (x + y + carry_in) & A64Ones(N);

	flags->n = (uint8)((result >> (N - 1U)) & 1U);
	flags->z = (uint8)(result == 0U);
	flags->c = (uint8)((result < x) || ((carry_in != 0U) && (result == x)));
	flags->v = (uint8)((((x ^ result) & (y ^ result)) >> (N - 1U)) & 1U);
	return result;
}

/* ROR(x, shift) of an N-bit value, for shift < N */
static inline uint64 A64Ror(uint32 N, uint64 x, uint32 shift)
{
	if (shift == 0U) {
		return x;
	}
	return ((x >> shift) | (x << (N - shift))) & A64Ones(N);
}

/*
 * ShiftReg(): the register's value shifted by amount < N
 */
static inline uint64 A64ShiftReg(uint32 N, uint64 x, A64ShiftType type, uint32 amount)
{
	switch (type) {
	case A64ShiftType_LSL:
		return (x << amount) & A64Ones(N);
	case A64ShiftType_LSR:
		return x >> amount;
	case A64ShiftType_ASR:
		return A64SignExtend(x >> amount, N - amount, N);
	default:
		return A64Ror(N, x, amount);
	}
}

/*
 * ExtendReg(): Extend(val<len-1:0>, unsigned) then LSL(shift), shift <= 4
 */
static inline uint64 A64ExtendReg(uint32 N, uint64 value, A64ExtendType type, uint32 shift)
{
	uint32 len = 8U << ((uint32)type & 3U);
	uint64 extended;

	if (len > N) {
		len = N;
	}
	if (((uint32)type & 4U) != 0U) {
		extended = A64SignExtend(value, len, N);
	}
	else {
		extended = value & A64Ones(len);
	}
	return (extended << shift) & A64Ones(N);
}

/* HighestSetBit(x): -1 for zero */
static inline sint32 A64HighestSetBit(uint64 x)
{
	sint32 bit = -1;

	while (x != 0U) {
		x >>= 1U;
		bit++;
	}
	return bit;
}

/* Replicate(value<esize-1:0>) to 64 bits */
static inline uint64 A64Replicate(uint64 value, uint32 esize)
{
	uint64 result = value & A64Ones(esize);

	while (esize < 64U) {
		result |= result << esize;
		esize *= 2U;
	}
	return result;
}

/*
 * DecodeBitMasks(immN, imms, immr, immediate)
 *     len = HighestSetBit(immN:NOT(imms));
 *     if len < 1 then UNDEFINED;
 *     levels = ZeroExtend(Ones(len), 6);
 *     if immediate && (imms AND levels) == levels then UNDEFINED;
 *     S = UInt(imms AND levels); R = UInt(immr AND levels); diff = S - R;
 *     esize = 1 << len; d = UInt(diff<len-1:0>);
 *     welem = ZeroExtend(Ones(S + 1), esize); telem = ZeroExtend(Ones(d + 1), esize);
 *     wmask = Replicate(ROR(welem, R)); tmask = Replicate(telem);
 * FALSE when it is UNDEFINED. The masks are 64 bits; a 32-bit instruction
 * takes the low half (its immN is 0, so esize is at most 32).
 */
static inline std_bool A64DecodeBitMasks(uint32 immN, uint32 imms, uint32 immr, std_bool immediate,
	uint64 *wmask, uint64 *tmask)
{
	sint32 len = A64HighestSetBit((immN << 6U) | (~imms & 0x3FU));
	uint32 levels;
	uint32 S;
	uint32 R;
	uint32 esize;
	uint32 d;

	if (len < 1) {
		return FALSE;
	}
	levels = (uint32)A64Ones((uint32)len);
	if (immediate && ((imms & levels) == levels)) {
		return FALSE;
	}
	S = imms & levels;
	R = immr & levels;
	esize = 1U << len;
	d = (S - R) & levels;
	*wmask = A64Replicate(A64Ror(esize, A64Ones(S + 1U), R), esize);
	*tmask = A64Replicate(A64Ones(d + 1U), esize);
	return TRUE;
}

/*
 * ConditionHolds(cond)
 *     case cond<3:1> of
 *         when '000' result = (PSTATE.Z == '1');                          // EQ or NE
 *         when '001' result = (PSTATE.C == '1');                          // CS or CC
 *         when '010' result = (PSTATE.N == '1');                          // MI or PL
 *         when '011' result = (PSTATE.V == '1');                          // VS or VC
 *         when '100' result = (PSTATE.C == '1' && PSTATE.Z == '0');       // HI or LS
 *         when '101' result = (PSTATE.N == PSTATE.V);                     // GE or LT
 *         when '110' result = (PSTATE.N == PSTATE.V && PSTATE.Z == '0');  // GT or LE
 *         when '111' result = TRUE;                                       // AL
 *     if cond<0> == '1' && cond != '1111' then result = !result;
 */
static inline std_bool A64ConditionHolds(uint32 cond, const A64FlagsType *flags)
{
	std_bool result;

	switch (cond >> 1U) {
	case 0U:
		result = (flags->z != 0U);
		break;
	case 1U:
		result = (flags->c != 0U);
		break;
	case 2U:
		result = (flags->n != 0U);
		break;
	case 3U:
		result = (flags->v != 0U);
		break;
	case 4U:
		result = (flags->c != 0U) && (flags->z == 0U);
		break;
	case 5U:
		result = (flags->n == flags->v);
		break;
	case 6U:
		result = (flags->n == flags->v) && (flags->z == 0U);
		break;
	default:
		return TRUE;
	}
	if ((cond & 1U) != 0U) {
		result = !result;
	}
	return result;
}

/* The bytes of the N-bit value reversed in each group of `group` bytes (REV, REV16, REV32) */
static inline uint64 A64ReverseBytes(uint32 N, uint64 x, uint32 group)
{
	uint64 result = 0U;
	uint32 i;
	uint32 to;

	for (i = 0U; i < (N / 8U); i++) {
		to = (i - (i % group)) + (group - 1U - (i % group));
		result |= ((x >> (8U * i)) & 0xFFU) << (8U * to);
	}
	return result;
}

/* BitReverse(x) */
static inline uint64 A64BitReverse(uint32 N, uint64 x)
{
	uint64 result = 0U;
	uint32 i;

	for (i = 0U; i < N; i++) {
		result |= ((x >> i) & 1U) << (N - 1U - i);
	}
	return result;
}

/* CountLeadingZeroBits(x) = N - (HighestSetBit(x) + 1) */
static inline uint32 A64CountLeadingZeroBits(uint32 N, uint64 x)
{
	return N - (uint32)(A64HighestSetBit(x) + 1);
}

/* CountLeadingSignBits(x) = CountLeadingZeroBits(x<N-1:1> EOR x<N-2:0>) of N-1 bits */
static inline uint32 A64CountLeadingSignBits(uint32 N, uint64 x)
{
	uint64 changes = (x >> 1U) ^ (x & A64Ones(N - 1U));

	return A64CountLeadingZeroBits(N - 1U, changes);
}

/* The high 64 bits of the 128-bit unsigned product */
static inline uint64 A64MultiplyHighUnsigned(uint64 x, uint64 y)
{
	uint64 x_low = x & 0xFFFFFFFFULL;
	uint64 x_high = x >> 32U;
	uint64 y_low = y & 0xFFFFFFFFULL;
	uint64 y_high = y >> 32U;
	uint64 low = x_low * y_low;
	uint64 middle = (x_high * y_low) + (low >> 32U);
	uint64 middle2 = (x_low * y_high) + (middle & 0xFFFFFFFFULL);

	return (x_high * y_high) + (middle >> 32U) + (middle2 >> 32U);
}

/* The high 64 bits of the 128-bit signed product */
static inline uint64 A64MultiplyHighSigned(uint64 x, uint64 y)
{
	uint64 result = A64MultiplyHighUnsigned(x, y);

	if ((x >> 63U) != 0U) {
		result -= y;
	}
	if ((y >> 63U) != 0U) {
		result -= x;
	}
	return result;
}

/*
 * The CRC32 instructions' sum over the size low bytes of data. The
 * pseudo-code reverses the bits of the accumulator and the data and divides
 * by the polynomial (0x04C11DB7, or 0x1EDC6F41 for CRC32C); that is the same
 * as this division from the low bit by the bit-reversed polynomial.
 */
static inline uint32 A64Crc32(uint32 accumulator, uint64 data, uint32 size, uint32 reversed_polynomial)
{
	uint32 i;

	for (i = 0U; i < (8U * size); i++) {
		std_bool divide = (((accumulator ^ (uint32)(data >> i)) & 1U) != 0U);

		accumulator >>= 1U;
		if (divide) {
			accumulator ^= reversed_polynomial;
		}
	}
	return accumulator;
}

#endif /* ARM_COMMON_A64_HELPERS_H */
