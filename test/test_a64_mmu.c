/*
 * The A64 address translation (a64_pseudo_mmu.h) through the test profile.
 * The expected values are worked out by hand from the Arm ARM's pseudo-code;
 * the targets compare them with QEMU.
 */
#include "arm_common/a64_pseudo_mmu.h"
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
#define L1 0x10000U
#define L2 0x20000U
#define L3 0x30000U
#define ROOT0 0x40000U
#define TABLE 3U
#define PAGE 3U
#define BLOCK 1U
#define LEAF (A64_DESC_AF | A64_DESC_NG | (2U << 8U) | (1U << 2U))	/* SH = 2, AttrIndx = 1 */

/* 4 KiB, 39-bit ranges, 48 bits of output asked for, 44 there; the page 0x7654321000 of either range is at 0x89ABC000 */
#define VA 0x7654321000ULL
#define HIGH_VA (VA | 0xFFFFFF8000000000ULL)

static TargetCoreType translating_core(uint64 leaf)
{
	TargetCoreType core;

	memset(&core, 0, sizeof(core));
	core.pstate.el = 1U;
	core.pstate.sp = 1U;
	core.pc = 0x1000U;
	REG(ID_AA64MMFR0_EL1) = 4U;
	REG(SCTLR_EL1) = A64_SCTLR_M;
	REG(SCTLR_EL2) = A64_SCTLR_M;
	REG(TCR_EL1) = 25U | (25U << 16U) | (2U << 30U) | (5ULL << 32U);
	REG(TCR_EL2) = 25U | (5U << 16U);
	REG(TTBR0_EL1) = L1 | (7ULL << 48U);
	REG(TTBR1_EL1) = L1;
	REG(TTBR0_EL2) = L1;
	REG(MAIR_EL1) = 0x4400U | 0xFFU;
	REG(MAIR_EL2) = 0xBB00U;
	core.descriptors[0].address = L1 + (8U * 0x1D9U);
	core.descriptors[0].value = L2 | TABLE;
	core.descriptors[1].address = L2 + (8U * 0xA1U);
	core.descriptors[1].value = L3 | TABLE;
	core.descriptors[2].address = L3 + (8U * 0x121U);
	core.descriptors[2].value = 0x89ABC000U | leaf;
	core.descriptors[3].address = ~0ULL;
	return core;
}

static A64TranslationType translate(TargetCoreType *core, uint32 el, uint64 address)
{
	A64TranslationType translation;

	a64_translate(core, el, address, &translation);
	return translation;
}

static void test_page(void)
{
	TargetCoreType core = translating_core(LEAF | A64_DESC_AP1 | PAGE);
	A64TranslationType t = translate(&core, 1U, VA + 0x123U);

	CHECK(t.fault, A64_FSC_NONE);
	CHECK(t.address, 0x89ABC123U);
	CHECK(t.mask, 0xFFFU);
	CHECK(t.level, 3U);
	CHECK(t.attributes, 0x44U);
	CHECK(t.shareability, 2U);
	CHECK(t.global, FALSE);
	CHECK(t.disabled, FALSE);
	CHECK(t.allowed_el0, 7U);
	CHECK(t.allowed_high, 3U);		/* what EL0 writes EL1 does not execute */
	t = translate(&core, 0U, HIGH_VA);
	CHECK(t.fault, A64_FSC_NONE);
	CHECK(t.address, 0x89ABC000U);
	t = translate(&core, 2U, VA);
	CHECK(t.fault, A64_FSC_NONE);
	CHECK(t.global, TRUE);
	CHECK(t.attributes, 0xBBU);
	CHECK(t.allowed_el0, 0U);
	CHECK(t.allowed_high, 7U);
	/* one range only at EL2 */
	CHECK(translate(&core, 2U, HIGH_VA).fault, A64_FSC_TRANSLATION);
}

