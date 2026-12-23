/*
 * The A64 pseudo-code (a64_*.h) through the test profile. The expected
 * values are worked out by hand from the Arm ARM's pseudo-code; the targets
 * compare the instructions with QEMU and a processor on random operands.
 */
#include "arm_common/a64_pseudo_dp.h"
#include "arm_common/a64_pseudo_branch.h"
#include "arm_common/a64_pseudo_ls.h"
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

#define NZCV(core) (((core).flags.n << 3) | ((core).flags.z << 2) | ((core).flags.c << 1) | (core).flags.v)
#define ALL_ONES 0xFFFFFFFFFFFFFFFFULL

static TargetCoreType new_core(void)
{
	TargetCoreType core;
	uint32 i;

	memset(&core, 0, sizeof(core));
	for (i = 0U; i < TEST_MEMORY_SIZE; i++) {
		core.memory[i] = (uint8)(0x80U + i);
	}
	core.pc = 0x4000U;
	return core;
}

static void set_flags(TargetCoreType *core, uint32 nzcv)
{
	core->flags.n = (uint8)((nzcv >> 3U) & 1U);
	core->flags.z = (uint8)((nzcv >> 2U) & 1U);
	core->flags.c = (uint8)((nzcv >> 1U) & 1U);
	core->flags.v = (uint8)(nzcv & 1U);
}

static void test_helpers(void)
{
	/* the flag values for which each condition holds, one bit per NZCV value */
	static const uint32 holds[16] = {
		0xF0F0U, 0x0F0FU, 0xCCCCU, 0x3333U, 0xFF00U, 0x00FFU, 0xAAAAU, 0x5555U,
		0x0C0CU, 0xF3F3U, 0xAA55U, 0x55AAU, 0x0A05U, 0xF5FAU, 0xFFFFU, 0xFFFFU,
	};
	TargetCoreType core = new_core();
	uint64 wmask;
	uint64 tmask;
	uint32 cond;
	uint32 nzcv;

	for (cond = 0U; cond < 16U; cond++) {
		for (nzcv = 0U; nzcv < 16U; nzcv++) {
			set_flags(&core, nzcv);
			CHECK(A64ConditionHolds(cond, &core.flags) != 0, (holds[cond] >> nzcv) & 1U);
		}
	}
	CHECK(A64DecodeBitMasks(0U, 0x3FU, 0U, TRUE, &wmask, &tmask), FALSE);	/* len < 1 */
	CHECK(A64DecodeBitMasks(0U, 0x3EU, 0U, TRUE, &wmask, &tmask), FALSE);	/* len = 0 */
	CHECK(A64DecodeBitMasks(1U, 0x3FU, 0U, TRUE, &wmask, &tmask), FALSE);	/* all ones */
	CHECK(A64DecodeBitMasks(1U, 0x3FU, 0U, FALSE, &wmask, &tmask), TRUE);
	CHECK(wmask, ALL_ONES);
	CHECK(A64DecodeBitMasks(0U, 0x3CU, 0U, TRUE, &wmask, &tmask), TRUE);	/* 2-bit elements */
	CHECK(wmask, 0x5555555555555555ULL);
	CHECK(A64DecodeBitMasks(0U, 0x33U, 4U, TRUE, &wmask, &tmask), TRUE);	/* 0x0F in bytes, ROR 4 */
	CHECK(wmask, 0xF0F0F0F0F0F0F0F0ULL);
	CHECK(A64Crc32(0xFFFFFFFFU, '1', 1U, 0xEDB88320U) ^ 0xFFFFFFFFU, 0x83DCEFB7U);	/* crc32("1") */
}

