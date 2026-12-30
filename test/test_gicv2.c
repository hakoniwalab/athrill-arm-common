/*
 * The GIC (arm_gicv2.h) with one and with four CPUs. The expected values are
 * worked out by hand from the architecture's rules; the targets compare the
 * GIC with QEMU's, which has one CPU there.
 */
#include "arm_common/arm_gicv2.h"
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

static GicV2Type gic;

static void dist(uint32 offset, uint32 value)
{
	gicv2_dist_write(&gic, 0U, offset, 4U, value);
}

static uint32 dist_read(uint32 offset)
{
	return gicv2_dist_read(&gic, 0U, offset, 4U);
}

/* Enabled as Linux does it: the distributor, the CPU interfaces, every interrupt at priority 0xA0 */
static void start(uint32 cpu_num)
{
	uint32 cpu;
	uint32 i;

	memset(&gic, 0xFF, sizeof(gic));
	gicv2_reset(&gic, cpu_num);
	dist(GICD_CTLR, 1U);
	for (cpu = 0U; cpu < cpu_num; cpu++) {
		gicv2_cpu_write(&gic, cpu, GICC_CTLR, 1U);
		gicv2_cpu_write(&gic, cpu, GICC_PMR, 0xF0U);
		for (i = 0U; i < 32U; i++) {
			gicv2_dist_write(&gic, cpu, GICD_IPRIORITYR + i, 1U, 0xA0U);
		}
		gicv2_dist_write(&gic, cpu, GICD_ISENABLER, 4U, 0xFFFFFFFFU);
	}
	for (i = 32U; i < 256U; i += 4U) {
		dist(GICD_IPRIORITYR + i, 0xA0A0A0A0U);
		dist(GICD_ITARGETSR + i, 0x01010101U);
	}
	for (i = 4U; i < 32U; i += 4U) {
		dist(GICD_ISENABLER + i, 0xFFFFFFFFU);
	}
}

static uint32 iar(uint32 cpu)
{
	return gicv2_cpu_read(&gic, cpu, GICC_IAR);
}

static void eoi(uint32 cpu, uint32 id)
{
	gicv2_cpu_write(&gic, cpu, GICC_EOIR, id);
}

static uint32 rpr(void)
{
	return gicv2_cpu_read(&gic, 0U, GICC_RPR);
}

static void test_reset(void)
{
	memset(&gic, 0xFF, sizeof(gic));
	gicv2_reset(&gic, 1U);
	CHECK(dist_read(GICD_CTLR), 0U);
	CHECK(dist_read(GICD_TYPER), 0xFC07U);
	CHECK(dist_read(GICD_IIDR), 0x0200143BU);
	CHECK(dist_read(0x0CU), 0U);
	CHECK(dist_read(0x80U), 0U);			/* GICD_IGROUPR: not for Non-secure software */
	CHECK(dist_read(GICD_ISENABLER), 0xFFFFU);
	CHECK(dist_read(GICD_ISENABLER + 4U), 0U);
	CHECK(dist_read(GICD_IPRIORITYR + 32U), 0U);
	CHECK(dist_read(GICD_ICFGR), 0xAAAAAAAAU);
	CHECK(dist_read(GICD_ICFGR + 4U), 0U);
	CHECK(dist_read(GICD_ITARGETSR + 32U), 0U);
	CHECK(dist_read(0xFE8U), 0x2BU);
	CHECK(gicv2_dist_read(&gic, 0U, 0xFE9U, 1U), 0U);
	CHECK(dist_read(0xFFCU), 0xB1U);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_CTLR), 0U);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_PMR), 0xF0U);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_BPR), 3U);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_APR0), 0U);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_IIDR), 0x0202143BU);
	CHECK(gicv2_cpu_read(&gic, 0U, 0x20U), 0U);
	CHECK(rpr(), 0xFFU);
	CHECK(iar(0U), 1023U);
}

