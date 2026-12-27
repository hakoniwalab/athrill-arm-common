/*
 * Pseudo-code of the A64 Advanced SIMD instructions, vector and scalar:
 * arithmetic on integers and floating-point numbers, moves and permutations.
 *
 * Elements have 8 << size bits. A scalar instruction works on one element
 * and clears the rest of the destination; a vector one works on 64 (Q = 0)
 * or 128 bits, and clears the upper half for 64. An UNDEFINED combination of
 * operands comes before the check that SIMD is enabled.
 */
#ifndef ARM_COMMON_A64_PSEUDO_SIMD_H
#define ARM_COMMON_A64_PSEUDO_SIMD_H

#include "a64_pseudo_fp.h"

/* How many elements the instruction works on */
static inline uint32 A64Elements(std_bool scalar, uint32 Q, uint32 size)
{
	return scalar ? 1U : ((8U << Q) >> size);
}

/* Without an element of 64 bits in half a register: if size:Q == '110' then UNDEFINED; */
static inline std_bool A64IsReservedArrangement(std_bool scalar, uint32 Q, uint32 size)
{
	return !scalar && (size == 3U) && (Q == 0U);
}

/* An immediate shift's size: HighestSetBit(immh); 4, which no instruction has, for zero */
static inline uint32 A64ShiftSize(uint32 immh)
{
	return (immh == 0U) ? 4U : (uint32)A64HighestSetBit(immh);
}

/*
 * The second operand of the forms by element
 *     case size of
 *         when '01' index = UInt(H:L:M); m = UInt('0':Rm);
 *         when '10' index = UInt(H:L);   m = UInt(M:Rm);
 *         when '11' index = UInt(H);     m = UInt(M:Rm);    // floating point; L == '1' is UNDEFINED
 */
static inline uint32 A64ElementIndex(uint32 size, uint32 H, uint32 L, uint32 M)
{
	switch (size) {
	case 1U:
		return (H << 2U) | (L << 1U) | M;
	case 2U:
		return (H << 1U) | L;
	default:
		return H;
	}
}

static inline uint32 A64ElementRegister(uint32 size, uint32 M, uint32 Rm)
{
	return (size == 1U) ? Rm : ((M << 4U) | Rm);
}

/* ------------------------------------------------------------------ */
/* Integers */

typedef struct {
	A64IntegerOp op;
	std_bool is_unsigned;
	std_bool scalar;
	std_bool pairwise;
	std_bool by_element;
	uint32 index;		/* of the element, with by_element */
	uint32 sizes;		/* bit n: size n is allocated */
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
	uint32 m;
} a64_simd_integer_input_type;

/*
 * The integer instructions on elements of one size: three registers of the
 * same type, vector by element, and the pairwise ones.
 *     for e = 0 to elements-1
 *         element1 = Elem[operand1, e, esize]; element2 = Elem[operand2, e, esize];
 *         Elem[result, e, esize] = op(element1, element2, Elem[operand3, e, esize]);
 * By element element2 is always Elem[operand2, index, esize]. Pairwise they
 * are the elements 2*e and 2*e+1 of operand2:operand1.
 */
static inline Std_ReturnType a64_pseudo_simd_integer(TargetCoreType *core, const a64_simd_integer_input_type *in)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(in->scalar, in->Q, in->size);
	A64VectorType operand1;
	A64VectorType operand2;
	A64VectorType operand3;
	A64VectorType result = A64VectorZero();
	std_bool saturated = FALSE;
	uint64 element1;
	uint64 element2;
	uint32 e;
	Std_ReturnType err;

	if ((((in->sizes >> in->size) & 1U) == 0U) || A64IsReservedArrangement(in->scalar, in->Q, in->size)) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand1 = A64V(core, in->n);
	operand2 = A64V(core, in->m);
	operand3 = A64V(core, in->d);
	for (e = 0U; e < elements; e++) {
		if (in->pairwise) {
			const A64VectorType *source = (e < (elements / 2U)) ? &operand1 : &operand2;
			uint32 pair = 2U * (e % (elements / 2U));

			element1 = A64Elem(source, pair, esize);
			element2 = A64Elem(source, pair + 1U, esize);
		}
		else {
			element1 = A64Elem(&operand1, e, esize);
			element2 = A64Elem(&operand2, in->by_element ? in->index : e, esize);
		}
		A64ElemWrite(&result, e, esize, A64IntegerOperation(in->op, element1, element2, A64Elem(&operand3, e, esize), esize,
			in->is_unsigned, &saturated));
	}
	A64VWrite(core, in->d, result);
	A64SaturatedWrite(core, saturated);
	return STD_E_OK;
}

typedef enum {
	A64VectorLogic_AND = 0,
	A64VectorLogic_BIC,
	A64VectorLogic_ORR,
	A64VectorLogic_ORN,
	A64VectorLogic_EOR,
	A64VectorLogic_BSL,
	A64VectorLogic_BIT,
	A64VectorLogic_BIF,
} A64VectorLogic;

/* The logical operations on 64 bits; d is the destination's old value */
static inline uint64 A64VectorLogical(A64VectorLogic op, uint64 n, uint64 m, uint64 d)
{
	switch (op) {
	case A64VectorLogic_AND:
		return n & m;
	case A64VectorLogic_BIC:
		return n & ~m;
	case A64VectorLogic_ORR:
		return n | m;
	case A64VectorLogic_ORN:
		return n | ~m;
	case A64VectorLogic_EOR:
		return n ^ m;
	case A64VectorLogic_BSL:
		return m ^ ((m ^ n) & d);
	case A64VectorLogic_BIT:
		return d ^ ((d ^ n) & m);
	default:
		return d ^ ((d ^ n) & ~m);
	}
}

typedef struct {
	A64VectorLogic op;
	uint32 Q;
	uint32 d;
	uint32 n;
	uint32 m;
} a64_simd_logical_input_type;