static void test_addsub(void)
{
	TargetCoreType core = new_core();
	a64_addsub_imm_input_type imm = { 64U, 1U, 2U, 0x10U, 1U, FALSE, FALSE };
	a64_addsub_shift_input_type shift = { 64U, 1U, 2U, 3U, A64ShiftType_LSL, 4U, FALSE, FALSE };
	a64_addsub_ext_input_type ext = { 64U, 1U, 31U, 3U, A64ExtendType_SXTB, 2U, FALSE, FALSE };
	a64_addsub_carry_input_type carry = { 32U, 1U, 2U, 3U, FALSE, TRUE };

	core.x[2] = 5U;
	CHECK(a64_pseudo_addsub_imm(&core, &imm), STD_E_OK);
	CHECK(core.x[1], 0x10005U);
	imm.sh = 0U;
	imm.sub_op = TRUE;
	imm.setflags = TRUE;
	imm.imm12 = 5U;
	(void)a64_pseudo_addsub_imm(&core, &imm);
	CHECK(core.x[1], 0U);
	CHECK(NZCV(core), 6U);
	imm.d = 31U;		/* CMP: XZR, not SP */
	core.sp = 0x100U;
	(void)a64_pseudo_addsub_imm(&core, &imm);
	CHECK(core.sp, 0x100U);
	imm.setflags = FALSE;	/* SP = SP - 5 */
	imm.n = 31U;
	(void)a64_pseudo_addsub_imm(&core, &imm);
	CHECK(core.sp, 0xFBU);

	core.x[2] = 0x7FFFFFFFFFFFFFF0ULL;
	core.x[3] = 1U;
	(void)a64_pseudo_addsub_shift(&core, &shift);
	CHECK(core.x[1], 0x8000000000000000ULL);
	shift.setflags = TRUE;
	(void)a64_pseudo_addsub_shift(&core, &shift);
	CHECK(NZCV(core), 9U);
	shift.sub_op = TRUE;
	shift.shift_type = A64ShiftType_LSR;
	shift.n = 31U;
	(void)a64_pseudo_addsub_shift(&core, &shift);		/* 0 - 0 */
	CHECK(core.x[1], 0U);
	CHECK(NZCV(core), 6U);
	shift.shift_type = A64ShiftType_ROR;
	CHECK(a64_pseudo_addsub_shift(&core, &shift), STD_E_DECODE);
	shift.shift_type = A64ShiftType_LSL;
	shift.datasize = 32U;
	shift.shift_amount = 32U;
	CHECK(a64_pseudo_addsub_shift(&core, &shift), STD_E_DECODE);

	core.sp = 0x100U;
	core.x[3] = 0x12FFU;		/* SXTB: -1, LSL #2: -4 */
	(void)a64_pseudo_addsub_ext(&core, &ext);
	CHECK(core.x[1], 0xFCU);
	ext.extend_type = A64ExtendType_UXTH;
	ext.sub_op = TRUE;
	ext.setflags = TRUE;
	ext.shift = 0U;
	(void)a64_pseudo_addsub_ext(&core, &ext);
	CHECK(core.x[1], 0x100ULL - 0x12FFULL);
	CHECK(NZCV(core), 8U);
	ext.datasize = 32U;		/* UXTX of a 32-bit operand is the whole of it */
	ext.extend_type = A64ExtendType_UXTX;
	(void)a64_pseudo_addsub_ext(&core, &ext);
	CHECK(core.x[1], 0xFFFFEE01U);
	ext.shift = 5U;
	CHECK(a64_pseudo_addsub_ext(&core, &ext), STD_E_DECODE);

	core.x[2] = 0xFFFFFFFFU;
	core.x[3] = 0U;
	set_flags(&core, 2U);
	(void)a64_pseudo_addsub_carry(&core, &carry);		/* 0xFFFFFFFF + 0 + 1 */
	CHECK(core.x[1], 0U);
	CHECK(NZCV(core), 6U);
	carry.sub_op = TRUE;
	carry.setflags = FALSE;
	set_flags(&core, 0U);
	(void)a64_pseudo_addsub_carry(&core, &carry);		/* 0xFFFFFFFF - 0 - 1 */
	CHECK(core.x[1], 0xFFFFFFFEU);
	CHECK(NZCV(core), 0U);
	/* the carry out when the result equals the first operand */
	carry.sub_op = TRUE;
	carry.setflags = TRUE;
	set_flags(&core, 2U);
	(void)a64_pseudo_addsub_carry(&core, &carry);		/* 0xFFFFFFFF - 0 */
	CHECK(core.x[1], 0xFFFFFFFFU);
	CHECK(NZCV(core), 0xAU);
}

