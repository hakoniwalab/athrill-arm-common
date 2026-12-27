#ifndef ARM_COMMON_ARM_NEON_H
#define ARM_COMMON_ARM_NEON_H

#include "a64_pseudo_simd.h"

/* AArch32 also permits one 64-bit element in a D register. */
static inline A64VectorType ArmNeonInteger(const a64_simd_integer_input_type *in, A64VectorType n,
	A64VectorType m, A64VectorType d, std_bool *sat)
{
	A64VectorType result = A64VectorZero();
	uint32 bits = 8U << in->size;
	uint32 count = A64Elements(FALSE, in->Q, in->size);
	uint32 e;

	for (e = 0U; e < count; e++) {
		uint64 a = A64Elem(&n, e, bits);
		uint64 b = A64Elem(&m, in->by_element ? in->index : e, bits);

		if (in->pairwise) {
			const A64VectorType *source = e < count / 2U ? &n : &m;
			uint32 pair = (e % (count / 2U)) * 2U;

			a = A64Elem(source, pair, bits);
			b = A64Elem(source, pair + 1U, bits);
		}
		A64ElemWrite(&result, e, bits, A64IntegerOperation(in->op, a, b, A64Elem(&d, e, bits), bits,
			in->is_unsigned, sat));
	}
	return result;
}

static inline A64VectorType ArmNeonUnary(const a64_simd_unary_input_type *in, A64VectorType m, std_bool *sat)
{
	A64VectorType result = A64VectorZero();
	uint32 bits = 8U << in->size;
	uint32 e;

	for (e = 0U; e < A64Elements(FALSE, in->Q, in->size); e++) {
		A64ElemWrite(&result, e, bits, A64UnaryOperation(in->op, A64Elem(&m, e, bits), 0U, bits, sat));
	}
	return result;
}

static inline A64VectorType ArmNeonShift(const a64_simd_shift_input_type *in, A64VectorType m,
	A64VectorType d, std_bool *sat)
{
	A64VectorType result = A64VectorZero();
	uint32 size = A64ShiftSize(in->immh);
	uint32 bits = 8U << size;
	uint32 e;

	for (e = 0U; e < A64Elements(FALSE, in->Q, size); e++) {
		A64ElemWrite(&result, e, bits, A64ShiftImmediate(in, A64Elem(&m, e, bits), A64Elem(&d, e, bits),
			bits, sat));
	}
	return result;
}

static inline A64VectorType ArmNeonHighNarrow(const a64_simd_high_narrow_input_type *in,
	A64VectorType n, A64VectorType m)
{
	A64VectorType result = A64VectorZero();
	uint32 bits = 8U << in->size;
	uint64 round = in->rounding ? (1ULL << (bits - 1U)) : 0U;
	uint32 e;

	for (e = 0U; e < A64Elements(FALSE, 0U, in->size); e++) {
		uint64 a = A64Elem(&n, e, 2U * bits);
		uint64 b = A64Elem(&m, e, 2U * bits);

		A64ElemWrite(&result, e, bits, A64SimdHighNarrowElement(a, b, bits, round, in->subtract));
	}
	return result;
}

static inline A64VectorType ArmNeonPairLong(const a64_simd_pair_long_input_type *in, A64VectorType m,
	A64VectorType d)
{
	A64VectorType result = A64VectorZero();
	uint32 bits = 8U << in->size;
	uint32 e;

	for (e = 0U; e < A64Elements(FALSE, in->Q, in->size) / 2U; e++) {
		A64ElemWrite(&result, e, 2U * bits, A64SimdPairLongElement(in, &m, &d, e, bits));
	}
	return result;
}

static inline A64VectorType ArmNeonFpInteger(const a64_simd_fp_integer_input_type *in, A64VectorType m,
	uint32 *status)
{
	A64VectorType result = A64VectorZero();
	uint32 e;

	for (e = 0U; e < A64Elements(FALSE, in->Q, 2U); e++) {
		uint64 value = A64Elem(&m, e, 32U);

		A64ElemWrite(&result, e, 32U, A64SimdFpIntegerElement(in, value, 32U, status));
	}
	return result;
}

/* VMLA, VMLS and the estimate steps round the product before the addition. */
static inline uint64 ArmNeonProduct(A64FPOp op, uint64 a, uint64 b, uint64 d, uint32 *status)
{
	uint64 product;

	if (op == A64FPOp_RECPS || op == A64FPOp_RSQRTS) {
		product = A64FPInfTimesZero(a, b, 32U, status) ? 0U : A64FPMul(a, b, 32U, status);
		if (op == A64FPOp_RECPS) {
			return A64FPSub(FPTwo(FALSE, 32U), product, 32U, status);
		}
		return A64FPMul(A64FPSub(0x40400000U, product, 32U, status), 0x3F000000U, 32U, status);
	}
	product = A64FPMul(a, b, 32U, status);
	return A64FPOperation(op == A64FPOp_MLA ? A64FPOp_ADD : A64FPOp_SUB, d, product, 0U, 32U, status);
}

static inline A64VectorType ArmNeonFpProduct(const a64_simd_fp_input_type *in, A64VectorType n,
	A64VectorType m, A64VectorType d, uint32 *status)
{
	A64VectorType result = A64VectorZero();
	uint32 e;

	for (e = 0U; e < A64Elements(FALSE, in->Q, 2U); e++) {
		uint64 a = A64Elem(&n, e, 32U);
		uint64 b = A64Elem(&m, in->by_element ? in->index : e, 32U);

		A64ElemWrite(&result, e, 32U, ArmNeonProduct(in->op, a, b, A64Elem(&d, e, 32U), status));
	}
	return result;
}

static inline A64VectorType ArmNeonTable(const uint64 *table, uint32 count, A64VectorType indices,
	A64VectorType old)
{
	A64VectorType result = old;
	uint32 e;

	for (e = 0U; e < 8U; e++) {
		uint32 index = (uint32)A64Elem(&indices, e, 8U);

		if (index < 8U * count) {
			A64ElemWrite(&result, e, 8U, table[index / 8U] >> (8U * (index % 8U)));
		}
	}
	return result;
}

#endif
