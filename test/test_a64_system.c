/*
 * The A64 exceptions and system instructions (a64_pseudo_exception.h,
 * a64_pseudo_system.h) through the test profile. The expected values are
 * worked out by hand from the Arm ARM's pseudo-code; the targets compare them
 * with QEMU.
 */
#include "arm_common/a64_pseudo_system.h"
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

#define PC 0x4000U
#define VBAR1 0x10000U
#define VBAR2 0x20000U
#define REG(name) core.sysreg[A64_SYSREG_ ## name]

/* A core at the level, with its own stack pointer, SPSR 0x90000040 | mode: N, V and F set */
static TargetCoreType core_at(uint32 el)
{
	TargetCoreType core;

	memset(&core, 0, sizeof(core));
	core.pc = PC;
	core.pstate.el = (uint8)el;
	core.pstate.sp = (el == 0U) ? 0U : 1U;
	core.pstate.daif = 1U;
	core.flags.n = 1U;
	core.flags.v = 1U;
	REG(VBAR_EL1) = VBAR1;
	REG(VBAR_EL2) = VBAR2;
	return core;
}

/* An exception was taken to EL1 or EL2 with this syndrome, return address and vector offset. */
static void check_taken(int line, const TargetCoreType *taken, uint32 el, uint64 esr, uint64 elr, uint32 offset)
{
	TargetCoreType core = *taken;

	check(line, "PSTATE.EL", core.pstate.el, el);
	check(line, "PSTATE.SP", core.pstate.sp, 1U);
	check(line, "PSTATE.DAIF", core.pstate.daif, 0xFU);
	check(line, "PSTATE.IL", core.pstate.il, 0U);
	check(line, "PSTATE.SS", core.pstate.ss, 0U);
	check(line, "ESR", (el == 2U) ? REG(ESR_EL2) : REG(ESR_EL1), esr);
	check(line, "ELR", (el == 2U) ? REG(ELR_EL2) : REG(ELR_EL1), elr);
	check(line, "the vector", core.next_pc, ((el == 2U) ? VBAR2 : VBAR1) + offset);
}

#define CHECK_TAKEN(el, esr, elr, offset) check_taken(__LINE__, &core, el, esr, elr, offset)

static void test_exception_entry(void)
{
	TargetCoreType core = core_at(0U);

	CHECK(a64_undefined(&core), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x02000000U, PC, 0x400U);
	CHECK(REG(SPSR_EL1), 0x90000040U);

	core = core_at(0U);
	REG(HCR_EL2) = A64_HCR_TGE;
	CHECK(a64_undefined(&core), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0x02000000U, PC, 0x400U);
	CHECK(REG(SPSR_EL2), 0x90000040U);

	core = core_at(1U);
	core.pstate.ss = 1U;
	core.pstate.il = 1U;
	REG(VBAR_EL1) = VBAR1 + 0x7FFU;		/* the low bits do not count */
	CHECK(a64_illegal_state(&core), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x3A000000U, PC, 0x200U);
	CHECK(REG(SPSR_EL1), 0x90300045U);

	core = core_at(2U);
	core.pstate.sp = 0U;
	CHECK(a64_sp_alignment_fault(&core), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0x9A000000U, PC, 0x000U);
	CHECK(REG(SPSR_EL2), 0x90000048U);

	core = core_at(1U);
	core.pc = PC + 2U;
	CHECK(a64_pc_alignment_fault(&core), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x8A000000U, PC + 2U, 0x200U);
	CHECK(REG(FAR_EL1), PC + 2U);

	core = core_at(1U);			/* an interrupt: no syndrome */
	a64_take_exception(&core, 2U, PC, A64_VECTOR_IRQ);
	CHECK_TAKEN(2U, 0U, PC, 0x480U);
}