static void test_logical(void)
{
	TargetCoreType core = new_core();
	a64_logical_imm_input_type imm = { 32U, 1U, 2U, 0U, 7U, 0U, A64LogicalOp_AND, TRUE };	/* 0xFF */
	a64_logical_shift_input_type shift = { 32U, 1U, 2U, 3U, A64ShiftType_ROR, 4U, A64LogicalOp_ORR, FALSE, FALSE };

	core.x[2] = 0xFFFFFF00U;
	(void)a64_pseudo_logical_imm(&core, &imm);
	CHECK(core.x[1], 0U);
	CHECK(NZCV(core), 4U);
	imm.op = A64LogicalOp_EOR;
	imm.setflags = FALSE;
	imm.d = 31U;
	(void)a64_pseudo_logical_imm(&core, &imm);
	CHECK(core.sp, 0xFFFFFFFFU);
	imm.imms = 0x3FU;
	CHECK(a64_pseudo_logical_imm(&core, &imm), STD_E_DECODE);

	core.x[2] = 0U;
	core.x[3] = 0x1000000FU;
	(void)a64_pseudo_logical_shift(&core, &shift);
	CHECK(core.x[1], 0xF1000000U);
	shift.invert = TRUE;
	shift.setflags = TRUE;
	shift.op = A64LogicalOp_AND;
	shift.shift_type = A64ShiftType_ASR;
	shift.shift_amount = 0U;
	core.x[2] = 0xFFFFFFFFU;
	(void)a64_pseudo_logical_shift(&core, &shift);
	CHECK(core.x[1], 0xEFFFFFF0U);
	CHECK(NZCV(core), 8U);
	shift.shift_amount = 32U;
	CHECK(a64_pseudo_logical_shift(&core, &shift), STD_E_DECODE);
}

static void test_moves(void)
{
	TargetCoreType core = new_core();
	a64_movewide_input_type wide = { 64U, 1U, 0x1234U, 16U };
	a64_adr_input_type adr = { 1U, 0U - 0x1000ULL };
	a64_extract_input_type extract = { 32U, 1U, 2U, 3U, 8U };

	(void)a64_pseudo_movz(&core, &wide);
	CHECK(core.x[1], 0x12340000U);
	wide.pos = 48U;
	(void)a64_pseudo_movk(&core, &wide);
	CHECK(core.x[1], 0x1234000012340000ULL);
	wide.datasize = 32U;
	wide.pos = 0U;
	(void)a64_pseudo_movn(&core, &wide);
	CHECK(core.x[1], 0xFFFFEDCBU);

	core.pc = 0x4004U;
	(void)a64_pseudo_adr(&core, &adr);
	CHECK(core.x[1], 0x3004U);
	(void)a64_pseudo_adrp(&core, &adr);
	CHECK(core.x[1], 0x3000U);

	core.x[2] = 0x11223344U;
	core.x[3] = 0x55667788U;
	(void)a64_pseudo_extr(&core, &extract);
	CHECK(core.x[1], 0x44556677U);
	extract.lsb = 0U;
	(void)a64_pseudo_extr(&core, &extract);
	CHECK(core.x[1], 0x55667788U);
	extract.lsb = 32U;
	CHECK(a64_pseudo_extr(&core, &extract), STD_E_DECODE);
}

static void test_bitfield(void)
{
	TargetCoreType core = new_core();
	a64_bitfield_input_type in = { 32U, 1U, 2U, 4U, 11U };	/* bits 11:4 */
	a64_bitfield_input_type insert = { 64U, 1U, 2U, 56U, 3U };	/* bits 3:0 to 11:8 */

	core.x[2] = 0xABCU;
	(void)a64_pseudo_ubfm(&core, &in);
	CHECK(core.x[1], 0xABU);
	(void)a64_pseudo_sbfm(&core, &in);
	CHECK(core.x[1], 0xFFFFFFABU);
	core.x[2] = 0x2BCU;
	(void)a64_pseudo_sbfm(&core, &in);
	CHECK(core.x[1], 0x2BU);
	core.x[1] = ALL_ONES;
	(void)a64_pseudo_bfm(&core, &insert);
	CHECK(core.x[1], 0xFFFFFFFFFFFFFCFFULL);
	in.immr = 32U;
	CHECK(a64_pseudo_ubfm(&core, &in), STD_E_DECODE);
	CHECK(a64_pseudo_sbfm(&core, &in), STD_E_DECODE);
	in.immr = 0U;
	in.imms = 32U;
	CHECK(a64_pseudo_bfm(&core, &in), STD_E_DECODE);
}