/* {bits of the page, of the table above it, WXN, EL0, EL1, EL2} */
static void test_permissions(void)
{
	static const struct {
		uint64 page;
		uint64 table;
		uint64 sctlr;
		uint32 el0;
		uint32 el1;
		uint32 el2;
	} cases[] = {
		{ 0U, 0U, 0U, 4U, 7U, 7U },
		{ A64_DESC_AP2, 0U, 0U, 4U, 5U, 5U },
		{ A64_DESC_AP1 | A64_DESC_AP2, 0U, 0U, 5U, 5U, 5U },
		{ A64_DESC_AP1, 0U, 0U, 7U, 3U, 7U },
		{ A64_DESC_UXN, 0U, 0U, 0U, 7U, 3U },
		{ A64_DESC_PXN, 0U, 0U, 4U, 3U, 7U },
		{ A64_DESC_AP1, A64_DESC_APTABLE0, 0U, 4U, 7U, 7U },
		{ A64_DESC_AP1, A64_DESC_APTABLE1, 0U, 5U, 5U, 5U },
		{ 0U, A64_DESC_UXNTABLE, 0U, 0U, 7U, 3U },
		{ 0U, A64_DESC_PXNTABLE, 0U, 4U, 3U, 7U },
		{ 0U, 0U, A64_SCTLR_WXN, 4U, 3U, 3U },
		{ A64_DESC_AP1, 0U, A64_SCTLR_WXN, 3U, 3U, 3U },
		{ A64_DESC_AP2 | A64_DESC_AP1, 0U, A64_SCTLR_WXN, 5U, 5U, 5U },
	};
	uint32 i;

	for (i = 0U; i < (sizeof(cases) / sizeof(cases[0])); i++) {
		TargetCoreType core = translating_core(LEAF | PAGE | cases[i].page);
		A64TranslationType t;

		core.descriptors[1].value |= cases[i].table;
		REG(SCTLR_EL1) |= cases[i].sctlr;
		REG(SCTLR_EL2) |= cases[i].sctlr;
		t = translate(&core, 1U, VA);
		CHECK((t.allowed_el0 << 8U) | t.allowed_high, (cases[i].el0 << 8U) | cases[i].el1);
		t = translate(&core, 2U, VA);
		CHECK((t.allowed_el0 << 8U) | t.allowed_high, cases[i].el2);
	}
}

static void test_access_fault(void)
{
	TargetCoreType core = translating_core(LEAF | A64_DESC_AP2 | A64_DESC_UXN | PAGE);
	A64TranslationType t = translate(&core, 1U, VA);

	CHECK(a64_access_fault(&t, 1U, A64Permission_READ), A64_FSC_NONE);
	CHECK(a64_access_fault(&t, 1U, A64Permission_WRITE), 0x0FU);
	CHECK(a64_access_fault(&t, 1U, A64Permission_EXECUTE), A64_FSC_NONE);
	CHECK(a64_access_fault(&t, 1U, A64Permission_MAINTENANCE), A64_FSC_NONE);
	CHECK(a64_access_fault(&t, 0U, A64Permission_READ), 0x0FU);
	CHECK(a64_access_fault(&t, 0U, A64Permission_EXECUTE), 0x0FU);
	CHECK(a64_access_fault(&t, 0U, A64Permission_MAINTENANCE), 0x0FU);
	core.descriptors[2].value = 0U;
	t = translate(&core, 1U, VA);
	CHECK(a64_access_fault(&t, 1U, A64Permission_MAINTENANCE), 0x07U);
}

