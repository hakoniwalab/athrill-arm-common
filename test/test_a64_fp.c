/*
 * The A64 scalar floating-point instructions (a64_pseudo_fp.h) through the
 * test profile, and the host's arithmetic of a64_fp.h against the
 * pseudo-code. The expected values are worked out by hand from the Arm ARM;
 * the targets compare every instruction with QEMU and a processor.
 */
#include "arm_common/a64_pseudo_fp.h"
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(actual, expected) check(__LINE__, #actual, (uint64)(actual), (uint64)(expected))

static void check(int line, const char *text, uint64 actual, uint64 expected)
{
	if (actual != expected) {
		printf("line %d: %s = 0x%llx, expected 0x%llx\n", line, text, actual, expected);
		failures++;
	}
}

#define REG(name) core.sysreg[A64_SYSREG_ ## name]
#define F32_1 0x3F800000U
#define F32_2 0x40000000U
#define F32_3 0x40400000U
#define F32_NAN 0x7FC00000U
#define F32_INF 0x7F800000U
#define F64_1 0x3FF0000000000000U
#define IOC 1U
#define DZC 2U
#define OFC 4U
#define UFC 8U
#define IXC 16U
#define IDC 128U

/* EL0 with floating point on; every V register's upper half is set */
static TargetCoreType fp_core(void)
{
	TargetCoreType core;
	uint32 i;

	memset(&core, 0, sizeof(core));
	core.pc = 0x4000U;
	REG(CPACR_EL1) = 3U << 20U;
	for (i = 0U; i < 32U; i++) {
		core.v[i].part[0] = 0xAAAAAAAAAAAAAAAAU;
		core.v[i].part[1] = 0xBBBBBBBBBBBBBBBBU;
	}
	return core;
}

static void test_enabled(void)
{
	/* CPACR_EL1.FPEN, CPTR_EL2.TFP, HCR_EL2.TGE, EL: the exception's level (0: none) and class */
	static const struct {
		uint32 fpen;
		uint32 tfp;
		uint32 tge;
		uint32 el;
		uint32 taken;
		uint32 syndrome;
	} cases[] = {
		{ 0U, 0U, 0U, 0U, 1U, 0x1FE00000U }, { 1U, 0U, 0U, 0U, 1U, 0x1FE00000U }, { 2U, 0U, 0U, 0U, 1U, 0x1FE00000U },
		{ 3U, 0U, 0U, 0U, 0U, 0U }, { 0U, 0U, 0U, 1U, 1U, 0x1FE00000U }, { 1U, 0U, 0U, 1U, 0U, 0U },
		{ 2U, 0U, 0U, 1U, 1U, 0x1FE00000U }, { 0U, 0U, 0U, 2U, 0U, 0U }, { 0U, 1U, 0U, 2U, 2U, 0x1FE00000U },
		{ 3U, 1U, 0U, 0U, 2U, 0x1FE00000U }, { 3U, 1U, 0U, 1U, 2U, 0x1FE00000U }, { 0U, 1U, 0U, 1U, 1U, 0x1FE00000U },
		{ 0U, 0U, 1U, 0U, 2U, 0x02000000U }, { 3U, 1U, 1U, 0U, 2U, 0x1FE00000U },
	};
	uint32 i;

	for (i = 0U; i < (sizeof(cases) / sizeof(cases[0])); i++) {
		TargetCoreType core = fp_core();
		Std_ReturnType err;

		core.pstate.el = (uint8)cases[i].el;
		REG(CPACR_EL1) = (uint64)cases[i].fpen << 20U;
		REG(CPTR_EL2) = (cases[i].tfp != 0U) ? A64_CPTR_TFP : 0U;
		REG(HCR_EL2) = (cases[i].tge != 0U) ? A64_HCR_TGE : 0U;
		err = a64_check_fp_enabled(&core);
		CHECK(err, (cases[i].taken == 0U) ? STD_E_OK : A64_E_EXCEPTION);
		if (cases[i].taken != 0U) {
			CHECK(core.pstate.el, cases[i].taken);
			CHECK((cases[i].taken == 2U) ? REG(ESR_EL2) : REG(ESR_EL1), cases[i].syndrome);
		}
	}
}

/* Every instruction leaves everything alone when floating point is off. */
static void test_disabled(void)
{
	TargetCoreType core = fp_core();
	a64_fp_binary_input_type binary = { A64FPOp_ADD, 32U, 0U, 1U, 2U };
	a64_fp_muladd_input_type muladd = { 32U, FALSE, FALSE, 0U, 1U, 2U, 3U };
	a64_fp_unary_input_type unary = { A64FPUnaryOp_NEG, 0U, 32U, 0U, 1U };
	a64_fp_precision_input_type precision = { 32U, 64U, 0U, 1U };
	a64_fp_integer_input_type integer = { 32U, 32U, FALSE, 0U, 0U, 0U, 1U };
	a64_fp_transfer_input_type transfer = { 64U, 1U, 0U, 1U };
	a64_fp_imm_input_type imm = { 32U, 0U, 0U };
	a64_fp_compare_input_type compare = { 32U, FALSE, FALSE, 1U, 2U, 14U, 0U };
	a64_fp_select_input_type select = { 32U, 0U, 1U, 2U, 14U };

	REG(CPACR_EL1) = 0U;
#define DISABLED(call) do { core.pstate.el = 0U; CHECK(call, A64_E_EXCEPTION); } while (0)
	DISABLED(a64_pseudo_fp_binary(&core, &binary));
	DISABLED(a64_pseudo_fp_muladd(&core, &muladd));
	DISABLED(a64_pseudo_fp_unary(&core, &unary));
	DISABLED(a64_pseudo_fcvt(&core, &precision));
	DISABLED(a64_pseudo_fp_to_integer(&core, &integer));
	DISABLED(a64_pseudo_integer_to_fp(&core, &integer));
	DISABLED(a64_pseudo_fmov_to_general(&core, &transfer));
	DISABLED(a64_pseudo_fmov_from_general(&core, &transfer));
	DISABLED(a64_pseudo_fmov_imm(&core, &imm));
	DISABLED(a64_pseudo_fp_compare(&core, &compare));
	DISABLED(a64_pseudo_fcsel(&core, &select));
	CHECK(core.v[0].part[0], 0xAAAAAAAAAAAAAAAAU);
	CHECK(core.v[0].part[1], 0xBBBBBBBBBBBBBBBBU);
	CHECK(core.x[0], 0U);
	CHECK(REG(FPSR), 0U);
	/* An UNDEFINED combination comes first. */
	integer.fraction_bits = 33U;
	core.pstate.el = 0U;
	CHECK(a64_pseudo_fp_to_integer(&core, &integer), STD_E_DECODE);
	CHECK(a64_pseudo_integer_to_fp(&core, &integer), STD_E_DECODE);
	CHECK(core.pstate.el, 0U);
}

static void test_operations(void)
{
	static const struct {
		A64FPOp op;
		uint32 a;
		uint32 b;
		uint32 d;
		uint32 result;
		uint32 flags;
	} cases[] = {
		{ A64FPOp_ADD, F32_1, F32_2, 0U, F32_3, 0U },
		{ A64FPOp_SUB, F32_3, F32_1, 0U, F32_2, 0U },
		{ A64FPOp_MUL, F32_2, 0x3FC00000U, 0U, F32_3, 0U },
		{ A64FPOp_NMUL, F32_2, 0x3FC00000U, 0U, 0xC0400000U, 0U },
		{ A64FPOp_MUL, F32_INF, 0U, 0U, F32_NAN, IOC },
		{ A64FPOp_MULX, F32_INF, 0x80000000U, 0U, 0xC0000000U, 0U },
		{ A64FPOp_MULX, 0U, F32_INF, 0U, F32_2, 0U },
		{ A64FPOp_MULX, F32_2, F32_1, 0U, F32_2, 0U },
		{ A64FPOp_DIV, F32_1, F32_3, 0U, 0x3EAAAAABU, IXC },
		{ A64FPOp_DIV, F32_1, 0U, 0U, F32_INF, DZC },
		{ A64FPOp_MAX, F32_1, F32_NAN, 0U, F32_NAN, 0U },
		{ A64FPOp_MIN, 0U, 0x80000000U, 0U, 0x80000000U, 0U },
		{ A64FPOp_MAXNM, F32_1, F32_NAN, 0U, F32_1, 0U },
		{ A64FPOp_MINNM, F32_NAN, F32_1, 0U, F32_1, 0U },
		{ A64FPOp_MLA, F32_2, F32_1, F32_1, F32_3, 0U },
		{ A64FPOp_MLS, F32_2, F32_1, F32_3, F32_1, 0U },
		{ A64FPOp_ABD, F32_1, F32_3, 0U, F32_2, 0U },
		{ A64FPOp_RECPS, F32_1, F32_1, 0U, F32_1, 0U },
		{ A64FPOp_RECPS, F32_INF, 0U, 0U, F32_2, 0U },
		{ A64FPOp_RSQRTS, F32_1, F32_1, 0U, F32_1, 0U },
		{ A64FPOp_RSQRTS, F32_INF, 0U, 0U, 0x3FC00000U, 0U },
		{ A64FPOp_RSQRTS, F32_INF, F32_1, 0U, 0xFF800000U, 0U },
		{ A64FPOp_RSQRTS, F32_1, 0U, 0U, 0x3FC00000U, 0U },
		{ A64FPOp_RSQRTS, F32_1, F32_3, 0U, 0U, 0U },
		{ A64FPOp_RSQRTS, F32_1, 0x7F800001U, 0U, 0x7FC00001U, IOC },
		{ A64FPOp_CMEQ, F32_1, F32_1, 0U, 0xFFFFFFFFU, 0U },
		{ A64FPOp_CMEQ, F32_1, F32_NAN, 0U, 0U, 0U },
		{ A64FPOp_CMGE, F32_1, F32_1, 0U, 0xFFFFFFFFU, 0U },
		{ A64FPOp_CMGE, F32_1, F32_NAN, 0U, 0U, IOC },
		{ A64FPOp_CMGT, F32_1, F32_1, 0U, 0U, 0U },
		{ A64FPOp_CMGT, F32_2, F32_1, 0U, 0xFFFFFFFFU, 0U },
		{ A64FPOp_ACGE, 0xC0000000U, F32_1, 0U, 0xFFFFFFFFU, 0U },
		{ A64FPOp_ACGT, F32_1, 0xBF800000U, 0U, 0U, 0U },
	};
	uint32 i;

	for (i = 0U; i < (sizeof(cases) / sizeof(cases[0])); i++) {
		uint32 status = 0U;
		uint64 result = A64FPOperation(cases[i].op, cases[i].a, cases[i].b, cases[i].d, 32U, &status);

		if ((result != cases[i].result) || (status != cases[i].flags)) {
			printf("operation case %u: 0x%llx flags 0x%x\n", i, result, status);
			failures++;
		}
	}
}

static void test_unary_operations(void)
{
	static const struct {
		A64FPUnaryOp op;
		uint32 rounding;
		uint32 a;
		uint32 control;
		uint32 result;
		uint32 flags;
	} cases[] = {
		{ A64FPUnaryOp_MOV, 0U, 0x7F800001U, 0U, 0x7F800001U, 0U },
		{ A64FPUnaryOp_ABS, 0U, 0xBF800000U, 0U, F32_1, 0U },
		{ A64FPUnaryOp_NEG, 0U, F32_1, 0U, 0xBF800000U, 0U },
		{ A64FPUnaryOp_SQRT, 0U, 0x40800000U, 0U, F32_2, 0U },
		{ A64FPUnaryOp_SQRT, 0U, 0xBF800000U, 0U, F32_NAN, IOC },
		{ A64FPUnaryOp_RINT, FPRounding_TIEAWAY, 0x40200000U, 0U, F32_3, 0U },		/* 2.5 */
		{ A64FPUnaryOp_RINT, A64_ROUNDING_CURRENT, 0x40200000U, 0U, F32_2, 0U },
		{ A64FPUnaryOp_RINTX, A64_ROUNDING_CURRENT, 0x40200000U, 1U << 22U, F32_3, IXC },	/* towards +inf */
		{ A64FPUnaryOp_RECPE, 0U, F32_1, 0U, 0x3F7F8000U, 0U },
		{ A64FPUnaryOp_RECPE, 0U, 0x7F800001U, 0U, 0x7FC00001U, IOC },
		{ A64FPUnaryOp_RECPE, 0U, 0xFF800000U, 0U, 0x80000000U, 0U },
		{ A64FPUnaryOp_RECPE, 0U, 0x80000000U, 0U, 0xFF800000U, DZC },
		{ A64FPUnaryOp_RECPE, 0U, 1U, 0U, F32_INF, OFC | IXC },
		{ A64FPUnaryOp_RECPE, 0U, 1U, 2U << 22U, 0x7F7FFFFFU, OFC | IXC },		/* towards -inf */
		{ A64FPUnaryOp_RECPE, 0U, 0x7F000000U, 1U << 24U, 0U, UFC },			/* FZ */
		{ A64FPUnaryOp_RECPE, 0U, 0x7E800000U, 0U, 0x007FC000U, 0U },
		{ A64FPUnaryOp_RECPE, 0U, 0x7F000000U, 0U, 0x003FE000U, 0U },
		{ A64FPUnaryOp_RECPE, 0U, 0x00400000U, 0U, 0x7EFF8000U, 0U },
		{ A64FPUnaryOp_RECPE, 0U, 0x00200000U, 0U, 0x7F7F8000U, 0U },
		{ A64FPUnaryOp_RSQRTE, 0U, F32_1, 0U, 0x3F7F8000U, 0U },
		{ A64FPUnaryOp_RSQRTE, 0U, 0x40800000U, 0U, 0x3EFF8000U, 0U },
		{ A64FPUnaryOp_RSQRTE, 0U, 0x40000000U, 0U, 0x3F348000U, 0U },
		{ A64FPUnaryOp_RSQRTE, 0U, 0x80000000U, 0U, 0xFF800000U, DZC },
		{ A64FPUnaryOp_RSQRTE, 0U, 0xBF800000U, 0U, F32_NAN, IOC },
		{ A64FPUnaryOp_RSQRTE, 0U, F32_INF, 0U, 0U, 0U },
		{ A64FPUnaryOp_RSQRTE, 0U, F32_NAN, 0U, F32_NAN, 0U },
		{ A64FPUnaryOp_RSQRTE, 0U, 0x00200000U, 0U, 0x5F7F8000U, 0U },			/* 2^-128 */
		{ A64FPUnaryOp_RECPX, 0U, F32_1, 0U, 0x40000000U, 0U },
		{ A64FPUnaryOp_RECPX, 0U, 0x80000000U, 0U, 0xFF000000U, 0U },
		{ A64FPUnaryOp_RECPX, 0U, F32_NAN, 0U, F32_NAN, 0U },
		{ A64FPUnaryOp_URECPE, 0U, 0x7FFFFFFFU, 0U, 0xFFFFFFFFU, 0U },
		{ A64FPUnaryOp_URECPE, 0U, 0x80000000U, 0U, 0xFF800000U, 0U },
		{ A64FPUnaryOp_URSQRTE, 0U, 0x3FFFFFFFU, 0U, 0xFFFFFFFFU, 0U },
		{ A64FPUnaryOp_URSQRTE, 0U, 0x80000000U, 0U, 0xB4800000U, 0U },
		{ A64FPUnaryOp_URSQRTE, 0U, 0x40000000U, 0U, 0xFF800000U, 0U },
	};
	uint32 i;

	for (i = 0U; i < (sizeof(cases) / sizeof(cases[0])); i++) {
		uint32 status = cases[i].control;
		uint64 result = A64FPUnaryOperation(cases[i].op, cases[i].a, cases[i].rounding, 32U, &status);

		if ((result != cases[i].result) || ((status & A64_FPSR_CUMULATIVE) != cases[i].flags)) {
			printf("unary case %u: 0x%llx flags 0x%x\n", i, result, status);
			failures++;
		}
	}
}

static void test_instructions(void)
{
	TargetCoreType core = fp_core();
	a64_fp_binary_input_type binary = { A64FPOp_DIV, 32U, 0U, 1U, 2U };
	a64_fp_muladd_input_type muladd = { 64U, TRUE, TRUE, 0U, 1U, 2U, 3U };
	a64_fp_unary_input_type unary = { A64FPUnaryOp_NEG, 0U, 64U, 4U, 0U };
	a64_fp_precision_input_type precision = { 32U, 64U, 5U, 1U };
	a64_fp_integer_input_type integer = { 32U, 32U, FALSE, FPRounding_ZERO, 1U, 6U, 7U };
	a64_fp_transfer_input_type transfer = { 64U, 1U, 8U, 8U };
	a64_fp_imm_input_type imm = { 64U, 0x70U, 9U };
	a64_fp_select_input_type select = { 32U, 10U, 11U, 12U, 0U };
	a64_fp_compare_input_type compare = { 32U, FALSE, TRUE, 1U, 0U, 14U, 0U };

	core.v[1].part[0] = 0xCCCCCCCC00000000U | F32_1;
	core.v[2].part[0] = 0xCCCCCCCC00000000U | F32_3;
	REG(FPSR) = A64_FPSR_QC | DZC;
	CHECK(a64_pseudo_fp_binary(&core, &binary), STD_E_OK);
	CHECK(core.v[0].part[0], 0x3EAAAAABU);
	CHECK(core.v[0].part[1], 0U);
	CHECK(REG(FPSR), A64_FPSR_QC | DZC | IXC);

	CHECK(a64_pseudo_fcvt(&core, &precision), STD_E_OK);
	CHECK(core.v[5].part[0], F64_1);
	CHECK(core.v[5].part[1], 0U);

	/* FNMADD: -a - n * m = -1 - 2 * 3 */
	core.v[1].part[0] = 0x4000000000000000U;
	core.v[2].part[0] = 0x4008000000000000U;
	core.v[3].part[0] = F64_1;
	CHECK(a64_pseudo_fp_muladd(&core, &muladd), STD_E_OK);
	CHECK(core.v[0].part[0], 0xC01C000000000000U);
	muladd.negate_a = FALSE;
	muladd.negate_n = FALSE;
	CHECK(a64_pseudo_fp_muladd(&core, &muladd), STD_E_OK);
	CHECK(core.v[0].part[0], 0x401C000000000000U);
	CHECK(a64_pseudo_fp_unary(&core, &unary), STD_E_OK);
	CHECK(core.v[4].part[0], 0xC01C000000000000U);

	/* FCVTZS w6, s7, #1 of -2.25: -4.5, towards zero -4; and back */
	core.v[7].part[0] = 0xC0100000U;
	CHECK(a64_pseudo_fp_to_integer(&core, &integer), STD_E_OK);
	CHECK(core.x[6], 0xFFFFFFFCU);
	core.x[7] = 0xFFFFFFFF80000003U;
	CHECK(a64_pseudo_integer_to_fp(&core, &integer), STD_E_OK);
	CHECK(core.v[6].part[0], 0xCE800000U);		/* -(2^31 - 3) / 2, inexact */

	CHECK(a64_pseudo_fmov_to_general(&core, &transfer), STD_E_OK);
	CHECK(core.x[8], 0xBBBBBBBBBBBBBBBBU);
	core.x[8] = 0x123456789ABCDEF0U;
	CHECK(a64_pseudo_fmov_from_general(&core, &transfer), STD_E_OK);
	CHECK(core.v[8].part[0], 0xAAAAAAAAAAAAAAAAU);
	CHECK(core.v[8].part[1], 0x123456789ABCDEF0U);
	transfer.part = 0U;
	transfer.size = 32U;
	CHECK(a64_pseudo_fmov_from_general(&core, &transfer), STD_E_OK);
	CHECK(core.v[8].part[0], 0x9ABCDEF0U);
	CHECK(core.v[8].part[1], 0U);
	CHECK(a64_pseudo_fmov_imm(&core, &imm), STD_E_OK);
	CHECK(core.v[9].part[0], F64_1);

	/* FCSEL with EQ */
	CHECK(a64_pseudo_fcsel(&core, &select), STD_E_OK);
	CHECK(core.v[10].part[0], 0xAAAAAAAAU);
	core.flags.z = 1U;
	core.v[11].part[0] = F32_2;
	CHECK(a64_pseudo_fcsel(&core, &select), STD_E_OK);
	CHECK(core.v[10].part[0], F32_2);

	/* FCMP s1, #0.0: greater, a NaN, then FCCMP whose condition fails */
	core.v[1].part[0] = F32_1;
	CHECK(a64_pseudo_fp_compare(&core, &compare), STD_E_OK);
	CHECK((core.flags.n << 3U) | (core.flags.z << 2U) | (core.flags.c << 1U) | core.flags.v, 0x2U);
	REG(FPSR) = 0U;
	core.v[1].part[0] = F32_NAN;
	CHECK(a64_pseudo_fp_compare(&core, &compare), STD_E_OK);
	CHECK((core.flags.n << 3U) | (core.flags.z << 2U) | (core.flags.c << 1U) | core.flags.v, 0x3U);
	CHECK(REG(FPSR), 0U);
	compare.signal_all_nans = TRUE;
	CHECK(a64_pseudo_fp_compare(&core, &compare), STD_E_OK);
	CHECK(REG(FPSR), IOC);
	compare.with_zero = FALSE;
	compare.cond = 0U;
	compare.nzcv = 0xCU;
	CHECK(a64_pseudo_fp_compare(&core, &compare), STD_E_OK);
	CHECK((core.flags.n << 3U) | (core.flags.z << 2U) | (core.flags.c << 1U) | core.flags.v, 0xCU);
}

static void test_conversions(void)
{
	uint32 status = 0U;

	CHECK(A64FPToFixed(0x43E0000000000000U, 64U, 64U, 0U, FALSE, FPRounding_ZERO, &status), 0x7FFFFFFFFFFFFFFFU);
	CHECK(status, IOC);
	status = 0U;
	CHECK(A64FPToFixed(0x43E0000000000000U, 64U, 64U, 0U, TRUE, FPRounding_ZERO, &status), 0x8000000000000000U);
	CHECK(A64FPToFixed(0xC3E0000000000000U, 64U, 64U, 0U, FALSE, FPRounding_ZERO, &status), 0x8000000000000000U);
	CHECK(status, 0U);
	CHECK(A64FPToFixed(0xBF000000U, 32U, 32U, 0U, TRUE, FPRounding_ZERO, &status), 0U);	/* -0.5 */
	CHECK(status, IXC);
	status = 0U;
	CHECK(A64FPToFixed(F32_NAN, 32U, 32U, 0U, TRUE, FPRounding_ZERO, &status), 0U);
	CHECK(status, IOC);
	status = 0U;
	CHECK(A64FPToFixed(0xFF800000U, 32U, 64U, 0U, FALSE, FPRounding_ZERO, &status), 0x8000000000000000U);
	CHECK(status, IOC);
	status = 0U;
	CHECK(A64FPToFixed(0U, 32U, 32U, 0U, FALSE, FPRounding_ZERO, &status), 0U);
	CHECK(A64FixedToFP(0xFFFFFFFFFFFFFFFFU, 64U, 64U, 0U, TRUE, &status), 0x43F0000000000000U);
	CHECK(status, IXC);
	CHECK(A64FixedToFP(0xFFFFFFFFFFFFFFFFU, 64U, 64U, 1U, FALSE, &status), 0xBFE0000000000000U);
	CHECK(A64FixedToFP(0U, 32U, 32U, 0U, FALSE, &status), 0U);
	/* To odd: 1 + 2^-52 becomes 1 + 2^-23, 1 stays */
	status = 0U;
	CHECK(A64FPConvertOdd(F64_1, 64U, 32U, &status), F32_1);
	CHECK(status, 0U);
	CHECK(A64FPConvertOdd(F64_1 + 1U, 64U, 32U, &status), F32_1 + 1U);
	CHECK(status, IXC);
}

static uint64 rng_state = 0x9E3779B97F4A7C15ULL;

static uint64 rnd(void)
{
	rng_state ^= rng_state << 13;
	rng_state ^= rng_state >> 7;
	rng_state ^= rng_state << 17;
	return rng_state;
}

/* A number whose exponent is anywhere, near an end, or near 1.0's */
static uint64 operand(uint32 N)
{
	uint32 F = ArmFPFracBits(N);
	uint64 ones = ArmFPOnes(ArmFPExpBits(N));
	uint64 exp = rnd() & ones;
	uint64 frac = rnd() & ArmFPOnes(F);

	switch (rnd() % 6U) {
	case 0U:
		exp = rnd() % 60U;
		break;
	case 1U:
		exp = ones - (rnd() % 60U);
		break;
	case 2U:
		frac &= ~ArmFPOnes(F - 3U);
		exp = (ones / 2U) - 4U + (rnd() % 8U);
		break;
	case 3U:
	case 4U:
		exp = (ones / 2U) - 30U + (rnd() % 60U);
		break;
	default:
		break;
	}
	return ((rnd() & 1U) << (N - 1U)) | (exp << F) | frac;
}

/* With the host's arithmetic and with the pseudo-code alone: the same results and flags */
static void test_host(void)
{
	uint32 k;

	for (k = 0U; k < 600000U; k++) {
		uint32 N = ((k & 1U) != 0U) ? 64U : 32U;
		uint32 before = ((uint32)rnd() & A64_FPSR_CUMULATIVE) | (((rnd() & 1U) != 0U) ? ((uint32)rnd() & A64_FPCR_CONTROL) : 0U);
		uint64 a = operand(N);
		uint64 n = operand(N);
		uint64 m = operand(N);
		uint32 with = before;
		uint32 without = before;
		uint64 result;
		uint64 expected;

		switch ((k >> 1U) % 6U) {
		case 0U:
			result = A64FPAdd(n, m, N, &with);
			expected = FPAdd(n, m, N, &without);
			break;
		case 1U:
			result = A64FPSub(n, m, N, &with);
			expected = FPSub(n, m, N, &without);
			break;
		case 2U:
			result = A64FPMul(n, m, N, &with);
			expected = FPMul(n, m, N, &without);
			break;
		case 3U:
			result = A64FPDiv(n, m, N, &with);
			expected = FPDiv(n, m, N, &without);
			break;
		case 4U:
			result = A64FPSqrt(n, N, &with);
			expected = FPSqrt(n, N, &without);
			break;
		default:
			result = A64FPMulAdd(a, n, m, N, &with);
			expected = FPMulAdd(a, n, m, N, &without);
			break;
		}
		if ((result != expected) || (with != without)) {
			printf("operation %u of %u bits: 0x%llx 0x%llx 0x%llx status 0x%x: 0x%llx 0x%x, expected 0x%llx 0x%x\n",
				(k >> 1U) % 6U, N, a, n, m, before, result, with, expected, without);
			failures++;
			if (failures > 20) {
				return;
			}
		}
	}
}

int main(void)
{
	test_enabled();
	test_disabled();
	test_operations();
	test_unary_operations();
	test_instructions();
	test_conversions();
	test_host();
	if (failures != 0) {
		printf("%d failures\n", failures);
		return 1;
	}
	printf("all A64 floating-point tests passed\n");
	return 0;
}