static void test_one_and_two_sources(void)
{
	TargetCoreType core = new_core();
	a64_unary_input_type one = { 64U, 1U, 2U };
	a64_binary_input_type two = { 32U, 1U, 2U, 3U };
	a64_crc32_input_type crc = { 1U, 2U, 3U, 8U, FALSE };

	core.x[2] = 0x0011223344556677ULL;
	(void)a64_pseudo_rbit(&core, &one);
	CHECK(core.x[1], 0xEE66AA22CC448800ULL);
	(void)a64_pseudo_rev16(&core, &one);
	CHECK(core.x[1], 0x1100332255447766ULL);
	(void)a64_pseudo_rev32(&core, &one);
	CHECK(core.x[1], 0x3322110077665544ULL);
	(void)a64_pseudo_rev(&core, &one);
	CHECK(core.x[1], 0x7766554433221100ULL);
	(void)a64_pseudo_clz(&core, &one);
	CHECK(core.x[1], 11U);
	(void)a64_pseudo_cls(&core, &one);
	CHECK(core.x[1], 10U);
	core.x[2] = ALL_ONES;
	(void)a64_pseudo_cls(&core, &one);
	CHECK(core.x[1], 63U);
	core.x[2] = 0U;
	(void)a64_pseudo_clz(&core, &one);
	CHECK(core.x[1], 64U);

	core.x[2] = 0x80000000U;
	core.x[3] = 0xFFFFFFFFU;
	(void)a64_pseudo_sdiv(&core, &two);		/* the most negative by -1 */
	CHECK(core.x[1], 0x80000000U);
	(void)a64_pseudo_udiv(&core, &two);
	CHECK(core.x[1], 0U);
	core.x[2] = 7U;
	core.x[3] = 0xFFFFFFFEU;
	(void)a64_pseudo_sdiv(&core, &two);		/* 7 / -2 */
	CHECK(core.x[1], 0xFFFFFFFDU);
	core.x[3] = 0U;
	(void)a64_pseudo_sdiv(&core, &two);
	CHECK(core.x[1], 0U);
	(void)a64_pseudo_udiv(&core, &two);
	CHECK(core.x[1], 0U);

	core.x[2] = 0x80000001U;
	core.x[3] = 33U;				/* modulo 32: 1 */
	(void)a64_pseudo_lslv(&core, &two);
	CHECK(core.x[1], 2U);
	(void)a64_pseudo_lsrv(&core, &two);
	CHECK(core.x[1], 0x40000000U);
	(void)a64_pseudo_asrv(&core, &two);
	CHECK(core.x[1], 0xC0000000U);
	(void)a64_pseudo_rorv(&core, &two);
	CHECK(core.x[1], 0xC0000000U);

	core.x[2] = ALL_ONES;
	core.x[3] = ALL_ONES;
	(void)a64_pseudo_umulh(&core, &two);
	CHECK(core.x[1], 0xFFFFFFFFFFFFFFFEULL);
	(void)a64_pseudo_smulh(&core, &two);		/* -1 * -1 */
	CHECK(core.x[1], 0U);
	core.x[3] = 2U;
	(void)a64_pseudo_smulh(&core, &two);		/* -1 * 2 */
	CHECK(core.x[1], ALL_ONES);
	core.x[2] = 2U;
	(void)a64_pseudo_smulh(&core, &two);
	CHECK(core.x[1], 0U);

	/* The check values of CRC-32 and CRC-32C for "12345678" */
	core.x[2] = 0xFFFFFFFFU;
	core.x[3] = 0x3837363534333231ULL;
	(void)a64_pseudo_crc32(&core, &crc);
	CHECK(core.x[1] ^ 0xFFFFFFFFU, 0x9AE0DAAFU);
	crc.crc32c = TRUE;
	(void)a64_pseudo_crc32(&core, &crc);
	CHECK(core.x[1] ^ 0xFFFFFFFFU, 0x6087809AU);
}