static void test_walk_faults(void)
{
	TargetCoreType core = translating_core(LEAF | PAGE);

	core.descriptors[2].value &= ~(uint64)A64_DESC_AF;
	CHECK(translate(&core, 1U, VA).fault, 0x0BU);
	core.descriptors[2].value |= 1ULL << 44U;		/* before the access flag */
	CHECK(translate(&core, 1U, VA).fault, 0x03U);
	core.descriptors[2].value = LEAF | BLOCK;		/* reserved at level 3 */
	CHECK(translate(&core, 1U, VA).fault, 0x07U);
	core.descriptors[2].address = ~0ULL;
	CHECK(translate(&core, 1U, VA).fault, 0x17U);
	core.descriptors[1].value = (1ULL << 45U) | TABLE;
	CHECK(translate(&core, 1U, VA).fault, 0x02U);
	core.descriptors[1].value = 0x89A00000U | LEAF | BLOCK;
	CHECK(translate(&core, 1U, VA).address, 0x89B21000U);
	CHECK(translate(&core, 1U, VA).mask, 0x1FFFFFU);
	core.descriptors[0].value = 0x80000000U | LEAF | BLOCK;
	CHECK(translate(&core, 1U, VA).address, 0x94321000U);
	core.descriptors[0].value = TABLE & ~1U;
	CHECK(translate(&core, 1U, VA).fault, 0x05U);
	REG(TTBR0_EL1) = 1ULL << 44U;
	CHECK(translate(&core, 1U, VA).fault, 0x00U);
	/* 48 bits: from level 0, where there is no block */
	core = translating_core(LEAF | PAGE);
	REG(TCR_EL1) = 16U | (5ULL << 32U);
	REG(TTBR0_EL1) = ROOT0;
	core.descriptors[3].address = ROOT0;
	core.descriptors[3].value = L1 | TABLE;
	CHECK(translate(&core, 1U, VA).address, 0x89ABC000U);
	core.descriptors[3].value = LEAF | BLOCK;
	CHECK(translate(&core, 1U, VA).fault, 0x04U);
}

/* 64 KiB in both ranges: TG0 = 1, TG1 = 3; 42 bits, from level 2 */
static void test_large_granule(void)
{
	TargetCoreType core = translating_core(0U);

	REG(TCR_EL1) = 22U | (22U << 16U) | (1U << 14U) | (3U << 30U) | (5ULL << 32U);
	core.descriptors[0].address = L1 + (8U * 0x3B2U);
	core.descriptors[0].value = L2 | TABLE;
	core.descriptors[1].address = L2 + (8U * 0x1432U);
	core.descriptors[1].value = 0x89AB0000U | LEAF | PAGE;
	CHECK(translate(&core, 1U, 0x7654321000ULL).address, 0x89AB1000U);
	CHECK(translate(&core, 1U, 0x7654321000ULL).mask, 0xFFFFU);
	CHECK(translate(&core, 1U, 0xFFFFFC7654321000ULL).address, 0x89AB1000U);
	core.descriptors[0].value = 0x80000000U | LEAF | BLOCK;
	CHECK(translate(&core, 1U, 0x7654321000ULL).address, 0x94321000U);
}