static void test_last_spi(uint32 id)
{
	uint32 enable = GICD_ISENABLER + (id / 32U) * 4U;

	dist(GICD_CTLR, 1U);
	gicv2_cpu_write(&gic, 0U, GICC_CTLR, 1U);
	dist(GICD_ITARGETSR + id - 3U, 0x01000000U);
	dist(enable, 0x80000000U);
	CHECK(dist_read(enable), 0x80000000U);
	gicv2_set_line(&gic, 0U, id, TRUE);
	CHECK(gicv2_irq(&gic, 0U), TRUE);
	CHECK(iar(0U), id);
	gicv2_set_line(&gic, 0U, id, FALSE);
	eoi(0U, id);
	CHECK(iar(0U), GICV2_SPURIOUS);
}

static void test_refused_interrupt_counts(void)
{
	static const uint32 numbers[] = { 0U, 31U, 33U, 500U, 513U, 544U, 1024U, 0xFFFFFFE0U };
	GicV2Type before;
	uint32 i;

	memset(&gic, 0x5A, sizeof(gic));
	before = gic;
	for (i = 0U; i < (sizeof(numbers) / sizeof(numbers[0])); i++) {
		CHECK(gicv2_reset_with(&gic, 2U, numbers[i]), FALSE);
		CHECK((uint32)memcmp(&gic, &before, sizeof(gic)), 0U);
	}
	CHECK(gicv2_reset_with(&gic, 2U, GICV2_PRIVATE_NUM), TRUE);
	CHECK(gicv2_reset_with(&gic, 2U, GICV2_INTERRUPTS_MAX), TRUE);
	CHECK(dist_read(GICD_TYPER) & 0x1FU, 15U);
	test_last_spi(GICV2_INTERRUPTS_MAX - 1U);
}

static void test_interrupt_count(void)
{
	uint32 id;

	CHECK(gicv2_reset_with(&gic, 2U, 320U), TRUE);
	CHECK(dist_read(GICD_TYPER) & 0x1FU, 9U);
	test_last_spi(319U);
	for (id = 320U; id < 1024U; id += 32U) {
		dist(GICD_ISENABLER + id / 8U, 0xFFFFFFFFU);
		dist(GICD_ISPENDR + id / 8U, 0xFFFFFFFFU);
		dist(GICD_ISACTIVER + id / 8U, 0xFFFFFFFFU);
		CHECK(dist_read(GICD_ISENABLER + id / 8U), 0U);
		CHECK(dist_read(GICD_ISPENDR + id / 8U), 0U);
		CHECK(dist_read(GICD_ISACTIVER + id / 8U), 0U);
	}
	for (id = 320U; id < 1024U; id += 4U) {
		dist(GICD_IPRIORITYR + id, 0xFFFFFFFFU);
		dist(GICD_ITARGETSR + id, 0xFFFFFFFFU);
		dist(GICD_ICFGR + id / 4U, 0xFFFFFFFFU);
		CHECK(dist_read(GICD_IPRIORITYR + id), 0U);
		CHECK(dist_read(GICD_ITARGETSR + id), 0U);
		CHECK(dist_read(GICD_ICFGR + id / 4U), 0U);
	}
	gicv2_set_line(&gic, 0U, 320U, TRUE);
	CHECK(iar(0U), GICV2_SPURIOUS);
	gicv2_reset(&gic, 2U);
	CHECK(dist_read(GICD_TYPER) & 0x1FU, 7U);
	CHECK(dist_read(GICD_ISENABLER + 36U), 0U);
	test_last_spi(255U);
}