/* AND, BIC, ORR, ORN, EOR, BSL, BIT, BIF (vector, register) */
static inline A64VectorType A64SimdLogical(const a64_simd_logical_input_type *in, A64VectorType operand1,
	A64VectorType operand2, A64VectorType operand3)
{
	A64VectorType result = A64VectorZero();
	uint32 i;

	for (i = 0U; i <= in->Q; i++) {
		result.part[i] = A64VectorLogical(in->op, operand1.part[i], operand2.part[i], operand3.part[i]);
	}
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_logical(TargetCoreType *core, const a64_simd_logical_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	A64VectorType operand1 = A64V(core, in->n);
	A64VectorType operand2 = A64V(core, in->m);
	A64VectorType operand3 = A64V(core, in->d);
	A64VectorType result;

	if (err != STD_E_OK) {
		return err;
	}
	result = A64SimdLogical(in, operand1, operand2, operand3);
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	A64UnaryOp op;
	std_bool scalar;
	uint32 sizes;
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
} a64_simd_unary_input_type;

/* The integer instructions on one register: Elem[result, e, esize] = op(Elem[operand, e, esize]); */
static inline Std_ReturnType a64_pseudo_simd_unary(TargetCoreType *core, const a64_simd_unary_input_type *in)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(in->scalar, in->Q, in->size);
	A64VectorType operand;
	A64VectorType operand2;
	A64VectorType result = A64VectorZero();
	std_bool saturated = FALSE;
	uint32 e;
	Std_ReturnType err;

	if ((((in->sizes >> in->size) & 1U) == 0U) || A64IsReservedArrangement(in->scalar, in->Q, in->size)) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	operand2 = A64V(core, in->d);
	for (e = 0U; e < elements; e++) {
		A64ElemWrite(&result, e, esize, A64UnaryOperation(in->op, A64Elem(&operand, e, esize), A64Elem(&operand2, e, esize),
			esize, &saturated));
	}
	A64VWrite(core, in->d, result);
	A64SaturatedWrite(core, saturated);
	return STD_E_OK;
}

typedef struct {
	uint32 container;	/* 16, 32 or 64 bits */
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
} a64_simd_reverse_input_type;

/*
 * REV16, REV32, REV64 (vector)
 *     if UInt(op)+UInt(size) >= 3 then UNDEFINED;    // an element as large as its container
 *     the elements of each container in reverse order
 */
