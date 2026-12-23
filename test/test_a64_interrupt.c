/*
 * The A64 interrupts (a64_pseudo_interrupt.h) through the test profile: every
 * level, mask, routing and kind against the Arm ARM's rules written as a table.
 */
#include "arm_common/a64_pseudo_interrupt.h"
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

static TargetCoreType core_at(uint32 el, uint32 daif)
{
	TargetCoreType core;

	memset(&core, 0, sizeof(core));
	core.pc = PC;
	core.pstate.el = (uint8)el;
	core.pstate.sp = (el == 0U) ? 0U : 1U;
	core.pstate.daif = (uint8)daif;
	REG(VBAR_EL1) = VBAR1;
	REG(VBAR_EL2) = VBAR2;
	return core;
}

static uint32 offset_of(uint32 el, uint32 target_el, uint32 kind)
{
	uint32 base = (el == target_el) ? 0x200U : 0x400U;

	return base + ((kind == A64_INTERRUPT_IRQ) ? 0x80U : (kind == A64_INTERRUPT_FIQ) ? 0x100U : 0x180U);
}

/*
 * The Arm ARM's table of the routing and masking of physical interrupts
 * without EL3, HCR_EL2.E2H 0: the level that takes it, 0 when it stays pending
 */
static uint32 physical_target(uint32 el, std_bool routed, std_bool tge, std_bool masked)
{
	if (routed || tge) {
		return ((el == 2U) && masked) ? 0U : 2U;
	}
	return ((el == 2U) || masked) ? 0U : 1U;
}

static void test_physical(void)
{
	static const struct {
		uint32 kind;
		uint64 route;
	} kinds[] = { { A64_INTERRUPT_FIQ, A64_HCR_FMO }, { A64_INTERRUPT_IRQ, A64_HCR_IMO }, { A64_INTERRUPT_SERROR, A64_HCR_AMO } };
	uint32 el;
	uint32 k;
	uint32 i;

	for (el = 0U; el <= 2U; el++) {
		for (k = 0U; k < 3U; k++) {
			for (i = 0U; i < 8U; i++) {
				std_bool masked = (i & 1U) != 0U;
				std_bool routed = (i & 2U) != 0U;
				std_bool tge = (i & 4U) != 0U;
				uint32 target = physical_target(el, routed, tge, masked);
				/* the others' masks and routes must not matter */
				TargetCoreType core = core_at(el, masked ? kinds[k].kind : (15U & ~kinds[k].kind));

				if (tge && (el == 1U)) {
					continue;	/* there is no EL1 with TGE */
				}
				REG(HCR_EL2) = (routed ? kinds[k].route : (0x38U & ~kinds[k].route)) | (tge ? A64_HCR_TGE : 0U);
				core.interrupt_lines = kinds[k].kind;
				CHECK(a64_interrupt_pending(&core), TRUE);
				CHECK(a64_take_interrupt(&core), target != 0U);
				CHECK(core.pstate.el, (target != 0U) ? target : el);
				if (target != 0U) {
					CHECK(core.next_pc, ((target == 2U) ? VBAR2 : VBAR1) + offset_of(el, target, kinds[k].kind));
					CHECK((target == 2U) ? REG(ELR_EL2) : REG(ELR_EL1), PC);
					CHECK(core.pstate.daif, 15U);
				}
			}
		}
	}
}

static void test_order(void)
{
	TargetCoreType core = core_at(1U, 0U);

	core.interrupt_lines = 7U;
	CHECK(a64_take_interrupt(&core), TRUE);
	CHECK(core.next_pc, VBAR1 + 0x300U);
	core = core_at(1U, A64_INTERRUPT_FIQ);
	core.interrupt_lines = 7U;
	CHECK(a64_take_interrupt(&core), TRUE);
	CHECK(core.next_pc, VBAR1 + 0x280U);
	core = core_at(1U, 0U);			/* the FIQ to EL2, before the IRQ to EL1 */
	core.interrupt_lines = 3U;
	REG(HCR_EL2) = A64_HCR_FMO;
	CHECK(a64_take_interrupt(&core), TRUE);
	CHECK(core.next_pc, VBAR2 + 0x500U);
	core = core_at(1U, 0U);			/* physical before virtual */
	core.interrupt_lines = A64_INTERRUPT_IRQ;
	REG(HCR_EL2) = A64_HCR_IMO | A64_HCR_VI;
	CHECK(a64_take_interrupt(&core), TRUE);
	CHECK(core.next_pc, VBAR2 + 0x480U);
	core = core_at(1U, 0U);
	CHECK(a64_interrupt_pending(&core), FALSE);
	CHECK(a64_take_interrupt(&core), FALSE);
}

static void test_virtual(void)
{
	TargetCoreType core = core_at(0U, 0U);

	REG(HCR_EL2) = A64_HCR_IMO | A64_HCR_VI;
	CHECK(a64_interrupt_pending(&core), TRUE);
	CHECK(a64_take_interrupt(&core), TRUE);
	CHECK(core.next_pc, VBAR1 + 0x480U);
	CHECK(REG(HCR_EL2), A64_HCR_IMO | A64_HCR_VI);	/* a level: the hypervisor's to clear */
	core = core_at(1U, 0U);
	REG(HCR_EL2) = A64_HCR_FMO | A64_HCR_VF | A64_HCR_VI;	/* VI without IMO: nothing */
	CHECK(a64_virtual_interrupts(&core), A64_INTERRUPT_FIQ);
	CHECK(a64_take_interrupt(&core), TRUE);
	CHECK(core.next_pc, VBAR1 + 0x300U);
	CHECK(a64_interrupt_pending(&core), TRUE);	/* masked now, but it ends a WFI */
	CHECK(a64_take_interrupt(&core), FALSE);
	core = core_at(1U, 0U);
	REG(HCR_EL2) = A64_HCR_AMO | A64_HCR_VSE;
	CHECK(a64_take_interrupt(&core), TRUE);
	CHECK(core.next_pc, VBAR1 + 0x380U);
	CHECK(REG(ESR_EL1), 0xBE000000U);
	CHECK(REG(HCR_EL2), A64_HCR_AMO);
	core = core_at(2U, 0U);			/* never at EL2, nor with TGE */
	REG(HCR_EL2) = A64_HCR_IMO | A64_HCR_VI;
	CHECK(a64_interrupt_pending(&core), FALSE);
	core = core_at(0U, 0U);
	REG(HCR_EL2) = A64_HCR_IMO | A64_HCR_VI | A64_HCR_TGE;
	CHECK(a64_interrupt_pending(&core), FALSE);
}

static void test_isr(void)
{
	TargetCoreType core = core_at(1U, 15U);

	core.interrupt_lines = A64_INTERRUPT_IRQ | A64_INTERRUPT_FIQ;
	CHECK(a64_isr_el1(&core), 0xC0U);
	REG(HCR_EL2) = A64_HCR_IMO | A64_HCR_AMO | A64_HCR_VSE;
	CHECK(a64_isr_el1(&core), 0x140U);	/* the FIQ, and the virtual SError */
	core.pstate.el = 2U;
	CHECK(a64_isr_el1(&core), 0xC0U);
}

int main(void)
{
	test_physical();
	test_order();
	test_virtual();
	test_isr();
	printf("a64 interrupts: %d failures\n", failures);
	return (failures == 0) ? 0 : 1;
}
