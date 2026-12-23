/*
 * The Generic Timer's registers (a64_pseudo_timer.h) through the test profile
 */
#include "arm_common/a64_pseudo_timer.h"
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

static const struct {
	uint32 tval;
	uint32 ctl;
	uint32 cval;
	uint64 offset;		/* of its counter */
} timers[A64Timer_NUM] = {
	{ A64_SYSREG_CNTP_TVAL_EL0, A64_SYSREG_CNTP_CTL_EL0, A64_SYSREG_CNTP_CVAL_EL0, 0U },
	{ A64_SYSREG_CNTV_TVAL_EL0, A64_SYSREG_CNTV_CTL_EL0, A64_SYSREG_CNTV_CVAL_EL0, 300U },
	{ A64_SYSREG_CNTHP_TVAL_EL2, A64_SYSREG_CNTHP_CTL_EL2, A64_SYSREG_CNTHP_CVAL_EL2, 0U },
};

static void write_register(TargetCoreType *core, uint32 id, uint64 value)
{
	A64TimerType timer = A64Timer_NUM;
	A64TimerRegisterType reg = a64_timer_register(id, &timer);

	a64_timer_write(core, timer, reg, value);
}

static uint64 read_register(const TargetCoreType *core, uint32 id)
{
	A64TimerType timer = A64Timer_NUM;
	A64TimerRegisterType reg = a64_timer_register(id, &timer);

	return a64_timer_read(core, timer, reg);
}

static void test_timer(A64TimerType timer)
{
	uint32 tval = timers[timer].tval;
	uint32 ctl = timers[timer].ctl;
	uint32 cval = timers[timer].cval;
	uint64 offset = timers[timer].offset;
	TargetCoreType core;

	memset(&core, 0, sizeof(core));
	REG(CNTVOFF_EL2) = 300U;
	core.counter = 1000U;
	CHECK(a64_timer_ctl_id(timer), ctl);
	CHECK(a64_timer_cval_id(timer), cval);

	write_register(&core, tval, 0xFFFFFFFF00000064U);	/* 100; the upper half does not count */
	CHECK(read_register(&core, cval), 1100U - offset);
	CHECK(read_register(&core, tval), 100U);
	CHECK(a64_timer_counts_to_change(&core, timer), 0U);
	write_register(&core, ctl, 0xFFFFFFFFFFFFFFFDU);	/* enabled */
	CHECK(read_register(&core, ctl), 1U);
	CHECK(a64_timer_counts_to_change(&core, timer), 100U);
	core.counter = 1099U;
	CHECK(a64_timer_interrupt(&core, timer), FALSE);
	core.counter = 1100U;
	CHECK(a64_timer_interrupt(&core, timer), TRUE);
	CHECK(read_register(&core, ctl), 5U);
	CHECK(a64_timer_counts_to_change(&core, timer), 0U - (1100U - offset));
	core.counter = 1101U;
	CHECK(read_register(&core, tval), 0xFFFFFFFFU);
	write_register(&core, ctl, 3U);				/* masked: only the status */
	CHECK(read_register(&core, ctl), 7U);
	CHECK(a64_timer_interrupt(&core, timer), FALSE);
	CHECK(a64_timer_counts_to_change(&core, timer), 0U);
	write_register(&core, ctl, 0U);
	CHECK(read_register(&core, ctl), 0U);
	CHECK(a64_timer_interrupt(&core, timer), FALSE);

	write_register(&core, ctl, 1U);
	write_register(&core, tval, 0xFFFFFFFFU);		/* -1: in the past */
	CHECK(read_register(&core, cval), 1100U - offset);
	CHECK(a64_timer_interrupt(&core, timer), TRUE);
	write_register(&core, cval, ~0ULL);
	CHECK(read_register(&core, cval), ~0ULL);
	CHECK(a64_timer_interrupt(&core, timer), FALSE);
}

int main(void)
{
	TargetCoreType core;
	A64TimerType timer = A64Timer_NUM;
	uint32 i;

	for (i = 0U; i < A64Timer_NUM; i++) {
		test_timer((A64TimerType)i);
	}
	memset(&core, 0, sizeof(core));
	core.counter = 5U;
	REG(CNTVOFF_EL2) = 7U;
	CHECK(a64_virtual_counter(&core), ~1ULL);
	CHECK(a64_timer_register(A64_SYSREG_CNTVOFF_EL2, &timer), A64TimerRegister_NONE);
	printf("a64 timer: %d failures\n", failures);
	return (failures == 0) ? 0 : 1;
}