static inline A64VectorType A64SimdReverse(const a64_simd_reverse_input_type *in, A64VectorType operand)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(FALSE, in->Q, in->size);
	A64VectorType result = A64VectorZero();
	uint32 e;

	for (e = 0U; e < elements; e++) {
		A64ElemWrite(&result, e ^ ((in->container / esize) - 1U), esize, A64Elem(&operand, e, esize));
	}
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_reverse(TargetCoreType *core, const a64_simd_reverse_input_type *in)
{
	uint32 esize = 8U << in->size;
	A64VectorType operand;
	A64VectorType result;
	Std_ReturnType err;

	if (esize >= in->container) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	result = A64SimdReverse(in, operand);
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef enum {
	A64ShiftOp_SHR = 0,	/* with rounding and accumulate */
	A64ShiftOp_SHL,
	A64ShiftOp_QSHL,
	A64ShiftOp_QSHLU,
	A64ShiftOp_SRI,
	A64ShiftOp_SLI,
} A64ShiftOp;

typedef struct {
	A64ShiftOp op;
	std_bool is_unsigned;
	std_bool rounding;
	std_bool accumulate;
	std_bool scalar;
	uint32 sizes;
	uint32 Q;
	uint32 immh;
	uint32 immb;
	uint32 d;
	uint32 n;
} a64_simd_shift_input_type;

/* The shifted element; d is the destination's old one, which SRI and SLI keep where nothing is shifted in */
static inline uint64 A64ShiftImmediate(const a64_simd_shift_input_type *in, uint64 value, uint64 d, uint32 esize,
	std_bool *saturated)
{
	uint32 immediate = (in->immh << 3U) | in->immb;
	uint32 right = (2U * esize) - immediate;
	uint32 left = immediate - esize;
	uint64 ones = A64Ones(esize);
	uint64 result;

	switch (in->op) {
	case A64ShiftOp_SHR:
		result = A64ShiftRight(value, right, esize, in->is_unsigned, in->rounding);
		return (in->accumulate ? (d + result) : result) & ones;
	case A64ShiftOp_SHL:
		return A64ShiftLeft(value, left, esize);
	case A64ShiftOp_QSHL:
		return A64SaturatingShiftLeft(value, left, esize, in->is_unsigned, saturated);
	case A64ShiftOp_QSHLU:
		return A64SaturatingShiftLeftUnsigned(value, left, esize, saturated);
	case A64ShiftOp_SRI:
		result = A64ShiftRight(value, right, esize, TRUE, FALSE);
		return result | (d & ~A64ShiftRight(ones, right, esize, TRUE, FALSE));
	default:
		return A64ShiftLeft(value, left, esize) | (d & ~A64ShiftLeft(ones, left, esize));
	}
}

/*
 * The shifts by an immediate that keep the element's size
 *     esize = 8 << HighestSetBit(immh);
 *     shift = (esize * 2) - UInt(immh:immb);    // to the right
 *     shift = UInt(immh:immb) - esize;          // to the left
 */
static inline Std_ReturnType a64_pseudo_simd_shift(TargetCoreType *core, const a64_simd_shift_input_type *in)
{
	uint32 size = A64ShiftSize(in->immh);
	uint32 esize = 8U << size;
	uint32 elements = A64Elements(in->scalar, in->Q, size);
	A64VectorType operand;
	A64VectorType operand2;
	A64VectorType result = A64VectorZero();
	std_bool saturated = FALSE;
	uint32 e;
	Std_ReturnType err;

	if ((((in->sizes >> size) & 1U) == 0U) || A64IsReservedArrangement(in->scalar, in->Q, size)) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	operand2 = A64V(core, in->d);
	for (e = 0U; e < elements; e++) {
		A64ElemWrite(&result, e, esize, A64ShiftImmediate(in, A64Elem(&operand, e, esize), A64Elem(&operand2, e, esize),
			esize, &saturated));
	}
	A64VWrite(core, in->d, result);
	A64SaturatedWrite(core, saturated);
	return STD_E_OK;
}

typedef struct {
	A64NarrowType narrow;
	std_bool rounding;
	std_bool scalar;
	uint32 Q;		/* 1: into the upper half of the destination, whose lower half stays */
	uint32 size;		/* of the result's elements */
	uint32 shift;		/* to the right, before */
	uint32 d;
	uint32 n;
} a64_simd_narrow_input_type;

/* Vpart[d, part, 64] = result: the lower half clears the upper one, the upper one keeps the lower one */
static inline void A64VPartWrite(TargetCoreType *core, uint32 d, uint32 part, uint64 value)
{
	A64VectorType result = A64VectorZero();

	if (part == 1U) {
		result = A64V(core, d);
	}
	result.part[part] = value;
	A64VWrite(core, d, result);
}

/*
 * XTN, SQXTN, UQXTN, SQXTUN and the narrowing shifts to the right
 *     if size == '11' then UNDEFINED;
 *     element = (Int(Elem[operand, e, 2*esize], unsigned) + round_const) >> shift;
 *     (Elem[result, e, esize], sat) = SatQ(element, esize, unsigned);
 */
static inline A64VectorType A64SimdNarrow(const a64_simd_narrow_input_type *in, A64VectorType operand,
	std_bool *saturatedOut)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(in->scalar, 0U, in->size);
	std_bool is_unsigned = (in->narrow == A64Narrow_UNSIGNED) || (in->narrow == A64Narrow_TRUNCATE);
	A64VectorType result = A64VectorZero();
	uint64 element;
	uint32 e;
	std_bool saturated = *saturatedOut;

	for (e = 0U; e < elements; e++) {
		element = A64ShiftRight(A64Elem(&operand, e, 2U * esize), in->shift, 2U * esize, is_unsigned, in->rounding);
		A64ElemWrite(&result, e, esize, A64NarrowTo(element, esize, in->narrow, &saturated));
	}
	*saturatedOut = saturated;
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_narrow(TargetCoreType *core, const a64_simd_narrow_input_type *in)
{
	A64VectorType operand;
	A64VectorType result;
	std_bool saturated = FALSE;
	Std_ReturnType err;

	if (in->size > 2U) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	result = A64SimdNarrow(in, operand, &saturated);
	A64VPartWrite(core, in->d, in->scalar ? 0U : in->Q, result.part[0]);
	A64SaturatedWrite(core, saturated);
	return STD_E_OK;
}

typedef struct {
	std_bool subtract;
	std_bool rounding;
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
	uint32 m;
} a64_simd_high_narrow_input_type;

/*
 * ADDHN, SUBHN, RADDHN, RSUBHN: the high half of each sum or difference
 *     if size == '11' then UNDEFINED;
 *     sum = element1 + element2 + round_const;    // 1 << (esize - 1) when rounding
 *     Elem[result, e, esize] = sum<2*esize-1:esize>;
 */
static inline uint64 A64SimdHighNarrowElement(uint64 a, uint64 b, uint32 esize, uint64 round, std_bool subtract)
{
	uint64 sum = subtract ? (a - b) : (a + b);

	return (sum + round) >> esize;
}

static inline Std_ReturnType a64_pseudo_simd_high_narrow(TargetCoreType *core, const a64_simd_high_narrow_input_type *in)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(FALSE, 0U, in->size);
	uint64 round = in->rounding ? (1ULL << (esize - 1U)) : 0U;
	A64VectorType operand1;
	A64VectorType operand2;
	A64VectorType result = A64VectorZero();
	uint64 element1;
	uint64 element2;
	uint32 e;
	Std_ReturnType err;

	if (in->size > 2U) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand1 = A64V(core, in->n);
	operand2 = A64V(core, in->m);
	for (e = 0U; e < elements; e++) {
		element1 = A64Elem(&operand1, e, 2U * esize);
		element2 = A64Elem(&operand2, e, 2U * esize);
		element1 = A64SimdHighNarrowElement(element1, element2, esize, round, in->subtract);
		A64ElemWrite(&result, e, esize, element1);
	}
	A64VPartWrite(core, in->d, in->Q, result.part[0]);
	return STD_E_OK;
}

typedef struct {
	A64LongOp op;
	std_bool is_unsigned;
	std_bool scalar;
	std_bool by_element;
	uint32 index;
	uint32 sizes;
	uint32 Q;		/* 1: from the upper halves */
	uint32 size;		/* of the operands' elements */
	uint32 d;
	uint32 n;
	uint32 m;
} a64_simd_long_input_type;

/*
 * The instructions whose result has elements twice as long: SADDL, SMULL, SQDMLAL, ...
 *     operand1 = Vpart[n, part, datasize]; operand2 = Vpart[m, part, datasize];
 *     Elem[result, e, 2*esize] = op(element1, element2, Elem[operand3, e, 2*esize]);
 */
static inline void A64SimdLong(const a64_simd_long_input_type *in, A64VectorType operand1,
	A64VectorType operand2, A64VectorType operand3, std_bool *saturated, A64VectorType *result)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(in->scalar, 0U, in->size);
	uint32 first = (in->scalar || (in->Q == 0U)) ? 0U : elements;
	uint64 element2;
	uint32 e;

	for (e = 0U; e < elements; e++) {
		element2 = A64Elem(&operand2, in->by_element ? in->index : (first + e), esize);
		A64ElemWrite(result, e, 2U * esize, A64LongOperation(in->op, A64Elem(&operand1, first + e, esize), element2,
			A64Elem(&operand3, e, 2U * esize), esize, in->is_unsigned, saturated));
	}
}