static void test_three_sources_and_conditions(void)
{
	TargetCoreType core = new_core();
	a64_madd_input_type madd = { 32U, 1U, 2U, 3U, 4U, FALSE };
	a64_maddl_input_type maddl = { 1U, 2U, 3U, 31U, FALSE, FALSE };
	a64_condsel_input_type sel = { 32U, 1U, 2U, 3U, 0U, TRUE, TRUE };	/* CSNEG EQ */
	a64_condcmp_input_type cmp = { 64U, 2U, 3U, 0U, 9U, TRUE };		/* CCMP EQ */

	core.x[2] = 0xFFFFFFFFU;
	core.x[3] = 3U;
	core.x[4] = 10U;
	(void)a64_pseudo_madd(&core, &madd);
	CHECK(core.x[1], 7U);
	madd.sub_op = TRUE;
	(void)a64_pseudo_madd(&core, &madd);
	CHECK(core.x[1], 13U);
	(void)a64_pseudo_maddl(&core, &maddl);
	CHECK(core.x[1], 0U - 3ULL);
	maddl.is_unsigned = TRUE;
	maddl.sub_op = TRUE;
	(void)a64_pseudo_maddl(&core, &maddl);
	CHECK(core.x[1], 0U - 0x2FFFFFFFDULL);

	set_flags(&core, 4U);
	(void)a64_pseudo_condsel(&core, &sel);
	CHECK(core.x[1], 0xFFFFFFFFU);
	set_flags(&core, 0U);
	(void)a64_pseudo_condsel(&core, &sel);
	CHECK(core.x[1], 0xFFFFFFFDU);
	sel.else_inv = FALSE;
	sel.else_inc = FALSE;
	(void)a64_pseudo_condsel(&core, &sel);
	CHECK(core.x[1], 3U);

	core.x[2] = 3U;
	(void)a64_pseudo_condcmp(&core, &cmp);		/* the condition fails */
	CHECK(NZCV(core), 9U);
	set_flags(&core, 4U);
	(void)a64_pseudo_condcmp(&core, &cmp);
	CHECK(NZCV(core), 6U);
	cmp.sub_op = FALSE;
	(void)a64_pseudo_condcmp(&core, &cmp);
	CHECK(NZCV(core), 0U);
}

static void test_branches(void)
{
	TargetCoreType core = new_core();
	a64_b_input_type b = { 0U - 8ULL };
	a64_bcond_input_type bcond = { 1U, 0x20U };
	a64_cb_input_type cb = { 32U, 1U, 0x40U, TRUE };
	a64_tb_input_type tb = { 1U, 40U, 0x80U, 1U };
	a64_br_input_type br = { 30U };

	(void)a64_pseudo_b(&core, &b);
	CHECK(core.next_pc, 0x3FF8U);
	core.next_pc = 0U;
	(void)a64_pseudo_bl(&core, &b);
	CHECK(core.next_pc, 0x3FF8U);
	CHECK(core.x[30], 0x4004U);
	(void)a64_pseudo_bcond(&core, &bcond);		/* NE */
	CHECK(core.next_pc, 0x4020U);
	core.next_pc = 0U;
	set_flags(&core, 4U);
	(void)a64_pseudo_bcond(&core, &bcond);
	CHECK(core.next_pc, 0U);
	core.x[1] = 0x100000000ULL;			/* W1 is zero */
	(void)a64_pseudo_cb(&core, &cb);
	CHECK(core.next_pc, 0x4040U);
	core.next_pc = 0U;
	cb.datasize = 64U;
	(void)a64_pseudo_cb(&core, &cb);
	CHECK(core.next_pc, 0U);
	(void)a64_pseudo_tb(&core, &tb);
	CHECK(core.next_pc, 0U);
	core.x[1] = 1ULL << 40;
	(void)a64_pseudo_tb(&core, &tb);
	CHECK(core.next_pc, 0x4080U);
	core.x[30] = 0x5000U;
	(void)a64_pseudo_br(&core, &br);
	CHECK(core.next_pc, 0x5000U);
	core.next_pc = 0U;
	(void)a64_pseudo_blr(&core, &br);		/* the target is read before X30 is written */
	CHECK(core.next_pc, 0x5000U);
	CHECK(core.x[30], 0x4004U);
}

