/*
 * The A64 SIMD instructions (a64_pseudo_simd.h) and the loads and stores of
 * the SIMD&FP registers (a64_pseudo_simd_ls.h) through the test profile. The
 * expected values are worked out by hand from the Arm ARM; the targets
 * compare every instruction with QEMU and a processor.
 */
#include "arm_common/a64_pseudo_simd.h"
#include "arm_common/a64_pseudo_simd_ls.h"
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(actual, expected) check(__LINE__, #actual, (uint64)(actual), (uint64)(expected))
/* V[n] */
#define CHECK_V(n, high, low) do { CHECK(core.v[n].part[1], high); CHECK(core.v[n].part[0], low); } while (0)

static void check(int line, const char *text, uint64 actual, uint64 expected)
{
	if (actual != expected) {
		printf("line %d: %s = 0x%llx, expected 0x%llx\n", line, text, actual, expected);
		failures++;
	}
}

#define REG(name) core.sysreg[A64_SYSREG_ ## name]
#define F32_1 0x3F800000U
#define OLD 0xAAAAAAAAAAAAAAAAU
#define IOC 1U
#define IXC 16U

static A64VectorType vector(uint64 high, uint64 low)
{
	A64VectorType v = { { low, high } };

	return v;
}

/* EL1 with SIMD on: v0 is the destination, v1 and v2 count bytes */
static TargetCoreType simd_core(void)
{
	TargetCoreType core;
	uint32 i;

	memset(&core, 0, sizeof(core));
	core.pc = 0x4000U;
	core.pstate.el = 1U;
	core.pstate.sp = 1U;
	REG(CPACR_EL1) = 3U << 20U;
	core.v[0] = vector(OLD, OLD);
	core.v[1] = vector(0x0F0E0D0C0B0A0908U, 0x0706050403020100U);
	core.v[2] = vector(0x1F1E1D1C1B1A1918U, 0x1716151413121110U);
	for (i = 0U; i < TEST_MEMORY_SIZE; i++) {
		core.memory[i] = (uint8)(0x80U + i);
	}
	core.x[1] = TEST_MEMORY;
	core.x[2] = 0x100U;
	return core;
}

static void test_integer_operations(void)
{
	static const struct {
		A64IntegerOp op;
		std_bool is_unsigned;
		uint32 a;
		uint32 b;
		uint32 d;
		uint32 result;
		std_bool saturated;
	} cases[] = {
		{ A64IntegerOp_ADD, FALSE, 0xFFU, 2U, 0U, 1U, FALSE },
		{ A64IntegerOp_SUB, FALSE, 1U, 2U, 0U, 0xFFU, FALSE },
		{ A64IntegerOp_MUL, FALSE, 0x10U, 0x11U, 0U, 0x10U, FALSE },
		{ A64IntegerOp_MLA, FALSE, 3U, 4U, 5U, 17U, FALSE },
		{ A64IntegerOp_MLS, FALSE, 3U, 4U, 5U, 0xF9U, FALSE },
		{ A64IntegerOp_PMUL, FALSE, 3U, 3U, 0U, 5U, FALSE },
		{ A64IntegerOp_HADD, FALSE, 0x80U, 0xFFU, 0U, 0xBFU, FALSE },
		{ A64IntegerOp_HADD, TRUE, 0x80U, 0xFFU, 0U, 0xBFU, FALSE },
		{ A64IntegerOp_RHADD, TRUE, 0xFFU, 0xFEU, 0U, 0xFFU, FALSE },
		{ A64IntegerOp_HSUB, TRUE, 0U, 1U, 0U, 0xFFU, FALSE },
		{ A64IntegerOp_QADD, FALSE, 0x7FU, 1U, 0U, 0x7FU, TRUE },
		{ A64IntegerOp_QADD, FALSE, 0x80U, 0xFFU, 0U, 0x80U, TRUE },
		{ A64IntegerOp_QADD, TRUE, 0xFFU, 1U, 0U, 0xFFU, TRUE },
		{ A64IntegerOp_QSUB, TRUE, 0U, 1U, 0U, 0U, TRUE },
		{ A64IntegerOp_QSUB, FALSE, 0x80U, 1U, 0U, 0x80U, TRUE },
		{ A64IntegerOp_CMGT, FALSE, 1U, 0xFFU, 0U, 0xFFU, FALSE },
		{ A64IntegerOp_CMGT, TRUE, 1U, 0xFFU, 0U, 0U, FALSE },
		{ A64IntegerOp_CMGE, FALSE, 1U, 1U, 0U, 0xFFU, FALSE },
		{ A64IntegerOp_CMEQ, FALSE, 1U, 1U, 0U, 0xFFU, FALSE },
		{ A64IntegerOp_CMTST, FALSE, 1U, 2U, 0U, 0U, FALSE },
		{ A64IntegerOp_SHL, FALSE, 0x81U, 1U, 0U, 2U, FALSE },
		{ A64IntegerOp_SHL, FALSE, 0x81U, 0xFFU, 0U, 0xC0U, FALSE },
		{ A64IntegerOp_SHL, TRUE, 0x81U, 0x80U, 0U, 0U, FALSE },
		{ A64IntegerOp_QSHL, FALSE, 0x40U, 1U, 0U, 0x7FU, TRUE },
		{ A64IntegerOp_QSHL, TRUE, 0x80U, 100U, 0U, 0xFFU, TRUE },
		{ A64IntegerOp_QSHL, TRUE, 0U, 100U, 0U, 0U, FALSE },
		{ A64IntegerOp_QSHL, TRUE, 0x40U, 1U, 0U, 0x80U, FALSE },
		{ A64IntegerOp_RSHL, TRUE, 0xFFU, 0xF8U, 0U, 1U, FALSE },
		{ A64IntegerOp_QRSHL, FALSE, 3U, 0xFFU, 0U, 2U, FALSE },
		{ A64IntegerOp_MAX, FALSE, 0x80U, 1U, 0U, 1U, FALSE },
		{ A64IntegerOp_MIN, TRUE, 0x80U, 1U, 0U, 1U, FALSE },
		{ A64IntegerOp_ABD, FALSE, 0x80U, 0x7FU, 0U, 0xFFU, FALSE },
		{ A64IntegerOp_ABA, TRUE, 1U, 3U, 4U, 6U, FALSE },
		{ A64IntegerOp_ABD, TRUE, 3U, 1U, 0U, 2U, FALSE },
		{ A64IntegerOp_CMGT, FALSE, 0xFFU, 1U, 0U, 0U, FALSE },
		{ A64IntegerOp_CMGE, TRUE, 1U, 0xFFU, 0U, 0U, FALSE },
		{ A64IntegerOp_CMEQ, FALSE, 1U, 2U, 0U, 0U, FALSE },
		{ A64IntegerOp_CMTST, FALSE, 3U, 2U, 0U, 0xFFU, FALSE },
		{ A64IntegerOp_SHL, TRUE, 0x81U, 8U, 0U, 0U, FALSE },
		{ A64IntegerOp_SHL, FALSE, 0x81U, 0x80U, 0U, 0xFFU, FALSE },
		{ A64IntegerOp_QSHL, FALSE, 0x80U, 1U, 0U, 0x80U, TRUE },
		{ A64IntegerOp_QSHL, FALSE, 1U, 100U, 0U, 0x7FU, TRUE },
		{ A64IntegerOp_QSHL, FALSE, 0U, 100U, 0U, 0U, FALSE },
		{ A64IntegerOp_QRSHL, TRUE, 0x40U, 1U, 0U, 0x80U, FALSE },
		{ A64IntegerOp_MAX, FALSE, 1U, 0x80U, 0U, 1U, FALSE },
		{ A64IntegerOp_MAX, TRUE, 1U, 0x80U, 0U, 0x80U, FALSE },
		{ A64IntegerOp_MIN, FALSE, 1U, 0x80U, 0U, 0x80U, FALSE },
		{ A64IntegerOp_QADD, FALSE, 1U, 1U, 0U, 2U, FALSE },
		{ A64IntegerOp_QADD, TRUE, 1U, 1U, 0U, 2U, FALSE },
		{ A64IntegerOp_QSUB, TRUE, 2U, 1U, 0U, 1U, FALSE },
	};
	static const struct {
		A64UnaryOp op;
		uint32 a;
		uint32 d;
		uint32 result;
		std_bool saturated;
	} unary[] = {
		{ A64UnaryOp_ABS, 0x80U, 0U, 0x80U, FALSE }, { A64UnaryOp_NEG, 1U, 0U, 0xFFU, FALSE },
		{ A64UnaryOp_QABS, 0x80U, 0U, 0x7FU, TRUE }, { A64UnaryOp_QNEG, 0x80U, 0U, 0x7FU, TRUE },
		{ A64UnaryOp_QABS, 0xFFU, 0U, 1U, FALSE }, { A64UnaryOp_QNEG, 1U, 0U, 0xFFU, FALSE },
		{ A64UnaryOp_CLS, 0xF0U, 0U, 3U, FALSE }, { A64UnaryOp_CLZ, 0U, 0U, 8U, FALSE },
		{ A64UnaryOp_CNT, 0xF1U, 0U, 5U, FALSE }, { A64UnaryOp_NOT, 0xF1U, 0U, 0x0EU, FALSE },
		{ A64UnaryOp_RBIT, 0x81U, 0U, 0x81U, FALSE }, { A64UnaryOp_RBIT, 0x01U, 0U, 0x80U, FALSE },
		{ A64UnaryOp_SUQADD, 0xFFU, 0x80U, 0x7FU, FALSE }, { A64UnaryOp_SUQADD, 0xFFU, 1U, 0x7FU, TRUE },
		{ A64UnaryOp_USQADD, 0xFFU, 0U, 0U, TRUE }, { A64UnaryOp_USQADD, 1U, 0xFFU, 0xFFU, TRUE },
		{ A64UnaryOp_USQADD, 0xFFU, 5U, 4U, FALSE },
		{ A64UnaryOp_CMGT0, 0U, 0U, 0U, FALSE }, { A64UnaryOp_CMGE0, 0U, 0U, 0xFFU, FALSE },
		{ A64UnaryOp_CMEQ0, 0U, 0U, 0xFFU, FALSE }, { A64UnaryOp_CMLE0, 0x80U, 0U, 0xFFU, FALSE },
		{ A64UnaryOp_CMLT0, 1U, 0U, 0U, FALSE }, { A64UnaryOp_CMLT0, 0x80U, 0U, 0xFFU, FALSE },
		{ A64UnaryOp_CMGT0, 1U, 0U, 0xFFU, FALSE }, { A64UnaryOp_CMGE0, 0x80U, 0U, 0U, FALSE },
		{ A64UnaryOp_CMEQ0, 1U, 0U, 0U, FALSE }, { A64UnaryOp_CMLE0, 1U, 0U, 0U, FALSE },
		{ A64UnaryOp_ABS, 1U, 0U, 1U, FALSE }, { A64UnaryOp_CLZ, 0x10U, 0U, 3U, FALSE },
	};
	std_bool saturated;
	uint64 result;
	uint32 i;

	for (i = 0U; i < (sizeof(cases) / sizeof(cases[0])); i++) {
		saturated = FALSE;
		result = A64IntegerOperation(cases[i].op, cases[i].a, cases[i].b, cases[i].d, 8U, cases[i].is_unsigned, &saturated);
		if ((result != cases[i].result) || (saturated != cases[i].saturated)) {
			printf("integer case %u: 0x%llx saturated %u\n", i, result, (uint32)saturated);
			failures++;
		}
	}
	for (i = 0U; i < (sizeof(unary) / sizeof(unary[0])); i++) {
		saturated = FALSE;
		result = A64UnaryOperation(unary[i].op, unary[i].a, unary[i].d, 8U, &saturated);
		if ((result != unary[i].result) || (saturated != unary[i].saturated)) {
			printf("unary case %u: 0x%llx saturated %u\n", i, result, (uint32)saturated);
			failures++;
		}
	}
	saturated = FALSE;
	CHECK(A64IntegerOperation(A64IntegerOp_QDMULH, 0x4000U, 0x4000U, 0U, 16U, FALSE, &saturated), 0x2000U);
	CHECK(A64IntegerOperation(A64IntegerOp_QDMULH, 0x8000U, 0x4000U, 0U, 16U, FALSE, &saturated), 0xC000U);
	CHECK(A64IntegerOperation(A64IntegerOp_QRDMULH, 1U, 0x4000U, 0U, 16U, FALSE, &saturated), 1U);
	CHECK(saturated, FALSE);
	CHECK(A64IntegerOperation(A64IntegerOp_QDMULH, 0x8000U, 0x8000U, 0U, 16U, FALSE, &saturated), 0x7FFFU);
	CHECK(saturated, TRUE);
	saturated = FALSE;
	CHECK(A64IntegerOperation(A64IntegerOp_QADD, 0x7FFFFFFFFFFFFFFFU, 1U, 0U, 64U, FALSE, &saturated), 0x7FFFFFFFFFFFFFFFU);
	CHECK(saturated, TRUE);
	saturated = FALSE;
	CHECK(A64IntegerOperation(A64IntegerOp_QADD, ~0ULL, 1U, 0U, 64U, TRUE, &saturated), ~0ULL);
	CHECK(saturated, TRUE);
	saturated = FALSE;
	CHECK(A64IntegerOperation(A64IntegerOp_QADD, 0x8000000000000000U, ~0ULL, 0U, 64U, FALSE, &saturated), 0x8000000000000000U);
	CHECK(saturated, TRUE);
	saturated = FALSE;
	CHECK(A64IntegerOperation(A64IntegerOp_QSUB, 0x7FFFFFFFFFFFFFFFU, ~0ULL, 0U, 64U, FALSE, &saturated), 0x7FFFFFFFFFFFFFFFU);
	CHECK(saturated, TRUE);
	saturated = FALSE;
	CHECK(A64IntegerOperation(A64IntegerOp_QSUB, 1U, 2U, 0U, 64U, TRUE, &saturated), 0U);
	CHECK(saturated, TRUE);
	/* URSHL of 64 bits by -64: the rounding carry alone is left */
	CHECK(A64IntegerOperation(A64IntegerOp_RSHL, 0x8000000000000000U, 0xC0U, 0U, 64U, TRUE, &saturated), 1U);
	CHECK(A64IntegerOperation(A64IntegerOp_RSHL, 0x8000000000000000U, 0xC0U, 0U, 64U, FALSE, &saturated), 0U);
}

static void test_long_operations(void)
{
	static const struct {
		A64LongOp op;
		std_bool is_unsigned;
		uint32 a;
		uint32 b;
		uint32 d;
		uint32 result;
		std_bool saturated;
	} cases[] = {
		{ A64LongOp_ADDL, FALSE, 0xFFFFU, 1U, 0U, 0U, FALSE }, { A64LongOp_ADDL, TRUE, 0xFFFFU, 1U, 0U, 0x10000U, FALSE },
		{ A64LongOp_SUBL, TRUE, 0U, 1U, 0U, 0xFFFFFFFFU, FALSE }, { A64LongOp_ABDL, FALSE, 0x8000U, 0x7FFFU, 0U, 0xFFFFU, FALSE },
		{ A64LongOp_ABAL, TRUE, 1U, 3U, 5U, 7U, FALSE }, { A64LongOp_MULL, FALSE, 0xFFFFU, 2U, 0U, 0xFFFFFFFEU, FALSE },
		{ A64LongOp_MULL, TRUE, 0xFFFFU, 2U, 0U, 0x1FFFEU, FALSE }, { A64LongOp_MLAL, FALSE, 3U, 4U, 5U, 17U, FALSE },
		{ A64LongOp_MLSL, FALSE, 3U, 4U, 12U, 0U, FALSE }, { A64LongOp_QDMULL, FALSE, 3U, 4U, 0U, 24U, FALSE },
		{ A64LongOp_QDMULL, FALSE, 0x8000U, 0x8000U, 0U, 0x7FFFFFFFU, TRUE },
		{ A64LongOp_QDMLAL, FALSE, 1U, 1U, 0x7FFFFFFFU, 0x7FFFFFFFU, TRUE },
		{ A64LongOp_QDMULL, FALSE, 0x8000U, 1U, 0U, 0xFFFF0000U, FALSE },
		{ A64LongOp_QDMLSL, FALSE, 1U, 1U, 5U, 3U, FALSE },
	};
	std_bool saturated;
	uint64 result;
	uint32 i;

	for (i = 0U; i < (sizeof(cases) / sizeof(cases[0])); i++) {
		saturated = FALSE;
		result = A64LongOperation(cases[i].op, cases[i].a, cases[i].b, cases[i].d, 16U, cases[i].is_unsigned, &saturated);
		if ((result != cases[i].result) || (saturated != cases[i].saturated)) {
			printf("long case %u: 0x%llx saturated %u\n", i, result, (uint32)saturated);
			failures++;
		}
	}
	CHECK(A64LongOperation(A64LongOp_PMULL, 0xFFU, 0xFFU, 0U, 8U, FALSE, &saturated), 0x5555U);
}

static void test_integer(void)
{
	TargetCoreType core = simd_core();
	a64_simd_integer_input_type add = { A64IntegerOp_ADD, FALSE, FALSE, FALSE, FALSE, 0U, 0xFU, 0U, 1U, 0U, 1U, 2U };
	a64_simd_logical_input_type logical = { A64VectorLogic_AND, 0U, 0U, 1U, 2U };
	static const uint64 logicals[8] = { 0x07U & 0x17U, 0U, 0x17U, 0xEFU, 0x10U, 0x17U, 0xAFU, 0x02U };
	a64_simd_unary_input_type unary = { A64UnaryOp_NEG, FALSE, 0xFU, 1U, 2U, 0U, 1U };
	a64_simd_reverse_input_type reverse = { 64U, 1U, 1U, 0U, 1U };
	uint32 i;

	CHECK(a64_pseudo_simd_integer(&core, &add), STD_E_OK);
	CHECK_V(0U, 0U, 0x1E1C1A1816141210U);
	add.pairwise = TRUE;
	add.Q = 1U;
	CHECK(a64_pseudo_simd_integer(&core, &add), STD_E_OK);
	CHECK_V(0U, 0x3C3A34322C2A2422U, 0x1C1A14120C0A0402U);
	add.pairwise = FALSE;
	add.by_element = TRUE;
	add.index = 7U;
	CHECK(a64_pseudo_simd_integer(&core, &add), STD_E_OK);
	CHECK_V(0U, 0x2E2C2C2A2A282826U, 0x262424222220201EU);
	add.sizes = 0xDU;
	CHECK(a64_pseudo_simd_integer(&core, &add), STD_E_DECODE);
	add.sizes = 0xFU;
	add.size = 3U;
	add.Q = 0U;
	CHECK(a64_pseudo_simd_integer(&core, &add), STD_E_DECODE);

	/* The low byte of n is 0x07 below, of m 0x17, of d 0xAA */
	core.v[1].part[0] = 0x07U;
	core.v[2].part[0] = 0x17U;
	for (i = 0U; i < 8U; i++) {
		core.v[0] = vector(OLD, 0xAAU);
		logical.op = (A64VectorLogic)i;
		CHECK(a64_pseudo_simd_logical(&core, &logical), STD_E_OK);
		CHECK(core.v[0].part[1], 0U);
		CHECK(core.v[0].part[0] & 0xFFU, logicals[i]);
	}

	core = simd_core();
	CHECK(a64_pseudo_simd_unary(&core, &unary), STD_E_OK);
	CHECK_V(0U, 0xF0F1F2F4F4F5F6F8U, 0xF8F9FAFCFCFDFF00U);
	unary.op = A64UnaryOp_QABS;
	core.v[1].part[0] = 0x80000000U;
	CHECK(a64_pseudo_simd_unary(&core, &unary), STD_E_OK);
	CHECK(REG(FPSR), A64_FPSR_QC);
	unary.sizes = 1U;
	CHECK(a64_pseudo_simd_unary(&core, &unary), STD_E_DECODE);

	core = simd_core();
	CHECK(a64_pseudo_simd_reverse(&core, &reverse), STD_E_OK);
	CHECK_V(0U, 0x09080B0A0D0C0F0EU, 0x0100030205040706U);
	reverse.size = 3U;
	CHECK(a64_pseudo_simd_reverse(&core, &reverse), STD_E_DECODE);
}

static void test_shifts(void)
{
	/* 0x81 and #3 to the right, or #1 to the left, in bytes; the old byte is 0xAA */
	static const struct {
		A64ShiftOp op;
		std_bool is_unsigned;
		std_bool rounding;
		std_bool accumulate;
		uint32 immediate;	/* immh:immb */
		uint32 result;
		std_bool saturated;
	} cases[] = {
		{ A64ShiftOp_SHR, FALSE, FALSE, FALSE, 13U, 0xF0U, FALSE }, { A64ShiftOp_SHR, TRUE, FALSE, FALSE, 13U, 0x10U, FALSE },
		{ A64ShiftOp_SHR, TRUE, TRUE, FALSE, 15U, 0x41U, FALSE }, { A64ShiftOp_SHR, TRUE, FALSE, TRUE, 13U, 0xBAU, FALSE },
		{ A64ShiftOp_SHR, TRUE, TRUE, FALSE, 8U, 1U, FALSE }, { A64ShiftOp_SHL, FALSE, FALSE, FALSE, 9U, 2U, FALSE },
		{ A64ShiftOp_QSHL, FALSE, FALSE, FALSE, 9U, 0x80U, TRUE }, { A64ShiftOp_QSHL, TRUE, FALSE, FALSE, 9U, 0xFFU, TRUE },
		{ A64ShiftOp_QSHLU, FALSE, FALSE, FALSE, 9U, 0U, TRUE }, { A64ShiftOp_SRI, FALSE, FALSE, FALSE, 13U, 0xB0U, FALSE },
		{ A64ShiftOp_SRI, FALSE, FALSE, FALSE, 8U, 0xAAU, FALSE }, { A64ShiftOp_SLI, FALSE, FALSE, FALSE, 9U, 2U, FALSE },
	};
	TargetCoreType core = simd_core();
	a64_simd_shift_input_type shift = { A64ShiftOp_SHL, FALSE, FALSE, FALSE, TRUE, 0x8U, 0U, 8U, 4U, 0U, 1U };
	a64_simd_shift_long_input_type longer = { FALSE, 1U, 0U, 1U, 0U, 1U };
	uint32 i;

	for (i = 0U; i < (sizeof(cases) / sizeof(cases[0])); i++) {
		a64_simd_shift_input_type in = { cases[i].op, cases[i].is_unsigned, cases[i].rounding, cases[i].accumulate, FALSE, 0xFU,
			0U, cases[i].immediate >> 3U, cases[i].immediate & 7U, 0U, 1U };

		core = simd_core();
		core.v[1].part[0] = 0x8181818181818181U;
		CHECK(a64_pseudo_simd_shift(&core, &in), STD_E_OK);
		CHECK_V(0U, 0U, cases[i].result * 0x0101010101010101U);
		CHECK(REG(FPSR), cases[i].saturated ? A64_FPSR_QC : 0U);
	}
	core = simd_core();
	CHECK(a64_pseudo_simd_shift(&core, &shift), STD_E_OK);		/* SHL d0, d1, #4 */
	CHECK_V(0U, 0U, 0x7060504030201000U);
	shift.op = A64ShiftOp_QSHLU;
	CHECK(a64_pseudo_simd_shift(&core, &shift), STD_E_OK);		/* SQSHLU d0, d1, #4 */
	CHECK_V(0U, 0U, 0x7060504030201000U);
	CHECK(REG(FPSR), 0U);
	shift.immh = 4U;		/* no scalar of 32 bits */
	CHECK(a64_pseudo_simd_shift(&core, &shift), STD_E_DECODE);
	shift.immh = 0U;
	CHECK(a64_pseudo_simd_shift(&core, &shift), STD_E_DECODE);
	shift.immh = 8U;
	shift.scalar = FALSE;
	CHECK(a64_pseudo_simd_shift(&core, &shift), STD_E_DECODE);

	core.v[1].part[1] = 0x80U;
	CHECK(a64_pseudo_simd_shift_long(&core, &longer), STD_E_OK);
	CHECK_V(0U, 0U, 0xFF00U);
	longer.is_unsigned = TRUE;
	CHECK(a64_pseudo_simd_shift_long(&core, &longer), STD_E_OK);
	CHECK_V(0U, 0U, 0x100U);
	longer.size = 3U;
	CHECK(a64_pseudo_simd_shift_long(&core, &longer), STD_E_DECODE);
}

static void test_narrow_and_long(void)
{
	TargetCoreType core = simd_core();
	a64_simd_narrow_input_type narrow = { A64Narrow_TRUNCATE, FALSE, FALSE, 1U, 1U, 0U, 0U, 1U };
	a64_simd_high_narrow_input_type high = { FALSE, TRUE, 0U, 1U, 0U, 1U, 2U };
	a64_simd_long_input_type longer = { A64LongOp_MULL, TRUE, FALSE, FALSE, 0U, 7U, 1U, 2U, 0U, 1U, 2U };
	a64_simd_wide_input_type wide = { FALSE, FALSE, 1U, 2U, 0U, 1U, 2U };
	a64_simd_pair_long_input_type pair = { TRUE, TRUE, 0U, 2U, 0U, 1U };
	a64_simd_across_input_type across = { A64IntegerOp_ADD, TRUE, TRUE, 1U, 0U, 0U, 1U };
	a64_simd_register_input_type addp = { 0U, 1U };

	CHECK(a64_pseudo_simd_narrow(&core, &narrow), STD_E_OK);
	CHECK_V(0U, 0x0D0C090805040100U, OLD);
	narrow.Q = 0U;
	CHECK(a64_pseudo_simd_narrow(&core, &narrow), STD_E_OK);
	CHECK_V(0U, 0U, 0x0D0C090805040100U);
	core.v[1] = vector(0U, 0xFFFFFFFFFFFF8000U);
	narrow.scalar = TRUE;
	narrow.size = 1U;
	narrow.narrow = A64Narrow_SIGNED;
	CHECK(a64_pseudo_simd_narrow(&core, &narrow), STD_E_OK);
	CHECK_V(0U, 0U, 0x8000U);
	CHECK(REG(FPSR), 0U);
	narrow.narrow = A64Narrow_SIGNED_TO_UNSIGNED;
	CHECK(a64_pseudo_simd_narrow(&core, &narrow), STD_E_OK);
	CHECK_V(0U, 0U, 0U);
	CHECK(REG(FPSR), A64_FPSR_QC);
	REG(FPSR) = 0U;
	narrow.narrow = A64Narrow_UNSIGNED;
	narrow.shift = 4U;
	CHECK(a64_pseudo_simd_narrow(&core, &narrow), STD_E_OK);
	CHECK_V(0U, 0U, 0xFFFFU);
	CHECK(REG(FPSR), A64_FPSR_QC);
	core.v[1].part[0] = 0x7FFFFFFFU;
	narrow.narrow = A64Narrow_SIGNED;
	narrow.shift = 0U;
	core.v[1].part[0] = 0x80000000U;
	CHECK(a64_pseudo_simd_narrow(&core, &narrow), STD_E_OK);
	CHECK_V(0U, 0U, 0x8000U);
	core.v[1].part[0] = 0x7FFFFFFFU;
	CHECK(a64_pseudo_simd_narrow(&core, &narrow), STD_E_OK);
	CHECK_V(0U, 0U, 0x7FFFU);
	core.v[1].part[0] = 0x18U;
	narrow.narrow = A64Narrow_SIGNED_TO_UNSIGNED;
	narrow.shift = 4U;
	narrow.rounding = TRUE;
	CHECK(a64_pseudo_simd_narrow(&core, &narrow), STD_E_OK);
	CHECK_V(0U, 0U, 2U);
	core.v[1].part[0] = 0x7FFFFFFFU;
	CHECK(a64_pseudo_simd_narrow(&core, &narrow), STD_E_OK);
	CHECK_V(0U, 0U, 0xFFFFU);
	narrow.size = 3U;
	CHECK(a64_pseudo_simd_narrow(&core, &narrow), STD_E_DECODE);

	core = simd_core();
	core.v[1] = vector(0U, 0x0000800000007FFFU);
	core.v[2] = vector(0U, 0U);
	CHECK(a64_pseudo_simd_high_narrow(&core, &high), STD_E_OK);
	CHECK_V(0U, 0U, 0x10000U);
	high.subtract = TRUE;
	high.rounding = FALSE;
	high.Q = 1U;
	core.v[2].part[0] = 0x8000U;
	CHECK(a64_pseudo_simd_high_narrow(&core, &high), STD_E_OK);
	CHECK_V(0U, 0xFFFFU, 0x10000U);
	high.size = 3U;
	CHECK(a64_pseudo_simd_high_narrow(&core, &high), STD_E_DECODE);

	core = simd_core();
	core.v[1] = vector(0x0000000300000002U, 0x0000000500000004U);
	core.v[2] = vector(0x00000007FFFFFFFFU, 0x0000000B0000000AU);
	CHECK(a64_pseudo_simd_long(&core, &longer), STD_E_OK);
	CHECK_V(0U, 21U, 0x1FFFFFFFEU);
	longer.by_element = TRUE;
	longer.index = 1U;
	longer.Q = 0U;
	CHECK(a64_pseudo_simd_long(&core, &longer), STD_E_OK);
	CHECK_V(0U, 55U, 44U);
	longer.scalar = TRUE;
	longer.op = A64LongOp_QDMLAL;
	core.v[0].part[0] = 0x7FFFFFFFFFFFFFFFU;
	CHECK(a64_pseudo_simd_long(&core, &longer), STD_E_OK);
	CHECK_V(0U, 0U, 0x7FFFFFFFFFFFFFFFU);
	CHECK(REG(FPSR), A64_FPSR_QC);
	longer.size = 3U;
	CHECK(a64_pseudo_simd_long(&core, &longer), STD_E_DECODE);

	CHECK(a64_pseudo_simd_wide(&core, &wide), STD_E_OK);
	CHECK_V(0U, 0x0000000300000009U, 0x0000000500000003U);
	wide.subtract = TRUE;
	wide.Q = 0U;
	CHECK(a64_pseudo_simd_wide(&core, &wide), STD_E_OK);
	CHECK_V(0U, 0x00000002FFFFFFF7U, 0x00000004FFFFFFFAU);
	wide.size = 3U;
	CHECK(a64_pseudo_simd_wide(&core, &wide), STD_E_DECODE);

	core.v[0] = vector(OLD, 100U);
	CHECK(a64_pseudo_simd_pair_long(&core, &pair), STD_E_OK);
	CHECK_V(0U, 0U, 109U);
	pair.accumulate = FALSE;
	CHECK(a64_pseudo_simd_pair_long(&core, &pair), STD_E_OK);
	CHECK_V(0U, 0U, 9U);
	pair.size = 3U;
	CHECK(a64_pseudo_simd_pair_long(&core, &pair), STD_E_DECODE);

	core = simd_core();
	CHECK(a64_pseudo_simd_across(&core, &across), STD_E_OK);
	CHECK_V(0U, 0U, 120U);
	across.is_long = FALSE;
	across.is_unsigned = FALSE;
	across.op = A64IntegerOp_MIN;
	core.v[1].part[1] = 0x8000000000000000U;
	CHECK(a64_pseudo_simd_across(&core, &across), STD_E_OK);
	CHECK_V(0U, 0U, 0x80U);
	across.size = 2U;
	across.Q = 0U;
	CHECK(a64_pseudo_simd_across(&core, &across), STD_E_DECODE);
	across.size = 3U;
	across.Q = 1U;
	CHECK(a64_pseudo_simd_across(&core, &across), STD_E_DECODE);
	core.v[1] = vector(~0ULL, 3U);
	CHECK(a64_pseudo_simd_addp_scalar(&core, &addp), STD_E_OK);
	CHECK_V(0U, 0U, 2U);
}

static void test_fp(void)
{
	TargetCoreType core = simd_core();
	a64_simd_fp_input_type add = { A64FPOp_ADD, FALSE, FALSE, FALSE, 0U, FALSE, 1U, 2U, 0U, 1U, 2U };
	a64_simd_fp_compare_zero_input_type compare = { A64FPOp_CMGT, FALSE, FALSE, 0U, 2U, 0U, 1U };
	a64_simd_fp_unary_input_type unary = { A64FPUnaryOp_NEG, 0U, FALSE, 0U, 2U, 0U, 1U };
	a64_simd_fp_integer_input_type integer = { FALSE, FALSE, FPRounding_ZERO, 1U, FALSE, 0U, 2U, 0U, 1U };
	a64_simd_fp_precision_input_type precision = { 1U, 2U, FALSE, FALSE, 0U, 1U };
	a64_simd_fp_reduce_input_type reduce = { A64FPOp_MAXNM, 2U, 4U, 0U, 1U };

	/* 1, 2, 3, 4 and 1, 1, 0.5, 2^-30 */
	core.v[1] = vector(0x4080000040400000U, 0x400000003F800000U);
	core.v[2] = vector(0x308000003F000000U, 0x3F8000003F800000U);
	CHECK(a64_pseudo_simd_fp(&core, &add), STD_E_OK);
	CHECK_V(0U, 0x4080000040600000U, 0x4040000040000000U);
	CHECK(REG(FPSR), IXC);
	add.pairwise = TRUE;
	CHECK(a64_pseudo_simd_fp(&core, &add), STD_E_OK);
	CHECK_V(0U, 0x3F00000040000000U, 0x40E0000040400000U);
	add.pairwise = FALSE;
	add.by_element = TRUE;
	add.index = 2U;
	add.op = A64FPOp_MUL;
	add.scalar = TRUE;
	CHECK(a64_pseudo_simd_fp(&core, &add), STD_E_OK);
	CHECK_V(0U, 0U, 0x3F000000U);
	add.reserved = TRUE;
	CHECK(a64_pseudo_simd_fp(&core, &add), STD_E_DECODE);
	add.reserved = FALSE;
	add.scalar = FALSE;
	add.size = 3U;
	add.Q = 0U;
	CHECK(a64_pseudo_simd_fp(&core, &add), STD_E_DECODE);

	/* the lowest elements 1.0 and -2.0 */
	core.v[1].part[0] = 0xC00000003F800000U;
	CHECK(a64_pseudo_simd_fp_compare_zero(&core, &compare), STD_E_OK);
	CHECK_V(0U, 0U, 0xFFFFFFFFU);
	compare.zero_first = TRUE;
	CHECK(a64_pseudo_simd_fp_compare_zero(&core, &compare), STD_E_OK);
	CHECK_V(0U, 0U, 0xFFFFFFFF00000000U);
	compare.size = 3U;
	CHECK(a64_pseudo_simd_fp_compare_zero(&core, &compare), STD_E_DECODE);

	CHECK(a64_pseudo_simd_fp_unary(&core, &unary), STD_E_OK);
	CHECK_V(0U, 0U, 0x40000000BF800000U);
	unary.size = 3U;
	CHECK(a64_pseudo_simd_fp_unary(&core, &unary), STD_E_DECODE);
	unary.op = A64FPUnaryOp_URECPE;
	unary.Q = 1U;
	CHECK(a64_pseudo_simd_fp_unary(&core, &unary), STD_E_DECODE);

	CHECK(a64_pseudo_simd_fp_integer(&core, &integer), STD_E_OK);
	CHECK_V(0U, 0U, 0xFFFFFFFC00000002U);
	integer.to_fp = TRUE;
	integer.n = 0U;
	CHECK(a64_pseudo_simd_fp_integer(&core, &integer), STD_E_OK);
	CHECK_V(0U, 0U, 0xC00000003F800000U);
	integer.size = 1U;
	CHECK(a64_pseudo_simd_fp_integer(&core, &integer), STD_E_DECODE);
	integer.size = 3U;
	CHECK(a64_pseudo_simd_fp_integer(&core, &integer), STD_E_DECODE);
	integer.size = 4U;
	CHECK(a64_pseudo_simd_fp_integer(&core, &integer), STD_E_DECODE);

	/* 1.0 and 1.0 + 2^-52 to single precision */
	core.v[0] = vector(OLD, OLD);
	core.v[1] = vector(0x3FF0000000000001U, 0x3FF0000000000000U);
	CHECK(a64_pseudo_simd_fcvtn(&core, &precision), STD_E_OK);
	CHECK_V(0U, 0x3F8000003F800000U, OLD);
	precision.round_to_odd = TRUE;
	precision.Q = 0U;
	CHECK(a64_pseudo_simd_fcvtn(&core, &precision), STD_E_OK);
	CHECK_V(0U, 0U, 0x3F8000013F800000U);
	precision.scalar = TRUE;
	CHECK(a64_pseudo_simd_fcvtn(&core, &precision), STD_E_OK);
	CHECK_V(0U, 0U, F32_1);
	core.v[1] = vector(0x400000003F800000U, 0U);
	precision.Q = 1U;
	CHECK(a64_pseudo_simd_fcvtl(&core, &precision), STD_E_OK);
	CHECK_V(0U, 0x4000000000000000U, 0x3FF0000000000000U);

	core.v[1] = vector(0x7FC0000040000000U, 0x3F80000000000000U);
	CHECK(a64_pseudo_simd_fp_reduce(&core, &reduce), STD_E_OK);
	CHECK_V(0U, 0U, 0x40000000U);
	reduce.elements = 2U;
	CHECK(a64_pseudo_simd_fp_reduce(&core, &reduce), STD_E_OK);
	CHECK_V(0U, 0U, F32_1);
}

/* H:L:M = 1:0:1 and M:Rm = 1:0011 */
static void test_element_operands(void)
{
	CHECK(A64ElementIndex(1U, 1U, 0U, 1U), 5U);
	CHECK(A64ElementIndex(2U, 1U, 0U, 1U), 2U);
	CHECK(A64ElementIndex(3U, 1U, 0U, 1U), 1U);
	CHECK(A64ElementRegister(1U, 1U, 3U), 3U);
	CHECK(A64ElementRegister(2U, 1U, 3U), 19U);
}

static void test_moves(void)
{
	TargetCoreType core = simd_core();
	a64_simd_dup_input_type dup = { FALSE, FALSE, 1U, 0x7U, 0U, 1U };	/* v1.b[3] */
	a64_simd_ins_input_type ins = { FALSE, 0x6U, 0xEU, 0U, 1U };		/* v0.h[1] = v1.h[7] */
	a64_simd_to_general_input_type smov = { TRUE, 32U, 3U, 0x1FU, 3U, 1U };	/* v1.b[15] */
	a64_simd_permute_input_type permute = { A64Permutation_UZP, 0U, 1U, 0U, 0U, 1U, 2U };
	a64_simd_extract_input_type ext = { 1U, 3U, 0U, 1U, 2U };
	a64_simd_table_input_type table = { TRUE, 2U, 0U, 0U, 31U, 2U };
	a64_simd_imm_input_type imm = { A64ImmediateOp_MOVI, 1U, 0U, 2U, 0xABU, 0U };

	CHECK(a64_pseudo_simd_dup(&core, &dup), STD_E_OK);
	CHECK_V(0U, 0x0303030303030303U, 0x0303030303030303U);
	dup.from_general = TRUE;
	dup.Q = 0U;
	dup.imm5 = 4U;
	core.x[1] = 0x1122334455667788U;
	CHECK(a64_pseudo_simd_dup(&core, &dup), STD_E_OK);
	CHECK_V(0U, 0U, 0x5566778855667788U);
	dup.imm5 = 0x10U;
	CHECK(a64_pseudo_simd_dup(&core, &dup), STD_E_DECODE);
	dup.imm5 = 8U;
	CHECK(a64_pseudo_simd_dup(&core, &dup), STD_E_DECODE);

	core.v[0] = vector(OLD, OLD);
	CHECK(a64_pseudo_simd_ins(&core, &ins), STD_E_OK);
	CHECK_V(0U, OLD, 0xAAAAAAAA0F0EAAAAU);
	ins.from_general = TRUE;
	ins.imm5 = 0x18U;
	CHECK(a64_pseudo_simd_ins(&core, &ins), STD_E_OK);
	CHECK_V(0U, 0x1122334455667788U, 0xAAAAAAAA0F0EAAAAU);
	ins.imm5 = 0U;
	CHECK(a64_pseudo_simd_ins(&core, &ins), STD_E_DECODE);

	core.v[1].part[1] = 0x80FF000000000000U;
	CHECK(a64_pseudo_simd_to_general(&core, &smov), STD_E_OK);
	CHECK(core.x[3], 0xFFFFFF80U);
	smov.regsize = 64U;
	CHECK(a64_pseudo_simd_to_general(&core, &smov), STD_E_OK);
	CHECK(core.x[3], 0xFFFFFFFFFFFFFF80U);
	smov.is_signed = FALSE;
	CHECK(a64_pseudo_simd_to_general(&core, &smov), STD_E_OK);
	CHECK(core.x[3], 0x80U);
	smov.imm5 = 4U;
	CHECK(a64_pseudo_simd_to_general(&core, &smov), STD_E_DECODE);
	smov.imm5 = 0x10U;
	CHECK(a64_pseudo_simd_to_general(&core, &smov), STD_E_DECODE);

	core = simd_core();
	CHECK(a64_pseudo_simd_permute(&core, &permute), STD_E_OK);
	CHECK_V(0U, 0x1E1C1A1816141210U, 0x0E0C0A0806040200U);
	permute.op = A64Permutation_TRN;
	permute.part = 1U;
	CHECK(a64_pseudo_simd_permute(&core, &permute), STD_E_OK);
	CHECK_V(0U, 0x1F0F1D0D1B0B1909U, 0x1707150513031101U);
	permute.op = A64Permutation_ZIP;
	CHECK(a64_pseudo_simd_permute(&core, &permute), STD_E_OK);
	CHECK_V(0U, 0x1F0F1E0E1D0D1C0CU, 0x1B0B1A0A19091808U);
	permute.Q = 0U;
	permute.part = 0U;
	CHECK(a64_pseudo_simd_permute(&core, &permute), STD_E_OK);
	CHECK_V(0U, 0U, 0x1303120211011000U);
	permute.size = 3U;
	CHECK(a64_pseudo_simd_permute(&core, &permute), STD_E_DECODE);

	CHECK(a64_pseudo_simd_ext(&core, &ext), STD_E_OK);
	CHECK_V(0U, 0x1211100F0E0D0C0BU, 0x0A09080706050403U);
	ext.Q = 0U;
	CHECK(a64_pseudo_simd_ext(&core, &ext), STD_E_OK);
	CHECK_V(0U, 0U, 0x1211100706050403U);
	ext.position = 8U;
	CHECK(a64_pseudo_simd_ext(&core, &ext), STD_E_DECODE);

	/* The table is v31, v0. */
	core.v[0] = vector(OLD, 0x4746454443424140U);
	core.v[31] = vector(0U, 0x2726252423222120U);
	core.v[2] = vector(0U, 0xFF201F1011070100U);
	CHECK(a64_pseudo_simd_table(&core, &table), STD_E_OK);
	CHECK_V(0U, 0U, 0x4746AA4041272120U);
	table.extension = FALSE;
	CHECK(a64_pseudo_simd_table(&core, &table), STD_E_OK);
	CHECK(core.v[0].part[0] >> 48U, 0U);

	CHECK(a64_pseudo_simd_imm(&core, &imm), STD_E_OK);
	CHECK_V(0U, 0x0000AB000000AB00U, 0x0000AB000000AB00U);
	imm.operation = A64ImmediateOp_BIC;
	imm.cmode = 9U;
	imm.imm8 = 0x0FU;
	CHECK(a64_pseudo_simd_imm(&core, &imm), STD_E_OK);
	CHECK_V(0U, 0x0000AB000000AB00U, 0x0000AB000000AB00U);
	imm.operation = A64ImmediateOp_ORR;
	CHECK(a64_pseudo_simd_imm(&core, &imm), STD_E_OK);
	CHECK_V(0U, 0x000FAB0F000FAB0FU, 0x000FAB0F000FAB0FU);
	imm.operation = A64ImmediateOp_MVNI;
	imm.cmode = 10U;
	imm.Q = 0U;
	CHECK(a64_pseudo_simd_imm(&core, &imm), STD_E_OK);
	CHECK_V(0U, 0U, 0xF0FFF0FFF0FFF0FFU);
	CHECK(A64ExpandImm(0U, 0U, 0xABU), 0x000000AB000000ABU);
	CHECK(A64ExpandImm(0U, 4U, 0xABU), 0x00AB000000AB0000U);
	CHECK(A64ExpandImm(0U, 6U, 0xABU), 0xAB000000AB000000U);
	CHECK(A64ExpandImm(0U, 12U, 0xABU), 0x0000ABFF0000ABFFU);
	CHECK(A64ExpandImm(0U, 13U, 0xABU), 0x00ABFFFF00ABFFFFU);
	CHECK(A64ExpandImm(0U, 14U, 0xABU), 0xABABABABABABABABU);
	CHECK(A64ExpandImm(1U, 14U, 0xA1U), 0xFF00FF00000000FFU);
	CHECK(A64ExpandImm(0U, 15U, 0x70U), 0x3F8000003F800000U);
	CHECK(A64ExpandImm(1U, 15U, 0x80U), 0xC000000000000000U);
}

#define LOW 0x8786858483828180U
#define HIGH 0x8F8E8D8C8B8A8988U

static void test_single_loads(void)
{
	TargetCoreType core = simd_core();
	a64_simd_ls_imm_input_type imm = { TRUE, 128U, 0U, 1U, 16U, A64Index_POST };
	a64_simd_ls_reg_input_type reg = { TRUE, 16U, 0U, 1U, 2U, A64ExtendType_UXTX, 1U };
	a64_simd_ls_lit_input_type literal = { 32U, 0U, 4U };
	a64_simd_ls_pair_input_type pair = { TRUE, 64U, 3U, 4U, 1U, 8U, A64Index_PRE };

	CHECK(a64_pseudo_simd_ls_imm(&core, &imm), STD_E_OK);
	CHECK_V(0U, HIGH, LOW);
	CHECK(core.x[1], TEST_MEMORY + 16U);
	imm.load = FALSE;
	imm.t = 2U;
	imm.index = A64Index_OFFSET;
	CHECK(a64_pseudo_simd_ls_imm(&core, &imm), STD_E_OK);
	CHECK(core.memory[32], 0x10U);
	CHECK(core.memory[47], 0x1FU);
	CHECK(core.x[1], TEST_MEMORY + 16U);
	/* The second half is outside: nothing changes in the registers. */
	imm.load = TRUE;
	imm.t = 0U;
	imm.index = A64Index_PRE;
	imm.offset = TEST_MEMORY_SIZE - 24U;
	CHECK(a64_pseudo_simd_ls_imm(&core, &imm) != STD_E_OK, TRUE);
	CHECK_V(0U, HIGH, LOW);
	CHECK(core.x[1], TEST_MEMORY + 16U);
	imm.load = FALSE;
	CHECK(a64_pseudo_simd_ls_imm(&core, &imm) != STD_E_OK, TRUE);
	imm.offset = TEST_MEMORY_SIZE;
	CHECK(a64_pseudo_simd_ls_imm(&core, &imm) != STD_E_OK, TRUE);
	imm.load = TRUE;
	CHECK(a64_pseudo_simd_ls_imm(&core, &imm) != STD_E_OK, TRUE);
	imm.n = 31U;
	core.sp = TEST_MEMORY + 8U;
	CHECK(a64_pseudo_simd_ls_imm(&core, &imm), STD_E_SEGV);

	core = simd_core();
	core.x[2] = 3U;
	CHECK(a64_pseudo_simd_ls_reg(&core, &reg), STD_E_OK);
	CHECK_V(0U, 0U, 0x8786U);
	reg.extend_type = A64ExtendType_UXTB;
	CHECK(a64_pseudo_simd_ls_reg(&core, &reg), STD_E_DECODE);
	reg.extend_type = A64ExtendType_UXTX;
	reg.n = 31U;
	core.sp = 8U;
	CHECK(a64_pseudo_simd_ls_reg(&core, &reg), STD_E_SEGV);

	core.pc = TEST_MEMORY;
	CHECK(a64_pseudo_simd_ldr_lit(&core, &literal), STD_E_OK);
	CHECK_V(0U, 0U, 0x87868584U);

	CHECK(a64_pseudo_simd_ls_pair(&core, &pair), STD_E_OK);
	CHECK_V(3U, 0U, HIGH);
	CHECK_V(4U, 0U, 0x9796959493929190U);
	CHECK(core.x[1], TEST_MEMORY + 8U);
	/* The second register's access fails: neither is loaded, no write-back. */
	pair.offset = TEST_MEMORY_SIZE - 16U;
	CHECK(a64_pseudo_simd_ls_pair(&core, &pair) != STD_E_OK, TRUE);
	CHECK_V(3U, 0U, HIGH);
	CHECK(core.x[1], TEST_MEMORY + 8U);
	pair.load = FALSE;
	CHECK(a64_pseudo_simd_ls_pair(&core, &pair) != STD_E_OK, TRUE);
	pair.offset = TEST_MEMORY_SIZE;
	CHECK(a64_pseudo_simd_ls_pair(&core, &pair) != STD_E_OK, TRUE);
	pair.load = TRUE;
	CHECK(a64_pseudo_simd_ls_pair(&core, &pair) != STD_E_OK, TRUE);
	pair.load = FALSE;
	pair.index = A64Index_POST;
	pair.offset = 0xFFFFFFFFFFFFFFF8U;
	CHECK(a64_pseudo_simd_ls_pair(&core, &pair), STD_E_OK);
	CHECK(core.memory[16], 0x90U);
	CHECK(core.x[1], TEST_MEMORY);
	pair.index = A64Index_OFFSET;
	pair.offset = 0U;
	CHECK(a64_pseudo_simd_ls_pair(&core, &pair), STD_E_OK);
	CHECK(core.x[1], TEST_MEMORY);
	pair.n = 31U;
	CHECK(a64_pseudo_simd_ls_pair(&core, &pair), STD_E_SEGV);
}

static void test_structures(void)
{
	TargetCoreType core = simd_core();
	a64_simd_ls_multiple_input_type multiple = { TRUE, 1U, 2U, TRUE, 0U, 1U, 31U, 1U, 31U };
	a64_simd_ls_single_input_type single = { TRUE, 3U, TRUE, FALSE, 1U, 5U, 30U, 1U, 2U };
	a64_simd_ls_replicate_input_type replicate = { 2U, TRUE, 0U, 2U, 31U, 1U, 31U };

	/* LD2 {v31.4h, v0.4h}, [x1], #16 */
	CHECK(a64_pseudo_simd_ls_multiple(&core, &multiple), STD_E_OK);
	CHECK_V(31U, 0U, 0x8D8C898885848180U);
	CHECK_V(0U, 0U, 0x8F8E8B8A87868382U);
	CHECK(core.x[1], TEST_MEMORY + 16U);
	multiple.load = FALSE;
	multiple.m = 2U;
	CHECK(a64_pseudo_simd_ls_multiple(&core, &multiple), STD_E_OK);
	CHECK(memcmp(&core.memory[16], &core.memory[0], 16U), 0);
	CHECK(core.x[1], TEST_MEMORY + 0x110U);
	CHECK(a64_pseudo_simd_ls_multiple(&core, &multiple) != STD_E_OK, TRUE);	/* outside */
	CHECK(core.x[1], TEST_MEMORY + 0x110U);
	multiple.size = 3U;
	CHECK(a64_pseudo_simd_ls_multiple(&core, &multiple), STD_E_DECODE);
	/* LD1 {v3.2d, v4.2d}, [x1] */
	core.x[1] = TEST_MEMORY;
	multiple.load = TRUE;
	multiple.repeat = 2U;
	multiple.selem = 1U;
	multiple.Q = 1U;
	multiple.wback = FALSE;
	multiple.t = 3U;
	CHECK(a64_pseudo_simd_ls_multiple(&core, &multiple), STD_E_OK);
	CHECK_V(3U, HIGH, LOW);
	CHECK_V(4U, HIGH, LOW);
	CHECK(core.x[1], TEST_MEMORY);
	multiple.n = 31U;
	core.sp = 8U;
	CHECK(a64_pseudo_simd_ls_multiple(&core, &multiple), STD_E_SEGV);

	/* LD3 {v30.h, v31.h, v0.h}[5], [x1], x2 */
	core = simd_core();
	CHECK(a64_pseudo_simd_ls_single(&core, &single), STD_E_OK);
	CHECK_V(0U, 0xAAAAAAAA8584AAAAU, OLD);
	CHECK_V(30U, 0x81800000U, 0U);
	CHECK(core.x[1], TEST_MEMORY + 0x100U);
	CHECK(a64_pseudo_simd_ls_single(&core, &single) != STD_E_OK, TRUE);
	single.n = 31U;
	core.sp = 8U;
	CHECK(a64_pseudo_simd_ls_single(&core, &single), STD_E_SEGV);
	single.reserved = TRUE;
	CHECK(a64_pseudo_simd_ls_single(&core, &single), STD_E_DECODE);
	single.reserved = FALSE;
	single.n = 1U;
	single.m = 31U;
	single.load = FALSE;
	core.x[1] = TEST_MEMORY + 8U;
	CHECK(a64_pseudo_simd_ls_single(&core, &single), STD_E_OK);
	CHECK(core.x[1], TEST_MEMORY + 14U);
	CHECK(core.memory[12], 0x84U);
	single.wback = FALSE;
	CHECK(a64_pseudo_simd_ls_single(&core, &single), STD_E_OK);
	CHECK(core.x[1], TEST_MEMORY + 14U);

	/* LD2R {v31.2s, v0.2s}, [x1], #8 */
	core = simd_core();
	CHECK(a64_pseudo_simd_ls_replicate(&core, &replicate), STD_E_OK);
	CHECK_V(31U, 0U, 0x8382818083828180U);
	CHECK_V(0U, 0U, 0x8786858487868584U);
	CHECK(core.x[1], TEST_MEMORY + 8U);
	replicate.Q = 1U;
	replicate.wback = FALSE;
	CHECK(a64_pseudo_simd_ls_replicate(&core, &replicate), STD_E_OK);
	CHECK_V(31U, 0x8B8A89888B8A8988U, 0x8B8A89888B8A8988U);
	CHECK(core.x[1], TEST_MEMORY + 8U);
	core.x[1] = 0U;
	CHECK(a64_pseudo_simd_ls_replicate(&core, &replicate) != STD_E_OK, TRUE);
	replicate.n = 31U;
	core.sp = 8U;
	CHECK(a64_pseudo_simd_ls_replicate(&core, &replicate), STD_E_SEGV);
}

static void test_disabled(void)
{
	TargetCoreType core = simd_core();
	a64_simd_integer_input_type integer = { A64IntegerOp_ADD, FALSE, FALSE, FALSE, FALSE, 0U, 0xFU, 1U, 1U, 0U, 1U, 2U };
	a64_simd_logical_input_type logical = { A64VectorLogic_AND, 1U, 0U, 1U, 2U };
	a64_simd_unary_input_type unary = { A64UnaryOp_NEG, FALSE, 0xFU, 1U, 2U, 0U, 1U };
	a64_simd_reverse_input_type reverse = { 64U, 1U, 1U, 0U, 1U };
	a64_simd_shift_input_type shift = { A64ShiftOp_SHL, FALSE, FALSE, FALSE, FALSE, 0xFU, 1U, 1U, 1U, 0U, 1U };
	a64_simd_narrow_input_type narrow = { A64Narrow_TRUNCATE, FALSE, FALSE, 1U, 1U, 0U, 0U, 1U };
	a64_simd_high_narrow_input_type high = { FALSE, FALSE, 0U, 1U, 0U, 1U, 2U };
	a64_simd_long_input_type longer = { A64LongOp_MULL, TRUE, FALSE, FALSE, 0U, 7U, 1U, 2U, 0U, 1U, 2U };
	a64_simd_wide_input_type wide = { FALSE, FALSE, 1U, 2U, 0U, 1U, 2U };
	a64_simd_shift_long_input_type shift_long = { FALSE, 1U, 0U, 1U, 0U, 1U };
	a64_simd_pair_long_input_type pair_long = { TRUE, TRUE, 0U, 2U, 0U, 1U };
	a64_simd_across_input_type across = { A64IntegerOp_ADD, TRUE, TRUE, 1U, 0U, 0U, 1U };
	a64_simd_register_input_type addp = { 0U, 1U };
	a64_simd_fp_input_type fp = { A64FPOp_ADD, FALSE, FALSE, FALSE, 0U, FALSE, 1U, 2U, 0U, 1U, 2U };
	a64_simd_fp_compare_zero_input_type compare = { A64FPOp_CMGT, FALSE, FALSE, 0U, 2U, 0U, 1U };
	a64_simd_fp_unary_input_type fp_unary = { A64FPUnaryOp_NEG, 0U, FALSE, 0U, 2U, 0U, 1U };
	a64_simd_fp_integer_input_type fp_integer = { FALSE, FALSE, FPRounding_ZERO, 1U, FALSE, 0U, 2U, 0U, 1U };
	a64_simd_fp_precision_input_type precision = { 1U, 2U, FALSE, FALSE, 0U, 1U };
	a64_simd_fp_reduce_input_type reduce = { A64FPOp_MAX, 2U, 4U, 0U, 1U };
	a64_simd_dup_input_type dup = { FALSE, FALSE, 1U, 1U, 0U, 1U };
	a64_simd_ins_input_type ins = { FALSE, 1U, 0U, 0U, 1U };
	a64_simd_to_general_input_type to_general = { TRUE, 32U, 3U, 1U, 0U, 1U };
	a64_simd_permute_input_type permute = { A64Permutation_UZP, 0U, 1U, 0U, 0U, 1U, 2U };
	a64_simd_extract_input_type ext = { 1U, 3U, 0U, 1U, 2U };
	a64_simd_table_input_type table = { FALSE, 1U, 1U, 0U, 1U, 2U };
	a64_simd_imm_input_type imm = { A64ImmediateOp_MOVI, 1U, 0U, 0U, 1U, 0U };
	a64_simd_ls_imm_input_type ls_imm = { TRUE, 128U, 0U, 1U, 0U, A64Index_OFFSET };
	a64_simd_ls_reg_input_type ls_reg = { TRUE, 16U, 0U, 1U, 3U, A64ExtendType_UXTX, 0U };
	a64_simd_ls_lit_input_type literal = { 32U, 0U, 0U };
	a64_simd_ls_pair_input_type pair = { TRUE, 64U, 0U, 1U, 1U, 0U, A64Index_OFFSET };
	a64_simd_ls_multiple_input_type multiple = { TRUE, 1U, 1U, FALSE, 1U, 1U, 0U, 1U, 31U };
	a64_simd_ls_single_input_type single = { TRUE, 1U, FALSE, FALSE, 1U, 0U, 0U, 1U, 31U };
	a64_simd_ls_replicate_input_type replicate = { 1U, FALSE, 0U, 2U, 0U, 1U, 31U };

	REG(CPACR_EL1) = 0U;
	REG(SCTLR_EL1) = 0U;
	CHECK(a64_pseudo_simd_integer(&core, &integer), A64_E_EXCEPTION);
	CHECK(REG(ESR_EL1), 0x1FE00000U);
	CHECK(a64_pseudo_simd_logical(&core, &logical), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_unary(&core, &unary), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_reverse(&core, &reverse), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_shift(&core, &shift), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_narrow(&core, &narrow), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_high_narrow(&core, &high), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_long(&core, &longer), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_wide(&core, &wide), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_shift_long(&core, &shift_long), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_pair_long(&core, &pair_long), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_across(&core, &across), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_addp_scalar(&core, &addp), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_fp(&core, &fp), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_fp_compare_zero(&core, &compare), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_fp_unary(&core, &fp_unary), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_fp_integer(&core, &fp_integer), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_fcvtn(&core, &precision), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_fcvtl(&core, &precision), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_fp_reduce(&core, &reduce), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_dup(&core, &dup), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_ins(&core, &ins), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_to_general(&core, &to_general), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_permute(&core, &permute), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_ext(&core, &ext), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_table(&core, &table), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_imm(&core, &imm), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_ls_imm(&core, &ls_imm), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_ls_reg(&core, &ls_reg), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_ldr_lit(&core, &literal), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_ls_pair(&core, &pair), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_ls_multiple(&core, &multiple), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_ls_single(&core, &single), A64_E_EXCEPTION);
	CHECK(a64_pseudo_simd_ls_replicate(&core, &replicate), A64_E_EXCEPTION);
	CHECK_V(0U, OLD, OLD);
	CHECK(core.x[0], 0U);
	CHECK(core.accesses, 0U);
}

int main(void)
{
	test_integer_operations();
	test_long_operations();
	test_integer();
	test_shifts();
	test_narrow_and_long();
	test_fp();
	test_element_operands();
	test_moves();
	test_single_loads();
	test_structures();
	test_disabled();
	if (failures != 0) {
		printf("%d failures\n", failures);
		return 1;
	}
	printf("all A64 SIMD tests passed\n");
	return 0;
}