static inline Std_ReturnType a64_pseudo_simd_long(TargetCoreType *core, const a64_simd_long_input_type *in)
{
	A64VectorType operand1;
	A64VectorType operand2;
	A64VectorType operand3;
	A64VectorType result = A64VectorZero();
	std_bool saturated = FALSE;
	Std_ReturnType err;

	if (((in->sizes >> in->size) & 1U) == 0U) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand1 = A64V(core, in->n);
	operand2 = A64V(core, in->m);
	operand3 = A64V(core, in->d);
	A64SimdLong(in, operand1, operand2, operand3, &saturated, &result);
	A64VWrite(core, in->d, result);
	A64SaturatedWrite(core, saturated);
	return STD_E_OK;
}

typedef struct {
	std_bool subtract;
	std_bool is_unsigned;
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
	uint32 m;
} a64_simd_wide_input_type;

/*
 * SADDW, UADDW, SSUBW, USUBW
 *     if size == '11' then UNDEFINED;
 *     Elem[result, e, 2*esize] = Elem[operand1, e, 2*esize] +/- Extend(Elem[Vpart[m, part], e, esize]);
 */
static inline A64VectorType A64SimdWide(const a64_simd_wide_input_type *in, A64VectorType operand1,
	A64VectorType operand2)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(FALSE, 0U, in->size);
	A64VectorType result = A64VectorZero();
	uint64 element1;
	uint64 element2;
	uint32 e;

	for (e = 0U; e < elements; e++) {
		element1 = A64Elem(&operand1, e, 2U * esize);
		element2 = A64Extend(A64Elem(&operand2, (in->Q * elements) + e, esize), esize, in->is_unsigned);
		A64ElemWrite(&result, e, 2U * esize, in->subtract ? (element1 - element2) : (element1 + element2));
	}
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_wide(TargetCoreType *core, const a64_simd_wide_input_type *in)
{
	A64VectorType operand1;
	A64VectorType operand2;
	A64VectorType result;
	Std_ReturnType err;

	if (in->size > 2U) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand1 = A64V(core, in->n);
	operand2 = A64V(core, in->m);
	result = A64SimdWide(in, operand1, operand2);
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	std_bool is_unsigned;
	uint32 Q;
	uint32 size;
	uint32 shift;
	uint32 d;
	uint32 n;
} a64_simd_shift_long_input_type;

/* SSHLL, USHLL, SHLL: Elem[result, e, 2*esize] = Extend(Elem[Vpart[n, part], e, esize]) << shift; */
static inline A64VectorType A64SimdShiftLong(const a64_simd_shift_long_input_type *in, A64VectorType operand)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(FALSE, 0U, in->size);
	A64VectorType result = A64VectorZero();
	uint64 element;
	uint32 e;

	for (e = 0U; e < elements; e++) {
		element = A64Extend(A64Elem(&operand, (in->Q * elements) + e, esize), esize, in->is_unsigned);
		A64ElemWrite(&result, e, 2U * esize, element << in->shift);
	}
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_shift_long(TargetCoreType *core, const a64_simd_shift_long_input_type *in)
{
	A64VectorType operand;
	A64VectorType result;
	Std_ReturnType err;

	if (in->size > 2U) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	result = A64SimdShiftLong(in, operand);
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	std_bool is_unsigned;
	std_bool accumulate;
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
} a64_simd_pair_long_input_type;

/*
 * SADDLP, UADDLP, SADALP, UADALP
 *     if size == '11' then UNDEFINED;
 *     sum = Extend(Elem[operand, 2*e+0, esize]) + Extend(Elem[operand, 2*e+1, esize]);
 *     Elem[result, e, 2*esize] = (if acc then the old element) + sum;
 */
static inline uint64 A64SimdPairLongElement(const a64_simd_pair_long_input_type *in, const A64VectorType *operand,
	const A64VectorType *operand2, uint32 e, uint32 esize)
{
	uint64 sum = A64Extend(A64Elem(operand, 2U * e, esize), esize, in->is_unsigned)
		+ A64Extend(A64Elem(operand, (2U * e) + 1U, esize), esize, in->is_unsigned);

	if (in->accumulate) {
		sum += A64Elem(operand2, e, 2U * esize);
	}
	return sum;
}

static inline Std_ReturnType a64_pseudo_simd_pair_long(TargetCoreType *core, const a64_simd_pair_long_input_type *in)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(FALSE, in->Q, in->size) / 2U;
	A64VectorType operand;
	A64VectorType operand2;
	A64VectorType result = A64VectorZero();
	uint64 sum;
	uint32 e;
	Std_ReturnType err;

	if (in->size > 2U) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	operand2 = A64V(core, in->d);
	for (e = 0U; e < elements; e++) {
		sum = A64SimdPairLongElement(in, &operand, &operand2, e, esize);
		A64ElemWrite(&result, e, 2U * esize, sum);
	}
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	A64IntegerOp op;	/* ADD, MAX or MIN */
	std_bool is_unsigned;
	std_bool is_long;	/* SADDLV, UADDLV: the sum has twice the size */
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
} a64_simd_across_input_type;

/*
 * ADDV, SADDLV, UADDLV, SMAXV, SMINV, UMAXV, UMINV
 *     if size:Q == '100' then UNDEFINED; if size == '11' then UNDEFINED;
 *     V[d, esize] = Reduce(op, operand, esize);
 */