static void test_aborts(void)
{
	TargetCoreType core = core_at(0U);

	CHECK(a64_data_abort(&core, 0x1234U, A64_FSC_ALIGNMENT, TRUE), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x92000061U, PC, 0x400U);
	CHECK(REG(FAR_EL1), 0x1234U);
	core = core_at(2U);
	CHECK(a64_data_abort(&core, 0x1234U, A64_FSC_EXTERNAL, FALSE), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0x96000010U, PC, 0x200U);
	CHECK(REG(FAR_EL2), 0x1234U);
	core = core_at(0U);
	CHECK(a64_instruction_abort(&core, A64_FSC_EXTERNAL), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x82000010U, PC, 0x400U);
	CHECK(REG(FAR_EL1), PC);
	core = core_at(1U);
	CHECK(a64_instruction_abort(&core, A64_FSC_EXTERNAL), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x86000010U, PC, 0x200U);
}

static void test_exception_instructions(void)
{
	a64_exception_input_type in = { .imm16 = 0xABCDU };
	TargetCoreType core = core_at(0U);

	CHECK(a64_pseudo_svc(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x5600ABCDU, PC + 4U, 0x400U);
	core = core_at(2U);
	CHECK(a64_pseudo_svc(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0x5600ABCDU, PC + 4U, 0x200U);

	core = core_at(1U);
	CHECK(a64_pseudo_hvc(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0x5A00ABCDU, PC + 4U, 0x400U);
	core = core_at(0U);
	CHECK(a64_pseudo_hvc(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x02000000U, PC, 0x400U);
	core = core_at(1U);
	REG(HCR_EL2) = A64_HCR_HCD;
	CHECK(a64_pseudo_hvc(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x02000000U, PC, 0x200U);

	core = core_at(1U);
	CHECK(a64_pseudo_smc(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x02000000U, PC, 0x200U);
	REG(HCR_EL2) = A64_HCR_TSC;
	CHECK(a64_pseudo_smc(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0x5E00ABCDU, PC, 0x400U);
	core = core_at(0U);
	REG(HCR_EL2) = A64_HCR_TSC;
	CHECK(a64_pseudo_smc(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x02000000U, PC, 0x400U);

	core = core_at(1U);
	CHECK(a64_pseudo_brk(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0xF200ABCDU, PC, 0x200U);
	core = core_at(1U);
	REG(MDCR_EL2) = A64_MDCR_TDE;
	CHECK(a64_pseudo_brk(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0xF200ABCDU, PC, 0x400U);
	core = core_at(1U);
	REG(HCR_EL2) = A64_HCR_TGE;
	CHECK(a64_pseudo_brk(&core, &in), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0xF200ABCDU, PC, 0x400U);
}

static void test_exception_return(void)
{
	/* modes an ERET from EL2 cannot return to: AArch32, reserved, EL3, EL0 with SP_EL1's selection */
	static const uint32 illegal[] = { 0x10U, 0x1FU, 0x02U, 0x06U, 0x0CU, 0x0DU, 0x01U };
	TargetCoreType core = core_at(2U);
	uint32 i;

	REG(ELR_EL2) = 0x8888U;
	REG(SPSR_EL2) = 0x60000284U;		/* Z, C, D, I, EL1 with SP_EL0 */
	core.monitor = TRUE;
	core.pstate.ss = 1U;
	CHECK(a64_pseudo_eret(&core), STD_E_OK);
	CHECK(core.next_pc, 0x8888U);
	CHECK(core.pstate.el, 1U);
	CHECK(core.pstate.sp, 0U);
	CHECK(core.pstate.daif, 0xAU);
	CHECK(core.pstate.il, 0U);
	CHECK(core.pstate.ss, 0U);
	CHECK(a64_spsr_from_pstate(&core), 0x60000284U);
	CHECK(core.monitor, FALSE);
	CHECK(core.event, TRUE);

	REG(ELR_EL1) = 0x9998U;
	REG(SPSR_EL1) = 0x90100000U;		/* IL comes back with it */
	CHECK(a64_pseudo_eret(&core), STD_E_OK);
	CHECK(core.next_pc, 0x9998U);
	CHECK(a64_spsr_from_pstate(&core), 0x90100000U);
	core.pc = PC;
	CHECK(a64_pseudo_eret(&core), A64_E_EXCEPTION);	/* undefined at EL0 */
	CHECK_TAKEN(1U, 0x02000000U, PC, 0x400U);

	for (i = 0U; i < (sizeof(illegal) / sizeof(illegal[0])); i++) {
		core = core_at(2U);
		REG(ELR_EL2) = 0x8888U;
		REG(SPSR_EL2) = 0x60000080U | illegal[i];
		CHECK(a64_pseudo_eret(&core), STD_E_OK);
		CHECK(core.next_pc, 0x8888U);
		CHECK(a64_spsr_from_pstate(&core), 0x60100089U);	/* EL2 stays, IL is set */
	}
	core = core_at(1U);
	REG(SPSR_EL1) = 0x9U;
	CHECK(a64_pseudo_eret(&core), STD_E_OK);
	CHECK(core.pstate.il, 1U);
	core = core_at(2U);
	REG(SPSR_EL2) = 0x5U;
	REG(HCR_EL2) = A64_HCR_TGE;
	CHECK(a64_pseudo_eret(&core), STD_E_OK);
	CHECK(core.pstate.il, 1U);
}

/* Access rules for the tests: one of each kind */
static uint32 next_access;

static uint32 test_rule(const TargetCoreType *core, uint32 el)
{
	(void)core;
	(void)el;
	return next_access;
}

static const A64SystemEntryType test_entries[] = {
	{ A64_SYSTEM_ENCODING(3U, 0U, 0U, 0U, 0U), A64_SYSREG_MIDR_EL1, "MIDR_EL1", test_rule, NULL, 0U, 0U },
	{ A64_SYSTEM_ENCODING(3U, 0U, 1U, 0U, 0U), A64_SYSREG_SCTLR_EL1, "SCTLR_EL1", test_rule, test_rule, 0U, 0U },
	{ A64_SYSTEM_ENCODING(3U, 3U, 4U, 2U, 0U), A64_SYSREG_NZCV, "NZCV", test_rule, test_rule, 0U, 0U },
	{ A64_SYSTEM_ENCODING(3U, 3U, 4U, 2U, 1U), A64_SYSREG_DAIF, "DAIF", test_rule, test_rule, 0U, 0U },
	{ A64_SYSTEM_ENCODING(3U, 0U, 4U, 2U, 2U), A64_SYSREG_CurrentEL, "CurrentEL", test_rule, NULL, 0U, 0U },
	{ A64_SYSTEM_ENCODING(3U, 0U, 4U, 2U, 0U), A64_SYSREG_SPSel, "SPSel", test_rule, test_rule, 0U, 0U },
	{ A64_SYSTEM_ENCODING(0U, 0U, 4U, 0U, 5U), A64_SYSOP_PSTATE_SPSel, "SPSel", NULL, test_rule, 0U, 0U },
	{ A64_SYSTEM_ENCODING(0U, 3U, 4U, 0U, 6U), A64_SYSOP_PSTATE_DAIFSet, "DAIFSet", NULL, test_rule, 0U, 0U },
	{ A64_SYSTEM_ENCODING(0U, 3U, 4U, 0U, 7U), A64_SYSOP_PSTATE_DAIFClr, "DAIFClr", NULL, test_rule, 0U, 0U },
};

const A64SystemEntryType *a64_find_system(uint32 encoding)
{
	uint32 i;

	for (i = 0U; i < (sizeof(test_entries) / sizeof(test_entries[0])); i++) {
		if (test_entries[i].encoding == encoding) {
			return &test_entries[i];
		}
	}
	return NULL;
}

static void test_system_registers(void)
{
	a64_system_input_type sctlr = { .op0 = 3U, .op1 = 0U, .crn = 1U, .crm = 0U, .op2 = 0U, .t = 5U };
	a64_system_input_type midr = { .op0 = 3U, .t = 5U };
	a64_system_input_type unallocated = { .op0 = 3U, .op1 = 7U, .crn = 15U, .crm = 15U, .op2 = 7U, .t = 5U };
	a64_system_input_type nzcv = { .op0 = 3U, .op1 = 3U, .crn = 4U, .crm = 2U, .op2 = 0U, .t = 5U };
	a64_system_input_type daif = { .op0 = 3U, .op1 = 3U, .crn = 4U, .crm = 2U, .op2 = 1U, .t = 5U };
	a64_system_input_type current_el = { .op0 = 3U, .op1 = 0U, .crn = 4U, .crm = 2U, .op2 = 2U, .t = 5U };
	a64_system_input_type spsel = { .op0 = 3U, .op1 = 0U, .crn = 4U, .crm = 2U, .op2 = 0U, .t = 5U };
	a64_system_input_type imm = { .op1 = 3U, .crm = 6U, .op2 = 6U };
	TargetCoreType core = core_at(1U);

	next_access = A64_ACCESS_SELF;
	core.x[5] = 0x1122334455667788U;
	CHECK(a64_pseudo_msr(&core, &sctlr), STD_E_OK);
	CHECK(REG(SCTLR_EL1), 0x1122334455667788U);
	core.x[5] = 0U;
	CHECK(a64_pseudo_mrs(&core, &sctlr), STD_E_OK);
	CHECK(core.x[5], 0x1122334455667788U);
	core.system_fails = TRUE;
	core.x[5] = 1U;
	CHECK(a64_pseudo_mrs(&core, &sctlr), STD_E_EXEC);
	CHECK(core.x[5], 1U);
	CHECK(a64_pseudo_msr(&core, &sctlr), STD_E_EXEC);
	core.system_fails = FALSE;

	REG(VPIDR_EL2) = 0x410FD083U;
	next_access = A64_ACCESS_REGISTER(A64_SYSREG_VPIDR_EL2);
	CHECK(a64_pseudo_mrs(&core, &midr), STD_E_OK);
	CHECK(core.x[5], 0x410FD083U);
	next_access = A64_ACCESS_SELF;
	CHECK(a64_pseudo_msr(&core, &midr), A64_E_EXCEPTION);	/* read only */
	CHECK_TAKEN(1U, 0x02000000U, PC, 0x200U);
	core = core_at(1U);
	CHECK(a64_pseudo_mrs(&core, &unallocated), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x02000000U, PC, 0x200U);
	core = core_at(1U);
	next_access = A64_ACCESS_UNDEFINED;
	CHECK(a64_pseudo_mrs(&core, &sctlr), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x02000000U, PC, 0x200U);

	/* op0 = 3, op2 = 1, op1 = 3, CRn = 4, Rt = 5, CRm = 2 */
	next_access = A64_ACCESS_TRAP(1U, A64_EC_SYSTEM);
	core = core_at(0U);
	CHECK(a64_pseudo_mrs(&core, &daif), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x6232D0A5U, PC, 0x400U);
	core = core_at(0U);
	CHECK(a64_pseudo_msr(&core, &daif), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x6232D0A4U, PC, 0x400U);
	next_access = A64_ACCESS_TRAP(2U, A64_EC_FP_ACCESS);
	core = core_at(0U);
	CHECK(a64_pseudo_mrs(&core, &daif), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0x1FE00000U, PC, 0x400U);
	next_access = A64_ACCESS_TRAP(2U, A64_EC_UNKNOWN);
	core = core_at(0U);
	CHECK(a64_pseudo_msr_imm(&core, &imm), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0x02000000U, PC, 0x400U);

	/* the fields of PSTATE */
	next_access = A64_ACCESS_SELF;
	core = core_at(1U);
	CHECK(a64_pseudo_mrs(&core, &nzcv), STD_E_OK);
	CHECK(core.x[5], 0x90000000U);
	core.x[5] = 0x6FFFFFFFU;
	CHECK(a64_pseudo_msr(&core, &nzcv), STD_E_OK);
	CHECK(a64_spsr_from_pstate(&core), 0x60000045U);
	CHECK(a64_pseudo_mrs(&core, &daif), STD_E_OK);
	CHECK(core.x[5], 0x40U);
	core.x[5] = 0xFFFFFFFFFFFFFEBFU;
	CHECK(a64_pseudo_msr(&core, &daif), STD_E_OK);
	CHECK(core.pstate.daif, 0xAU);
	CHECK(a64_pseudo_mrs(&core, &current_el), STD_E_OK);
	CHECK(core.x[5], 4U);
	CHECK(a64_pseudo_mrs(&core, &spsel), STD_E_OK);
	CHECK(core.x[5], 1U);
	core.x[5] = 2U;
	CHECK(a64_pseudo_msr(&core, &spsel), STD_E_OK);
	CHECK(core.pstate.sp, 0U);
	core.pstate.daif = 8U;
	CHECK(a64_pseudo_msr_imm(&core, &imm), STD_E_OK);	/* DAIFSet, #6 */
	CHECK(core.pstate.daif, 0xEU);
	imm.op2 = 7U;
	imm.crm = 0xCU;
	CHECK(a64_pseudo_msr_imm(&core, &imm), STD_E_OK);	/* DAIFClr, #12 */
	CHECK(core.pstate.daif, 2U);
	imm.op1 = 0U;
	imm.op2 = 5U;
	imm.crm = 1U;
	CHECK(a64_pseudo_msr_imm(&core, &imm), STD_E_OK);	/* SPSel, #1 */
	CHECK(core.pstate.sp, 1U);
}

static void test_waits(void)
{
	TargetCoreType core = core_at(0U);

	CHECK(a64_pseudo_wfi(&core), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x07E00000U, PC, 0x400U);
	core = core_at(0U);
	CHECK(a64_pseudo_wfe(&core), A64_E_EXCEPTION);
	CHECK_TAKEN(1U, 0x07E00001U, PC, 0x400U);
	core = core_at(0U);
	core.interrupt_lines = A64_INTERRUPT_IRQ;
	CHECK(a64_pseudo_wfi(&core), STD_E_OK);
	CHECK(core.waiting, FALSE);
	CHECK(a64_pseudo_sev(&core), STD_E_OK);
	CHECK(core.events_sent, 1U);
	CHECK(a64_pseudo_wfe(&core), STD_E_OK);
	CHECK(core.event, FALSE);
	CHECK(a64_pseudo_sevl(&core), STD_E_OK);
	CHECK(core.events_sent, 1U);		/* this core only */
	CHECK(core.event, TRUE);
	CHECK(a64_pseudo_wfe(&core), STD_E_OK);
	CHECK(core.event_waits, 0U);		/* there was an event */
	core.interrupt_lines = 0U;
	REG(SCTLR_EL1) = A64_SCTLR_NTWI | A64_SCTLR_NTWE;
	CHECK(a64_pseudo_wfi(&core), STD_E_OK);
	CHECK(core.waiting, TRUE);
	CHECK(a64_pseudo_wfe(&core), STD_E_OK);
	CHECK(core.event_waits, 1U);
	REG(HCR_EL2) = A64_HCR_TWI;
	CHECK(a64_pseudo_wfe(&core), STD_E_OK);
	CHECK(a64_pseudo_wfi(&core), A64_E_EXCEPTION);
	CHECK_TAKEN(2U, 0x07E00000U, PC, 0x400U);
	CHECK(a64_pseudo_wfi(&core), STD_E_OK);		/* never at EL2 */
	core = core_at(1U);
	REG(HCR_EL2) = A64_HCR_TWE;
	CHECK(a64_pseudo_wfe(&core), A64_E_EXCEPTION);
	CHECK(core.event_waits, 0U);
	CHECK_TAKEN(2U, 0x07E00001U, PC, 0x400U);
}

static void test_rule_helpers(void)
{
	TargetCoreType core = core_at(0U);

	CHECK(a64_trap_to_el1_or_el2(&core, 0U, 0x18U), A64_ACCESS_TRAP(1U, 0x18U));
	REG(HCR_EL2) = A64_HCR_TGE;
	CHECK(a64_trap_to_el1_or_el2(&core, 0U, 0x18U), A64_ACCESS_TRAP(2U, 0x18U));
	CHECK(a64_trap_to_el1_or_el2(&core, 1U, 0x18U), A64_ACCESS_TRAP(1U, 0x18U));
	REG(MDCR_EL2) = 4U;
	CHECK(a64_event_counters_accessible(&core, 1U, 6U), 4U);
	CHECK(a64_event_counters_accessible(&core, 2U, 6U), 6U);
	REG(MDCR_EL2) = 6U;
	CHECK(a64_event_counters_accessible(&core, 1U, 6U), 6U);
}

int main(void)
{
	test_exception_entry();
	test_aborts();
	test_exception_instructions();
	test_exception_return();
	test_system_registers();
	test_waits();
	test_rule_helpers();
	if (failures != 0) {
		printf("%d failures\n", failures);
		return 1;
	}
	printf("a64 system: OK\n");
	return 0;
}