static void test_single_load_store(void)
{
	TargetCoreType core = new_core();
	a64_ls_imm_input_type imm = { 16U, 32U, TRUE, 1U, 2U, 2U, A64Index_OFFSET, A64AccessType_UNPRIV };
	a64_ls_reg_input_type reg = { 8U, 64U, FALSE, 1U, 2U, 3U, A64ExtendType_SXTW, 0U };
	a64_ls_lit_input_type lit = { 32U, TRUE, 1U, 0U - 0x3000ULL };

	core.x[2] = TEST_MEMORY;
	CHECK(a64_pseudo_ldr_imm(&core, &imm), STD_E_OK);
	CHECK(core.x[1], 0xFFFF8382U);
	CHECK(core.last_type, A64AccessType_UNPRIV);
	CHECK(core.x[2], TEST_MEMORY);
	imm.is_signed = FALSE;
	imm.index = A64Index_PRE;
	(void)a64_pseudo_ldr_imm(&core, &imm);
	CHECK(core.x[1], 0x8382U);
	CHECK(core.x[2], TEST_MEMORY + 2U);
	imm.index = A64Index_POST;
	(void)a64_pseudo_ldr_imm(&core, &imm);
	CHECK(core.x[1], 0x8382U);
	CHECK(core.x[2], TEST_MEMORY + 4U);
	core.x[1] = 0x11223344U;
	(void)a64_pseudo_str_imm(&core, &imm);
	CHECK(core.memory[4], 0x44U);
	CHECK(core.memory[5], 0x33U);
	CHECK(core.memory[6], 0x86U);
	CHECK(core.x[2], TEST_MEMORY + 6U);
	imm.index = A64Index_OFFSET;
	(void)a64_pseudo_str_imm(&core, &imm);
	CHECK(core.memory[8], 0x44U);
	CHECK(core.x[2], TEST_MEMORY + 6U);
	/* a fault leaves the registers as they were */
	imm.index = A64Index_PRE;
	core.x[2] = 0U;
	CHECK(a64_pseudo_ldr_imm(&core, &imm), STD_E_SEGV);
	CHECK(a64_pseudo_str_imm(&core, &imm), STD_E_SEGV);
	CHECK(core.x[1], 0x11223344U);
	CHECK(core.x[2], 0U);
	imm.n = 31U;		/* SP not aligned */
	core.sp = TEST_MEMORY + 8U;
	CHECK(a64_pseudo_ldr_imm(&core, &imm), STD_E_SEGV);
	CHECK(a64_pseudo_str_imm(&core, &imm), STD_E_SEGV);
	core.sp = TEST_MEMORY + 16U;
	CHECK(a64_pseudo_ldr_imm(&core, &imm), STD_E_OK);
	CHECK(core.sp, TEST_MEMORY + 18U);

	core.x[2] = TEST_MEMORY + 0x20U;
	core.x[3] = 0x5FFFFFFFFULL;		/* SXTW: -1 */
	(void)a64_pseudo_ldr_reg(&core, &reg);
	CHECK(core.x[1], 0x9FU);
	reg.is_signed = TRUE;
	(void)a64_pseudo_ldr_reg(&core, &reg);
	CHECK(core.x[1], 0xFFFFFFFFFFFFFF9FULL);
	core.x[1] = 0x55U;
	(void)a64_pseudo_str_reg(&core, &reg);
	CHECK(core.memory[0x1F], 0x55U);
	CHECK(a64_pseudo_prfm_reg(&core, &reg), STD_E_OK);
	core.x[2] = 0U;
	CHECK(a64_pseudo_ldr_reg(&core, &reg), STD_E_SEGV);
	reg.n = 31U;
	core.sp = 1U;
	CHECK(a64_pseudo_str_reg(&core, &reg), STD_E_SEGV);
	reg.extend_type = A64ExtendType_UXTB;
	CHECK(a64_pseudo_ldr_reg(&core, &reg), STD_E_DECODE);
	CHECK(a64_pseudo_str_reg(&core, &reg), STD_E_DECODE);
	CHECK(a64_pseudo_prfm_reg(&core, &reg), STD_E_DECODE);

	(void)a64_pseudo_ldr_lit(&core, &lit);
	CHECK(core.x[1], 0xFFFFFFFF83828180ULL);
	lit.is_signed = FALSE;
	(void)a64_pseudo_ldr_lit(&core, &lit);
	CHECK(core.x[1], 0x83828180U);
	lit.offset = 0U;
	CHECK(a64_pseudo_ldr_lit(&core, &lit), STD_E_SEGV);
}