static inline Std_ReturnType a64_pseudo_simd_across(TargetCoreType *core, const a64_simd_across_input_type *in)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(FALSE, in->Q, in->size);
	uint32 rsize = in->is_long ? (2U * esize) : esize;
	std_bool saturated = FALSE;
	A64VectorType operand;
	uint64 result;
	uint64 element;
	uint32 e;
	Std_ReturnType err;

	if ((in->size == 3U) || ((in->size == 2U) && (in->Q == 0U))) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	result = A64Extend(A64Elem(&operand, 0U, esize), esize, in->is_unsigned) & A64Ones(rsize);
	for (e = 1U; e < elements; e++) {
		element = A64Extend(A64Elem(&operand, e, esize), esize, in->is_unsigned) & A64Ones(rsize);
		result = A64IntegerOperation(in->op, result, element, 0U, rsize, in->is_unsigned, &saturated);
	}
	A64VScalarWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	uint32 d;
	uint32 n;
} a64_simd_register_input_type;

/* ADDP (scalar): V[d, 64] = the sum of the two elements */
static inline Std_ReturnType a64_pseudo_simd_addp_scalar(TargetCoreType *core, const a64_simd_register_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	A64VectorType operand = A64V(core, in->n);

	if (err != STD_E_OK) {
		return err;
	}
	A64VScalarWrite(core, in->d, operand.part[0] + operand.part[1]);
	return STD_E_OK;
}

/* ------------------------------------------------------------------ */
/* Floating point: size is 2 or 3, as sz + 2 */

typedef struct {
	A64FPOp op;
	std_bool scalar;
	std_bool pairwise;
	std_bool by_element;
	uint32 index;
	std_bool reserved;	/* sz:L == '11' of the forms by element */
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
	uint32 m;
} a64_simd_fp_input_type;

/* The floating-point instructions on two registers, as a64_pseudo_simd_integer() */
static inline A64VectorType A64SimdFp(const a64_simd_fp_input_type *in, A64VectorType operand1,
	A64VectorType operand2, A64VectorType operand3, uint32 *statusOut)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(in->scalar, in->Q, in->size);
	A64VectorType result = A64VectorZero();
	uint64 element1;
	uint64 element2;
	uint32 e;
	uint32 status = *statusOut;

	for (e = 0U; e < elements; e++) {
		if (in->pairwise) {
			const A64VectorType *source = (e < (elements / 2U)) ? &operand1 : &operand2;
			uint32 pair = 2U * (e % (elements / 2U));

			element1 = A64Elem(source, pair, esize);
			element2 = A64Elem(source, pair + 1U, esize);
		}
		else {
			element1 = A64Elem(&operand1, e, esize);
			element2 = A64Elem(&operand2, in->by_element ? in->index : e, esize);
		}
		A64ElemWrite(&result, e, esize, A64FPOperation(in->op, element1, element2, A64Elem(&operand3, e, esize), esize,
			&status));
	}
	*statusOut = status;
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_fp(TargetCoreType *core, const a64_simd_fp_input_type *in)
{
	A64VectorType operand1;
	A64VectorType operand2;
	A64VectorType operand3;
	A64VectorType result;
	uint32 status;
	Std_ReturnType err;

	if (in->reserved || A64IsReservedArrangement(in->scalar, in->Q, in->size)) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand1 = A64V(core, in->n);
	operand2 = A64V(core, in->m);
	operand3 = A64V(core, in->d);
	status = A64FPStatus(core);
	result = A64SimdFp(in, operand1, operand2, operand3, &status);
	A64VWrite(core, in->d, result);
	A64FPStatusWrite(core, status);
	return STD_E_OK;
}

typedef struct {
	A64FPOp op;		/* CMEQ, CMGE or CMGT */
	std_bool zero_first;	/* FCMLE, FCMLT: 0.0 op element */
	std_bool scalar;
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
} a64_simd_fp_compare_zero_input_type;

/* FCMEQ, FCMGE, FCMGT, FCMLE, FCMLT with #0.0 */
static inline A64VectorType A64SimdFpCompareZero(const a64_simd_fp_compare_zero_input_type *in,
	A64VectorType operand, uint32 *statusOut)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(in->scalar, in->Q, in->size);
	A64VectorType result = A64VectorZero();
	uint64 element;
	uint32 e;
	uint32 status = *statusOut;

	for (e = 0U; e < elements; e++) {
		element = A64Elem(&operand, e, esize);
		A64ElemWrite(&result, e, esize, A64FPOperation(in->op, in->zero_first ? 0U : element, in->zero_first ? element : 0U,
			0U, esize, &status));
	}
	*statusOut = status;
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_fp_compare_zero(TargetCoreType *core,
	const a64_simd_fp_compare_zero_input_type *in)
{
	A64VectorType operand;
	A64VectorType result;
	uint32 status;
	Std_ReturnType err;

	if (A64IsReservedArrangement(in->scalar, in->Q, in->size)) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	status = A64FPStatus(core);
	result = A64SimdFpCompareZero(in, operand, &status);
	A64VWrite(core, in->d, result);
	A64FPStatusWrite(core, status);
	return STD_E_OK;
}

typedef struct {
	A64FPUnaryOp op;
	uint32 rounding;
	std_bool scalar;
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
} a64_simd_fp_unary_input_type;

/* FABS, FNEG, FSQRT, FRINT<r>, FRECPE, FRSQRTE, FRECPX, URECPE, URSQRTE */
static inline A64VectorType A64SimdFpUnary(const a64_simd_fp_unary_input_type *in, A64VectorType operand,
	uint32 *statusOut)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(in->scalar, in->Q, in->size);
	A64VectorType result = A64VectorZero();
	uint32 e;
	uint32 status = *statusOut;

	for (e = 0U; e < elements; e++) {
		A64ElemWrite(&result, e, esize, A64FPUnaryOperation(in->op, A64Elem(&operand, e, esize), in->rounding, esize, &status));
	}
	*statusOut = status;
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_fp_unary(TargetCoreType *core, const a64_simd_fp_unary_input_type *in)
{
	std_bool only_words = (in->op == A64FPUnaryOp_URECPE) || (in->op == A64FPUnaryOp_URSQRTE);
	A64VectorType operand;
	A64VectorType result;
	uint32 status;
	Std_ReturnType err;

	if (A64IsReservedArrangement(in->scalar, in->Q, in->size) || (only_words && (in->size == 3U))) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	status = A64FPStatus(core);
	result = A64SimdFpUnary(in, operand, &status);
	A64VWrite(core, in->d, result);
	A64FPStatusWrite(core, status);
	return STD_E_OK;
}