static void test_registers(void)
{
	start(1U);
	dist(GICD_CTLR, 0xFFFFFFFEU);
	CHECK(dist_read(GICD_CTLR), 0U);
	dist(GICD_CTLR, 0xFFFFFFFFU);
	CHECK(dist_read(GICD_CTLR), 1U);
	dist(GICD_TYPER, 0U);
	CHECK(dist_read(GICD_TYPER), 0xFC07U);
	gicv2_dist_write(&gic, 0U, GICD_IPRIORITYR + 34U, 2U, 0x12FFU);
	CHECK(dist_read(GICD_IPRIORITYR + 32U), 0x10F0A0A0U);
	CHECK(gicv2_dist_read(&gic, 0U, GICD_IPRIORITYR + 34U, 1U), 0xF0U);
	dist(GICD_ICFGR + 8U, 0xFFFFFFFFU);
	CHECK(dist_read(GICD_ICFGR + 8U), 0xAAAAAAAAU);
	dist(GICD_ICFGR + 4U, 0xFFFFFFFFU);
	CHECK(dist_read(GICD_ICFGR + 4U), 0U);
	dist(GICD_ICENABLER + 4U, 0x0000FF00U);
	CHECK(dist_read(GICD_ICENABLER + 4U), 0xFFFF00FFU);
	dist(GICD_ICENABLER, 0xFFFFFFFFU);
	CHECK(dist_read(GICD_ISENABLER), 0xFFFFU);	/* the SGIs stay */
	dist(GICD_ISPENDR, 0xFFFFFFFFU);
	CHECK(dist_read(GICD_ISPENDR), 0xFFFF0000U);	/* not the SGIs */
	dist(GICD_ICPENDR, 0xFFFF0000U);
	CHECK(dist_read(GICD_ICPENDR), 0U);
	dist(GICD_ISACTIVER + 4U, 6U);
	CHECK(dist_read(GICD_ISACTIVER + 4U), 6U);
	dist(GICD_ICACTIVER + 4U, 2U);
	CHECK(dist_read(GICD_ICACTIVER + 4U), 4U);
	/* beyond the implemented interrupts, and reserved */
	dist(GICD_ISENABLER + 32U, 0xFFFFFFFFU);
	CHECK(dist_read(GICD_ISENABLER + 32U), 0U);
	dist(GICD_IPRIORITYR + 256U, 0xFFFFFFFFU);
	CHECK(dist_read(GICD_IPRIORITYR + 256U), 0U);
	dist(GICD_ITARGETSR + 256U, 0xFFFFFFFFU);
	CHECK(dist_read(GICD_ITARGETSR + 256U), 0U);
	dist(GICD_ICFGR + 64U, 0xFFFFFFFFU);
	CHECK(dist_read(GICD_ICFGR + 64U), 0U);
	dist(0xF04U, 0xFFFFFFFFU);
	CHECK(dist_read(0xF04U), 0U);
	dist(0xF30U, 0xFFFFFFFFU);
	CHECK(dist_read(0xF30U), 0U);
	gicv2_cpu_write(&gic, 0U, GICC_CTLR, 0xFFFFFFFFU);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_CTLR), 0x261U);
	gicv2_cpu_write(&gic, 0U, GICC_PMR, 0xFFU);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_PMR), 0xF0U);
	gicv2_cpu_write(&gic, 0U, GICC_BPR, 0U);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_BPR), 3U);
	gicv2_cpu_write(&gic, 0U, GICC_BPR, 0xFEU);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_BPR), 6U);
	gicv2_cpu_write(&gic, 0U, GICC_IAR, 0U);
	gicv2_cpu_write(&gic, 0U, GICC_APR0, 0x00010002U);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_APR0), 2U);
	CHECK(rpr(), 0x10U);
}

static void test_level(void)
{
	start(1U);
	CHECK(gicv2_irq(&gic, 0U), FALSE);
	gicv2_set_line(&gic, 0U, 40U, TRUE);
	CHECK(gicv2_irq(&gic, 0U), TRUE);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_HPPIR), 40U);
	CHECK(iar(0U), 40U);
	CHECK(rpr(), 0xA0U);
	CHECK(gicv2_irq(&gic, 0U), FALSE);		/* active */
	CHECK(iar(0U), 1023U);
	eoi(0U, 40U);
	CHECK(rpr(), 0xFFU);
	CHECK(gicv2_irq(&gic, 0U), TRUE);		/* the level is still there */
	gicv2_set_line(&gic, 0U, 40U, FALSE);
	CHECK(gicv2_irq(&gic, 0U), FALSE);
	dist(GICD_ISPENDR + 4U, 0x100U);		/* latched by software */
	CHECK(iar(0U), 40U);
	eoi(0U, 40U);
	CHECK(gicv2_irq(&gic, 0U), FALSE);
	eoi(0U, 40U);					/* nothing is active */
	eoi(0U, 1023U);
	CHECK(rpr(), 0xFFU);
}