static void test_pairs(void)
{
	TargetCoreType core = new_core();
	a64_ls_pair_input_type in = { 32U, TRUE, 1U, 3U, 2U, 8U, A64Index_POST };
	uint32 failing;

	core.x[2] = TEST_MEMORY;
	(void)a64_pseudo_ldp(&core, &in);
	CHECK(core.x[1], 0xFFFFFFFF83828180ULL);
	CHECK(core.x[3], 0xFFFFFFFF87868584ULL);
	CHECK(core.x[2], TEST_MEMORY + 8U);
	in.is_signed = FALSE;
	in.index = A64Index_PRE;
	(void)a64_pseudo_ldp(&core, &in);
	CHECK(core.x[1], 0x93929190U);
	CHECK(core.x[2], TEST_MEMORY + 16U);
	in.index = A64Index_OFFSET;
	(void)a64_pseudo_ldp(&core, &in);
	CHECK(core.x[3], 0x9F9E9D9CU);
	CHECK(core.x[2], TEST_MEMORY + 16U);
	core.x[1] = 0x01020304U;
	core.x[3] = 0x05060708U;
	(void)a64_pseudo_stp(&core, &in);
	CHECK(core.memory[24], 4U);
	CHECK(core.memory[28], 8U);
	in.index = A64Index_POST;
	(void)a64_pseudo_stp(&core, &in);
	CHECK(core.memory[16], 4U);
	CHECK(core.x[2], TEST_MEMORY + 24U);
	/* a fault on either half: no write-back */
	for (failing = 1U; failing <= 2U; failing++) {
		core.accesses = 0U;
		core.failing_access = failing;
		CHECK(a64_pseudo_ldp(&core, &in), STD_E_SEGV);
		core.accesses = 0U;
		CHECK(a64_pseudo_stp(&core, &in), STD_E_SEGV);
		CHECK(core.x[2], TEST_MEMORY + 24U);
	}
	in.n = 31U;
	core.sp = 8U;
	CHECK(a64_pseudo_ldp(&core, &in), STD_E_SEGV);
	CHECK(a64_pseudo_stp(&core, &in), STD_E_SEGV);
}

static void test_exclusives(void)
{
	TargetCoreType core = new_core();
	a64_ls_exclusive_input_type one = { 32U, FALSE, 4U, 1U, 31U, 2U };
	a64_ls_exclusive_input_type pair = { 64U, TRUE, 4U, 1U, 3U, 2U };
	uint32 failing;

	core.x[2] = TEST_MEMORY;
	(void)a64_pseudo_ldxr(&core, &one);
	CHECK(core.x[1], 0x83828180U);
	CHECK(core.last_type, A64AccessType_EXCLUSIVE);
	core.x[1] = 0x11U;
	(void)a64_pseudo_stxr(&core, &one);
	CHECK(core.x[4], 0U);
	CHECK(core.memory[0], 0x11U);
	core.x[1] = 0x22U;
	(void)a64_pseudo_stxr(&core, &one);		/* a second one fails and stores nothing */
	CHECK(core.x[4], 1U);
	CHECK(core.memory[0], 0x11U);
	(void)a64_pseudo_ldxr(&core, &one);
	(void)a64_pseudo_clrex(&core);
	(void)a64_pseudo_stxr(&core, &one);
	CHECK(core.x[4], 1U);

	core.x[2] = TEST_MEMORY + 16U;
	(void)a64_pseudo_ldxr(&core, &pair);
	CHECK(core.x[1], 0x9796959493929190ULL);
	CHECK(core.x[3], 0x9F9E9D9C9B9A9998ULL);
	core.x[3] = 0x33U;
	(void)a64_pseudo_stxr(&core, &pair);
	CHECK(core.x[4], 0U);
	CHECK(core.memory[24], 0x33U);

	for (failing = 1U; failing <= 2U; failing++) {
		core.accesses = 0U;
		core.failing_access = failing;
		CHECK(a64_pseudo_ldxr(&core, &pair), STD_E_SEGV);
		core.accesses = 0U;
		core.monitor = TRUE;
		core.monitor_size = 16U;
		CHECK(a64_pseudo_stxr(&core, &pair), STD_E_SEGV);
	}
	core.x[2] = TEST_MEMORY + 8U;			/* a pair is aligned to 16 bytes */
	core.last_fault_write = TRUE;
	CHECK(a64_pseudo_ldxr(&core, &pair), STD_E_INVALID);
	CHECK(core.last_fault_write, FALSE);
	CHECK(a64_pseudo_stxr(&core, &pair), STD_E_INVALID);
	CHECK(core.last_fault_write, TRUE);
	pair.n = 31U;
	core.sp = 8U;
	CHECK(a64_pseudo_ldxr(&core, &pair), STD_E_SEGV);
	CHECK(a64_pseudo_stxr(&core, &pair), STD_E_SEGV);
}

int main(void)
{
	test_helpers();
	test_addsub();
	test_logical();
	test_moves();
	test_bitfield();
	test_one_and_two_sources();
	test_three_sources_and_conditions();
	test_branches();
	test_single_load_store();
	test_pairs();
	test_exclusives();
	if (failures != 0) {
		printf("%d failures\n", failures);
		return 1;
	}
	printf("a64: OK\n");
	return 0;
}