typedef struct {
	std_bool to_fp;
	std_bool is_unsigned;
	uint32 rounding;
	uint32 fraction_bits;
	std_bool scalar;
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
} a64_simd_fp_integer_input_type;

/*
 * FCVT<r>S, FCVT<r>U, SCVTF, UCVTF of elements, with or without fraction bits
 *     immh of the forms with fraction bits: '000x' and '001x' are UNDEFINED
 */
static inline uint64 A64SimdFpIntegerElement(const a64_simd_fp_integer_input_type *in, uint64 element, uint32 esize, uint32 *status)
{
	if (in->to_fp) {
		return A64FixedToFP(element, esize, esize, in->fraction_bits, in->is_unsigned, status);
	}
	return A64FPToFixed(element, esize, esize, in->fraction_bits, in->is_unsigned,
		A64FPRoundingMode(in->rounding, *status), status);
}

static inline Std_ReturnType a64_pseudo_simd_fp_integer(TargetCoreType *core, const a64_simd_fp_integer_input_type *in)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(in->scalar, in->Q, in->size);
	A64VectorType operand;
	A64VectorType result = A64VectorZero();
	uint64 element;
	uint32 status;
	uint32 e;
	Std_ReturnType err;

	if ((in->size < 2U) || (in->size > 3U) || A64IsReservedArrangement(in->scalar, in->Q, in->size)) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	status = A64FPStatus(core);
	for (e = 0U; e < elements; e++) {
		element = A64Elem(&operand, e, esize);
		element = A64SimdFpIntegerElement(in, element, esize, &status);
		A64ElemWrite(&result, e, esize, element);
	}
	A64VWrite(core, in->d, result);
	A64FPStatusWrite(core, status);
	return STD_E_OK;
}

typedef struct {
	uint32 Q;
	uint32 size;		/* of the shorter elements: 1 or 2 */
	std_bool scalar;
	std_bool round_to_odd;	/* FCVTXN */
	uint32 d;
	uint32 n;
} a64_simd_fp_precision_input_type;

/* FCVTN, FCVTXN: Elem[result, e, esize] = FPConvert(Elem[operand, e, 2*esize], FPCR, esize); into Vpart[d, part] */
static inline A64VectorType A64SimdFcvtn(const a64_simd_fp_precision_input_type *in, A64VectorType operand,
	uint32 *statusOut)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(in->scalar, 0U, in->size);
	A64VectorType result = A64VectorZero();
	uint64 element;
	uint32 e;
	uint32 status = *statusOut;

	for (e = 0U; e < elements; e++) {
		element = A64Elem(&operand, e, 2U * esize);
		if (in->round_to_odd) {
			element = A64FPConvertOdd(element, 2U * esize, esize, &status);
		}
		else {
			element = FPConvert(element, 2U * esize, esize, &status);
		}
		A64ElemWrite(&result, e, esize, element);
	}
	*statusOut = status;
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_fcvtn(TargetCoreType *core, const a64_simd_fp_precision_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	A64VectorType operand = A64V(core, in->n);
	A64VectorType result;
	uint32 status = A64FPStatus(core);

	if (err != STD_E_OK) {
		return err;
	}
	result = A64SimdFcvtn(in, operand, &status);
	A64VPartWrite(core, in->d, in->scalar ? 0U : in->Q, result.part[0]);
	A64FPStatusWrite(core, status);
	return STD_E_OK;
}