/* 16 KiB: the indices of VA are 1, 0x123, 0x456 and 0x789. The first table needs only 16 bytes. */
static void test_granule_16k(void)
{
	static const uint32 roots[] = { ROOT0 + 0x78U, 0x14000U, 0x24000U, 0x34000U };
	static const uint32 sizes[] = { 48U, 47U, 36U, 25U };
	TargetCoreType core = translating_core(0U);
	uint64 address = 0x9238ADE27210ULL;
	A64TranslationType t;
	uint32 i;

	REG(ID_AA64MMFR0_EL1) = 0x00101022U;
	REG(TCR_EL1) = 16U | (16U << 16U) | (2U << 14U) | (1U << 30U) | (2ULL << 32U);
	REG(TTBR1_EL1) = ROOT0 + 0x70U;
	core.descriptors[0].address = ROOT0 + 0x78U;
	core.descriptors[0].value = roots[1] | TABLE;
	core.descriptors[1].address = roots[1] + (8U * 0x123U);
	core.descriptors[1].value = roots[2] | TABLE;
	core.descriptors[2].address = roots[2] + (8U * 0x456U);
	core.descriptors[2].value = roots[3] | 0x1000U | TABLE;	/* the next table starts on a 16 KiB boundary */
	core.descriptors[3].address = roots[3] + (8U * 0x789U);
	core.descriptors[3].value = 0x89ABC000U | LEAF | A64_DESC_AP1 | PAGE;
	for (i = 0U; i < 4U; i++) {
		REG(TCR_EL1) = (REG(TCR_EL1) & ~0x3FULL) | (64U - sizes[i]);
		REG(TTBR0_EL1) = roots[i] | (7ULL << 48U);
		t = translate(&core, 1U, address & A64Ones(sizes[i]));
		CHECK(t.fault, A64_FSC_NONE);
		CHECK(t.level, 3U);
		CHECK(t.mask, 0x3FFFU);
		CHECK(t.address, 0x89ABF210U);
	}
	REG(TCR_EL2) = 39U | (2U << 14U) | (2U << 16U);
	REG(TTBR0_EL2) = roots[3];
	CHECK(translate(&core, 2U, address & A64Ones(25U)).address, 0x89ABF210U);
	CHECK(a64_granule_bits(&core, 0U, TRUE), 12U);	/* reserved TG1 */
	address |= 0xFFFF000000000000ULL;
	CHECK(translate(&core, 0U, address).address, 0x89ABF210U);
	CHECK(a64_pseudo_at(&core, 1U, FALSE, address), STD_E_OK);
	CHECK(REG(PAR_EL1), 0x4400000089ABF900ULL);
	core.descriptors[3].value |= 0x3000U;	/* bits 13:12 are outside the output address */
	CHECK(translate(&core, 1U, address - 0x3000U).address, 0x89ABC210U);
	core.descriptors[2].value |= A64_DESC_APTABLE1 | A64_DESC_PXNTABLE;
	t = translate(&core, 1U, address);
	CHECK(t.allowed_high, 1U);
	CHECK(t.allowed_el0, 5U);
	CHECK(a64_pseudo_at(&core, 1U, TRUE, address), STD_E_OK);
	CHECK(REG(PAR_EL1), 0x81FU);
	core.descriptors[2].value = 0x80000000U | LEAF | BLOCK;
	t = translate(&core, 1U, address);
	CHECK(t.fault, A64_FSC_NONE);
	CHECK(t.level, 2U);
	CHECK(t.mask, 0x1FFFFFFU);
	CHECK(t.address, 0x81E27210U);
	core.descriptors[1].value = LEAF | BLOCK;
	CHECK(translate(&core, 1U, address).fault, 0x05U);
	core.descriptors[0].value = LEAF | BLOCK;
	CHECK(translate(&core, 1U, address).fault, 0x04U);
}

static void test_ranges(void)
{
	TargetCoreType core = translating_core(LEAF | PAGE);
	uint64 tagged = VA | (0x5AULL << 56U);
	uint64 tagged_high = (HIGH_VA & A64Ones(56U)) | (0x5AULL << 56U);

	CHECK(translate(&core, 1U, VA | (1ULL << 40U)).fault, A64_FSC_TRANSLATION);
	CHECK(translate(&core, 1U, tagged).fault, A64_FSC_TRANSLATION);
	CHECK(translate(&core, 1U, tagged_high).fault, A64_FSC_TRANSLATION);
	CHECK(translate(&core, 2U, tagged).fault, A64_FSC_TRANSLATION);
	REG(TCR_EL1) |= A64_TCR_TBI0;
	CHECK(translate(&core, 1U, tagged).address, 0x89ABC000U);
	CHECK(translate(&core, 1U, tagged_high).fault, A64_FSC_TRANSLATION);
	REG(TCR_EL1) |= A64_TCR_TBI1;
	CHECK(translate(&core, 1U, tagged_high).address, 0x89ABC000U);
	REG(TCR_EL2) |= A64_TCR_EL2_TBI;
	CHECK(translate(&core, 2U, tagged).address, 0x89ABC000U);
	REG(TCR_EL1) |= A64_TCR_EPD0;
	CHECK(translate(&core, 1U, VA).fault, A64_FSC_TRANSLATION);
	CHECK(translate(&core, 1U, HIGH_VA).fault, A64_FSC_NONE);
	REG(TCR_EL1) |= A64_TCR_EPD1;
	CHECK(translate(&core, 1U, HIGH_VA).fault, A64_FSC_TRANSLATION);
	REG(TCR_EL1) = 15U;
	CHECK(translate(&core, 1U, 0U).fault, A64_FSC_TRANSLATION);
	REG(TCR_EL1) = 40U;
	CHECK(translate(&core, 1U, 0U).fault, A64_FSC_TRANSLATION);
}