static void test_edge(void)
{
	start(1U);
	dist(GICD_ICFGR + 8U, 0x00020000U);		/* 40 */
	gicv2_set_line(&gic, 0U, 40U, TRUE);
	gicv2_set_line(&gic, 0U, 40U, TRUE);
	gicv2_set_line(&gic, 0U, 40U, FALSE);
	CHECK(iar(0U), 40U);
	gicv2_set_line(&gic, 0U, 40U, TRUE);		/* again, while it is active */
	CHECK(gicv2_irq(&gic, 0U), FALSE);
	eoi(0U, 40U);
	CHECK(iar(0U), 40U);
	eoi(0U, 40U);
	CHECK(iar(0U), 1023U);
}

static void test_priorities(void)
{
	start(1U);
	gicv2_dist_write(&gic, 0U, GICD_IPRIORITYR + 41U, 1U, 0x80U);
	gicv2_dist_write(&gic, 0U, GICD_IPRIORITYR + 42U, 1U, 0x40U);
	dist(GICD_ISPENDR + 4U, 0x380U);		/* 39: 0xA0, 40: 0xA0, 41: 0x80 */
	CHECK(iar(0U), 41U);
	CHECK(iar(0U), 1023U);				/* 0xA0 does not preempt 0x80 */
	dist(GICD_ISPENDR + 4U, 0x400U);
	CHECK(iar(0U), 42U);				/* 0x40 does */
	CHECK(rpr(), 0x40U);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_APR0), 0x110U);
	eoi(0U, 42U);
	CHECK(rpr(), 0x80U);
	eoi(0U, 41U);
	CHECK(iar(0U), 39U);				/* the lowest number */
	eoi(0U, 39U);
	gicv2_cpu_write(&gic, 0U, GICC_PMR, 0xA0U);
	CHECK(iar(0U), 1023U);				/* 0xA0 is not above the mask */
	gicv2_cpu_write(&gic, 0U, GICC_PMR, 0xB0U);
	CHECK(gicv2_irq(&gic, 0U), TRUE);
	gicv2_cpu_write(&gic, 0U, GICC_CTLR, 0U);
	CHECK(gicv2_irq(&gic, 0U), FALSE);
	gicv2_cpu_write(&gic, 0U, GICC_CTLR, 1U);
	dist(GICD_CTLR, 0U);
	CHECK(gicv2_irq(&gic, 0U), FALSE);
	dist(GICD_CTLR, 1U);
	dist(GICD_ICENABLER + 4U, 0x100U);
	CHECK(gicv2_irq(&gic, 0U), FALSE);
	CHECK(dist_read(GICD_ISPENDR + 4U), 0x100U);

	/* a binary point of 6: kept priorities 0x80 to 0xBF are one group */
	start(1U);
	gicv2_cpu_write(&gic, 0U, GICC_BPR, 6U);
	gicv2_dist_write(&gic, 0U, GICD_IPRIORITYR + 41U, 1U, 0x10U);
	gicv2_dist_write(&gic, 0U, GICD_IPRIORITYR + 40U, 1U, 0x60U);
	dist(GICD_ISPENDR + 4U, 0x100U);
	CHECK(iar(0U), 40U);
	CHECK(rpr(), 0U);
	dist(GICD_ISPENDR + 4U, 0x200U);
	CHECK(iar(0U), 1023U);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_HPPIR), 41U);
	eoi(0U, 40U);
	CHECK(iar(0U), 41U);
}

static void test_split_end(void)
{
	start(1U);
	gicv2_cpu_write(&gic, 0U, GICC_CTLR, 0x201U);
	gicv2_set_line(&gic, 0U, 40U, TRUE);
	CHECK(iar(0U), 40U);
	eoi(0U, 40U);
	CHECK(rpr(), 0xFFU);
	CHECK(gicv2_irq(&gic, 0U), FALSE);		/* still active */
	gicv2_cpu_write(&gic, 0U, GICC_DIR, 1023U);
	gicv2_cpu_write(&gic, 0U, GICC_DIR, 40U);
	CHECK(gicv2_irq(&gic, 0U), TRUE);
	CHECK(iar(0U), 40U);
	gicv2_cpu_write(&gic, 0U, GICC_CTLR, 1U);
	gicv2_cpu_write(&gic, 0U, GICC_DIR, 40U);	/* not with EOImode 0 */
	CHECK(dist_read(GICD_ISACTIVER + 4U), 0x100U);
}