/* FCVTL: Elem[result, e, 2*esize] = FPConvert(Elem[Vpart[n, part], e, esize], FPCR, 2*esize); */
static inline A64VectorType A64SimdFcvtl(const a64_simd_fp_precision_input_type *in, A64VectorType operand,
	uint32 *statusOut)
{
	uint32 esize = 8U << in->size;
	uint32 elements = A64Elements(FALSE, 0U, in->size);
	A64VectorType result = A64VectorZero();
	uint32 e;
	uint32 status = *statusOut;

	for (e = 0U; e < elements; e++) {
		A64ElemWrite(&result, e, 2U * esize, FPConvert(A64Elem(&operand, (in->Q * elements) + e, esize), esize, 2U * esize,
			&status));
	}
	*statusOut = status;
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_fcvtl(TargetCoreType *core, const a64_simd_fp_precision_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	A64VectorType operand = A64V(core, in->n);
	A64VectorType result;
	uint32 status = A64FPStatus(core);

	if (err != STD_E_OK) {
		return err;
	}
	result = A64SimdFcvtl(in, operand, &status);
	A64VWrite(core, in->d, result);
	A64FPStatusWrite(core, status);
	return STD_E_OK;
}

typedef struct {
	A64FPOp op;
	uint32 size;
	uint32 elements;	/* 2: a pair, 4: FMAXV and the like */
	uint32 d;
	uint32 n;
} a64_simd_fp_reduce_input_type;

/*
 * FADDP, FMAXP, FMAXNMP, FMINP, FMINNMP (scalar), FMAXV, FMAXNMV, FMINV, FMINNMV
 *     V[d, esize] = Reduce(op, operand, esize);    // op(Reduce(lower half), Reduce(upper half))
 */
static inline Std_ReturnType a64_pseudo_simd_fp_reduce(TargetCoreType *core, const a64_simd_fp_reduce_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	uint32 esize = 8U << in->size;
	A64VectorType operand = A64V(core, in->n);
	uint32 status = A64FPStatus(core);
	uint64 result;
	uint64 upper;

	if (err != STD_E_OK) {
		return err;
	}
	result = A64FPOperation(in->op, A64Elem(&operand, 0U, esize), A64Elem(&operand, 1U, esize), 0U, esize, &status);
	if (in->elements == 4U) {
		upper = A64FPOperation(in->op, A64Elem(&operand, 2U, esize), A64Elem(&operand, 3U, esize), 0U, esize, &status);
		result = A64FPOperation(in->op, result, upper, 0U, esize, &status);
	}
	A64VScalarWrite(core, in->d, result);
	A64FPStatusWrite(core, status);
	return STD_E_OK;
}

/* ------------------------------------------------------------------ */
/* Moves and permutations */

typedef struct {
	std_bool scalar;
	std_bool from_general;
	uint32 Q;
	uint32 imm5;		/* the lowest bit set gives the size, the bits above it the index */
	uint32 d;
	uint32 n;
} a64_simd_dup_input_type;

/* LowestSetBit(imm5<3:0>); 4, which no element has, for zero */
static inline uint32 A64CopySize(uint32 imm5)
{
	uint32 size = 0U;

	while ((size < 4U) && (((imm5 >> size) & 1U) == 0U)) {
		size++;
	}
	return size;
}

/*
 * DUP (element, general; scalar and vector)
 *     size = LowestSetBit(imm5); if size > 3 then UNDEFINED;
 *     if size == 3 && Q == '0' then UNDEFINED;    // vector
 *     index = UInt(imm5<4:size+1>);
 */
static inline Std_ReturnType a64_pseudo_simd_dup(TargetCoreType *core, const a64_simd_dup_input_type *in)
{
	uint32 size = A64CopySize(in->imm5);
	uint32 esize = 8U << size;
	A64VectorType operand;
	A64VectorType result = A64VectorZero();
	uint64 element;
	uint32 e;
	Std_ReturnType err;

	if ((size > 3U) || A64IsReservedArrangement(in->scalar, in->Q, size)) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	if (in->from_general) {
		element = A64XZR(core, in->n, esize);
	}
	else {
		operand = A64V(core, in->n);
		element = A64Elem(&operand, in->imm5 >> (size + 1U), esize);
	}
	for (e = 0U; e < A64Elements(in->scalar, in->Q, size); e++) {
		A64ElemWrite(&result, e, esize, element);
	}
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	std_bool from_general;
	uint32 imm5;
	uint32 imm4;		/* of an element: the source's index */
	uint32 d;
	uint32 n;
} a64_simd_ins_input_type;

/*
 * INS (element, general)
 *     dst_index = UInt(imm5<4:size+1>); src_index = UInt(imm4<3:size>);
 *     Elem[V[d, 128], dst_index, esize] = the element;    // the others stay
 */
static inline Std_ReturnType a64_pseudo_simd_ins(TargetCoreType *core, const a64_simd_ins_input_type *in)
{
	uint32 size = A64CopySize(in->imm5);
	uint32 esize = 8U << size;
	A64VectorType operand;
	A64VectorType result;
	uint64 element;
	Std_ReturnType err;

	if (size > 3U) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	if (in->from_general) {
		element = A64XZR(core, in->n, esize);
	}
	else {
		operand = A64V(core, in->n);
		element = A64Elem(&operand, in->imm4 >> size, esize);
	}
	result = A64V(core, in->d);
	A64ElemWrite(&result, in->imm5 >> (size + 1U), esize, element);
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	std_bool is_signed;
	uint32 regsize;
	uint32 sizes;
	uint32 imm5;
	uint32 d;
	uint32 n;
} a64_simd_to_general_input_type;

/* SMOV, UMOV: X[d, regsize] = Extend(Elem[V[n], index, esize], regsize); */
static inline Std_ReturnType a64_pseudo_simd_to_general(TargetCoreType *core, const a64_simd_to_general_input_type *in)
{
	uint32 size = A64CopySize(in->imm5);
	uint32 esize = 8U << size;
	A64VectorType operand;
	uint64 element;
	Std_ReturnType err;

	if (((in->sizes >> size) & 1U) == 0U) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand = A64V(core, in->n);
	element = A64Elem(&operand, in->imm5 >> (size + 1U), esize);
	A64XZRWrite(core, in->d, in->regsize, A64Extend(element, esize, !in->is_signed));
	return STD_E_OK;
}

typedef enum {
	A64Permutation_UZP = 0,
	A64Permutation_TRN,
	A64Permutation_ZIP,
} A64Permutation;

typedef struct {
	A64Permutation op;
	uint32 part;		/* 0: UZP1, TRN1, ZIP1; 1: UZP2, TRN2, ZIP2 */
	uint32 Q;
	uint32 size;
	uint32 d;
	uint32 n;
	uint32 m;
} a64_simd_permute_input_type;

/*
 * UZP1, UZP2, TRN1, TRN2, ZIP1, ZIP2
 *     UZP: Elem[result, e] = Elem[operandh:operandl, 2*e+part];
 *     TRN: Elem[result, 2*p] = Elem[operand1, 2*p+part]; Elem[result, 2*p+1] = Elem[operand2, 2*p+part];
 *     ZIP: Elem[result, 2*p] = Elem[operand1, base+p]; Elem[result, 2*p+1] = Elem[operand2, base+p];
 *          base = part * pairs;
 */
static inline A64VectorType A64SimdPermute(const a64_simd_permute_input_type *in, A64VectorType operand1,
	A64VectorType operand2)
{
	uint32 esize = 8U << in->size;
	uint32 pairs = A64Elements(FALSE, in->Q, in->size) / 2U;
	A64VectorType result = A64VectorZero();
	uint32 source;
	uint32 p;

	for (p = 0U; p < pairs; p++) {
		source = (in->op == A64Permutation_ZIP) ? ((in->part * pairs) + p) : ((2U * p) + in->part);
		if (in->op == A64Permutation_UZP) {
			A64ElemWrite(&result, p, esize, A64Elem(&operand1, source, esize));
			A64ElemWrite(&result, pairs + p, esize, A64Elem(&operand2, source, esize));
		}
		else {
			A64ElemWrite(&result, 2U * p, esize, A64Elem(&operand1, source, esize));
			A64ElemWrite(&result, (2U * p) + 1U, esize, A64Elem(&operand2, source, esize));
		}
	}
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_permute(TargetCoreType *core, const a64_simd_permute_input_type *in)
{
	A64VectorType operand1;
	A64VectorType operand2;
	A64VectorType result;
	Std_ReturnType err;

	if (A64IsReservedArrangement(FALSE, in->Q, in->size)) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand1 = A64V(core, in->n);
	operand2 = A64V(core, in->m);
	result = A64SimdPermute(in, operand1, operand2);
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	uint32 Q;
	uint32 position;
	uint32 d;
	uint32 n;
	uint32 m;
} a64_simd_extract_input_type;

/*
 * EXT
 *     if Q == '0' && imm4<3> == '1' then UNDEFINED;
 *     V[d, datasize] = (V[m]:V[n])<position+datasize-1:position>;    // position = UInt(imm4) << 3
 */
static inline A64VectorType A64SimdExt(const a64_simd_extract_input_type *in, A64VectorType operand1,
	A64VectorType operand2)
{
	uint32 bytes = 8U << in->Q;
	A64VectorType result = A64VectorZero();
	uint32 source;
	uint32 e;

	for (e = 0U; e < bytes; e++) {
		source = in->position + e;
		A64ElemWrite(&result, e, 8U, (source < bytes) ? A64Elem(&operand1, source, 8U) : A64Elem(&operand2, source - bytes, 8U));
	}
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_ext(TargetCoreType *core, const a64_simd_extract_input_type *in)
{
	uint32 bytes = 8U << in->Q;
	A64VectorType operand1;
	A64VectorType operand2;
	A64VectorType result;
	Std_ReturnType err;

	if (in->position >= bytes) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	operand1 = A64V(core, in->n);
	operand2 = A64V(core, in->m);
	result = A64SimdExt(in, operand1, operand2);
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef struct {
	std_bool extension;	/* TBX: an index outside the table keeps the old byte */
	uint32 registers;	/* 1 to 4 */
	uint32 Q;
	uint32 d;
	uint32 n;
	uint32 m;
} a64_simd_table_input_type;

/*
 * TBL, TBX
 *     table = V[n], V[(n+1) MOD 32], ...;
 *     result = if is_tbl then Zeros() else V[d, datasize];
 *     index = UInt(Elem[indices, i, 8]);
 *     if index < 16 * regs then Elem[result, i, 8] = Elem[table, index, 8];
 */
static inline Std_ReturnType a64_pseudo_simd_table(TargetCoreType *core, const a64_simd_table_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	A64VectorType table[4];
	A64VectorType indices = A64V(core, in->m);
	A64VectorType old = A64V(core, in->d);
	A64VectorType result = A64VectorZero();
	uint32 index;
	uint32 i;

	if (err != STD_E_OK) {
		return err;
	}
	for (i = 0U; i < in->registers; i++) {
		table[i] = A64V(core, (in->n + i) % 32U);
	}
	for (i = 0U; i < (8U << in->Q); i++) {
		index = (uint32)A64Elem(&indices, i, 8U);
		if (index < (16U * in->registers)) {
			A64ElemWrite(&result, i, 8U, A64Elem(&table[index / 16U], index % 16U, 8U));
		}
		else if (in->extension) {
			A64ElemWrite(&result, i, 8U, A64Elem(&old, i, 8U));
		}
	}
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

typedef enum {
	A64ImmediateOp_MOVI = 0,
	A64ImmediateOp_MVNI,
	A64ImmediateOp_ORR,
	A64ImmediateOp_BIC,
} A64ImmediateOp;

typedef struct {
	A64ImmediateOp operation;
	uint32 Q;		/* 0 for the scalar MOVI too */
	uint32 op;
	uint32 cmode;
	uint32 imm8;
	uint32 d;
} a64_simd_imm_input_type;

/*
 * MOVI, MVNI, ORR, BIC (vector, immediate), FMOV (vector, immediate)
 *     imm64 = AdvSIMDExpandImm(op, cmode, a:b:c:d:e:f:g:h);
 *     MOVI: result = imm; MVNI: NOT(imm); ORR: V[d] OR imm; BIC: V[d] AND NOT(imm);
 */
static inline A64VectorType A64SimdImm(const a64_simd_imm_input_type *in, A64VectorType old)
{
	uint64 immediate = A64ExpandImm(in->op, in->cmode, in->imm8);
	A64VectorType result = A64VectorZero();
	uint32 i;

	for (i = 0U; i <= in->Q; i++) {
		switch (in->operation) {
		case A64ImmediateOp_MOVI:
			result.part[i] = immediate;
			break;
		case A64ImmediateOp_MVNI:
			result.part[i] = ~immediate;
			break;
		case A64ImmediateOp_ORR:
			result.part[i] = old.part[i] | immediate;
			break;
		default:
			result.part[i] = old.part[i] & ~immediate;
			break;
		}
	}
	return result;
}

static inline Std_ReturnType a64_pseudo_simd_imm(TargetCoreType *core, const a64_simd_imm_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);
	A64VectorType old = A64V(core, in->d);
	A64VectorType result;

	if (err != STD_E_OK) {
		return err;
	}
	result = A64SimdImm(in, old);
	A64VWrite(core, in->d, result);
	return STD_E_OK;
}

#endif /* ARM_COMMON_A64_PSEUDO_SIMD_H */