static void test_disabled(void)
{
	TargetCoreType core = translating_core(LEAF | PAGE);
	A64TranslationType t;

	REG(HCR_EL2) = A64_HCR_TGE;
	t = translate(&core, 0U, 0x12345678U);
	CHECK(t.disabled, TRUE);
	CHECK(t.address, 0x12345678U);
	CHECK(t.allowed_el0, 7U);
	CHECK(translate(&core, 2U, VA).disabled, FALSE);
	REG(HCR_EL2) = 0U;
	REG(SCTLR_EL1) = 0U;
	CHECK(translate(&core, 1U, 0x12345678U).address, 0x12345678U);
	CHECK(translate(&core, 1U, 1ULL << 44U).fault, A64_FSC_ADDRESS_SIZE);
	CHECK(translate(&core, 1U, 0x5A00000000001000ULL).fault, A64_FSC_ADDRESS_SIZE);
	REG(TCR_EL1) |= A64_TCR_TBI0;
	CHECK(translate(&core, 1U, 0x5A00000000001000ULL).address, 0x1000U);
}

static void test_branch_address(void)
{
	TargetCoreType core = translating_core(0U);

	CHECK(a64_branch_address(&core, 0x5A00000000001000ULL), 0x5A00000000001000ULL);
	REG(TCR_EL1) |= A64_TCR_TBI0 | A64_TCR_TBI1;
	CHECK(a64_branch_address(&core, 0x5A00000000001000ULL), 0x1000U);
	CHECK(a64_branch_address(&core, 0x5AFFFFFFFFFF1000ULL), 0xFFFFFFFFFFFF1000ULL);
	core.pstate.el = 2U;
	CHECK(a64_branch_address(&core, 0x5AFFFFFFFFFF1000ULL), 0x5AFFFFFFFFFF1000ULL);
	REG(TCR_EL2) |= A64_TCR_EL2_TBI;
	CHECK(a64_branch_address(&core, 0x5AFFFFFFFFFF1000ULL), 0x00FFFFFFFFFF1000ULL);
}

static void test_at(void)
{
	TargetCoreType core = translating_core(LEAF | A64_DESC_AP2 | PAGE);

	CHECK(a64_pseudo_at(&core, 1U, FALSE, VA + 0x123U), STD_E_OK);
	CHECK(REG(PAR_EL1), 0x4400000089ABC900ULL);		/* Non-cacheable: Outer Shareable */
	CHECK(a64_pseudo_at(&core, 1U, TRUE, VA), STD_E_OK);
	CHECK(REG(PAR_EL1), 0x81FU);
	core.descriptors[2].value = 0x89ABC000U | A64_DESC_AF | (3U << 8U) | PAGE;	/* Attr0 */
	CHECK(a64_pseudo_at(&core, 1U, TRUE, VA), STD_E_OK);
	CHECK(REG(PAR_EL1), 0xFF00000089ABC980ULL);
	REG(MAIR_EL1) = 0x04U;
	CHECK(a64_pseudo_at(&core, 1U, TRUE, VA), STD_E_OK);
	CHECK(REG(PAR_EL1), 0x0400000089ABC900ULL);
	core.descriptors[2].address = ~0ULL;
	CHECK(a64_pseudo_at(&core, 1U, FALSE, VA), A64_E_EXCEPTION);
	CHECK(REG(ESR_EL1), 0x96000157U);
	CHECK(REG(FAR_EL1), VA);
}

int main(void)
{
	test_page();
	test_permissions();
	test_access_fault();
	test_walk_faults();
	test_large_granule();
	test_granule_16k();
	test_ranges();
	test_disabled();
	test_branch_address();
	test_at();
	printf("a64 mmu: %d failures\n", failures);
	return (failures == 0) ? 0 : 1;
}