static void test_sgi(void)
{
	start(4U);
	CHECK(dist_read(GICD_TYPER), 0xFC67U);
	gicv2_dist_write(&gic, 2U, GICD_SGIR, 4U, 0x000B0003U);	/* from 2 to 0, 1 and 3 */
	gicv2_dist_write(&gic, 1U, GICD_SGIR, 4U, 0x00010003U);
	CHECK(gicv2_irq(&gic, 2U), FALSE);
	CHECK(dist_read(GICD_SPENDSGIR), 0x06000000U);
	dist(GICD_ICPENDR, 0xFFFFFFFFU);		/* not for the SGIs */
	CHECK(dist_read(GICD_ISPENDR), 8U);
	CHECK(gicv2_cpu_read(&gic, 0U, GICC_HPPIR), 0x403U);
	CHECK(iar(0U), 0x403U);
	eoi(0U, 0x403U);
	CHECK(iar(0U), 0x803U);
	eoi(0U, 0x803U);
	CHECK(iar(0U), 1023U);
	CHECK(iar(1U), 0x803U);
	CHECK(iar(3U), 0x803U);
	gicv2_dist_write(&gic, 1U, GICD_SGIR, 4U, 0x01000005U);	/* to the others */
	CHECK(iar(0U), 0x405U);
	CHECK(gicv2_irq(&gic, 1U), FALSE);
	CHECK(iar(2U), 0x405U);
	gicv2_dist_write(&gic, 1U, GICD_SGIR, 4U, 0x03000006U);	/* reserved */
	eoi(1U, 3U);
	CHECK(gicv2_irq(&gic, 1U), FALSE);
	gicv2_dist_write(&gic, 1U, GICD_SGIR, 4U, 0x02FF0007U);	/* to itself */
	CHECK(iar(1U), 0x407U);
	eoi(0U, 5U);
	dist(GICD_SPENDSGIR + 8U, 0x00000900U);			/* 9, from 0 and 3 */
	CHECK(dist_read(GICD_CPENDSGIR + 8U), 0x00000900U);
	dist(GICD_CPENDSGIR + 8U, 0x00000100U);
	CHECK(iar(0U), 0xC09U);
}

static void test_targets(void)
{
	start(4U);
	CHECK(gicv2_dist_read(&gic, 2U, GICD_ITARGETSR, 4U), 0x04040404U);
	gicv2_dist_write(&gic, 2U, GICD_ITARGETSR, 4U, 0U);
	CHECK(gicv2_dist_read(&gic, 2U, GICD_ITARGETSR + 28U, 4U), 0x04040404U);
	gicv2_dist_write(&gic, 0U, GICD_ITARGETSR + 40U, 1U, 0xF6U);
	CHECK(gicv2_dist_read(&gic, 0U, GICD_ITARGETSR + 40U, 1U), 6U);
	gicv2_set_line(&gic, 0U, 40U, TRUE);
	CHECK(gicv2_irq(&gic, 0U), FALSE);
	CHECK(gicv2_irq(&gic, 1U), TRUE);
	CHECK(gicv2_irq(&gic, 2U), TRUE);
	CHECK(iar(2U), 40U);
	CHECK(gicv2_irq(&gic, 1U), FALSE);
	gicv2_set_line(&gic, 3U, 30U, TRUE);		/* a PPI: that CPU's only */
	CHECK(gicv2_irq(&gic, 1U), FALSE);
	CHECK(iar(3U), 30U);
}

int main(void)
{
	test_reset();
	test_refused_interrupt_counts();
	test_interrupt_count();
	test_registers();
	test_level();
	test_edge();
	test_priorities();
	test_split_end();
	test_sgi();
	test_targets();
	printf("gicv2: %d failures\n", failures);
	return (failures == 0) ? 0 : 1;
}
