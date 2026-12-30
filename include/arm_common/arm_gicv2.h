/*
 * The Generic Interrupt Controller version 2 (GIC-400): the distributor and
 * the CPU interfaces, as Non-secure software sees them. The targets connect
 * it to their bus and their cores.
 *
 * All the interrupts are in Group 1 and are signalled as IRQ: the secure
 * firmware of a board sets them up so before it starts Non-secure software.
 * The registers and bits of Group 0 read as zero and ignore writes. The
 * virtual CPU interface (GICH, GICV) is not here.
 *
 * A priority is kept as the hardware does: 0x80 and the upper bits of half of
 * what Non-secure software writes. GIC-400 has 32 priorities, 16 of them
 * Non-secure.
 */
#ifndef ARM_COMMON_ARM_GICV2_H
#define ARM_COMMON_ARM_GICV2_H

#include "std_types.h"

#define GICV2_CPU_MAX 8U
#define GICV2_INTERRUPTS 256U		/* GICD_TYPER.ITLinesNumber = 7 */
#define GICV2_INTERRUPTS_MAX 512U
#define GICV2_SGI_NUM 16U
#define GICV2_PRIVATE_NUM 32U		/* SGIs and PPIs: each CPU has its own */
#define GICV2_SPURIOUS 1023U

#define GICV2_DIST_SIZE 0x1000U
#define GICV2_CPU_SIZE 0x2000U

/* The distributor's registers */
#define GICD_CTLR 0x000U
#define GICD_TYPER 0x004U
#define GICD_IIDR 0x008U
#define GICD_ISENABLER 0x100U
#define GICD_ICENABLER 0x180U
#define GICD_ISPENDR 0x200U
#define GICD_ICPENDR 0x280U
#define GICD_ISACTIVER 0x300U
#define GICD_ICACTIVER 0x380U
#define GICD_IPRIORITYR 0x400U
#define GICD_ITARGETSR 0x800U
#define GICD_ICFGR 0xC00U
#define GICD_SGIR 0xF00U
#define GICD_CPENDSGIR 0xF10U
#define GICD_SPENDSGIR 0xF20U
#define GICD_ID 0xFD0U			/* PIDR4 to CIDR3 */

/* A CPU interface's registers */
#define GICC_CTLR 0x0000U
#define GICC_PMR 0x0004U
#define GICC_BPR 0x0008U
#define GICC_IAR 0x000CU
#define GICC_EOIR 0x0010U
#define GICC_RPR 0x0014U
#define GICC_HPPIR 0x0018U
#define GICC_APR0 0x00D0U
#define GICC_IIDR 0x00FCU
#define GICC_DIR 0x1000U

#define GICC_CTLR_ENABLE 0x001U
#define GICC_CTLR_EOIMODE 0x200U
#define GICC_CTLR_WRITABLE 0x261U	/* EOImodeNS, the bypass disables, EnableGrp1 */

#define GICV2_PRIORITY_NON_SECURE 0x80U
#define GICV2_PRIORITY_BITS 0xF8U
#define GICV2_PRIORITY_IDLE 0x100U	/* no interrupt is active */
#define GICV2_BPR_MIN 3U

typedef struct {
	uint8 enabled;
	uint8 pending;		/* latched: an edge, or by software */
	uint8 active;
	uint8 line;		/* the device's level */
	uint8 edge;		/* GICD_ICFGR: edge-triggered */
	uint8 priority;
	uint8 targets;		/* SPIs: the CPUs */
	uint8 sources;		/* SGIs: the CPUs that sent it */
} GicV2InterruptType;

typedef struct {
	uint32 ctlr;
	uint32 priority_mask;
	uint32 binary_point;
	uint32 active_priorities;	/* a bit for each of the 32 priorities */
	GicV2InterruptType interrupts[GICV2_PRIVATE_NUM];
} GicV2CpuType;

typedef struct {
	uint32 cpu_num;
	uint32 interrupt_num;
	uint32 ctlr;
	GicV2CpuType cpus[GICV2_CPU_MAX];
	GicV2InterruptType shared[GICV2_INTERRUPTS_MAX - GICV2_PRIVATE_NUM];
} GicV2Type;

/* The board has the interrupt. The second limit is always true then, and lets the compiler see the end of shared[]. */
static inline std_bool gicv2_is_implemented(const GicV2Type *gic, uint32 id)
{
	return (id < gic->interrupt_num) && (id < GICV2_INTERRUPTS_MAX);
}

/* The interrupt as a CPU sees it, for an implemented ID */
static inline GicV2InterruptType *gicv2_interrupt(GicV2Type *gic, uint32 cpu, uint32 id)
{
	if (id < GICV2_PRIVATE_NUM) {
		return &gic->cpus[cpu].interrupts[id];
	}
	return &gic->shared[id - GICV2_PRIVATE_NUM];
}

/*
 * The reset, and what the firmware leaves: the priority mask open. The number
 * of interrupts is a multiple of 32, from 32 up to GICV2_INTERRUPTS_MAX.
 * FALSE for another number: nothing is changed then.
 */
static inline std_bool gicv2_reset_with(GicV2Type *gic, uint32 cpu_num, uint32 interrupt_num)
{
	uint32 cpu;
	uint32 i;

	if ((interrupt_num < GICV2_PRIVATE_NUM) || (interrupt_num > GICV2_INTERRUPTS_MAX) || ((interrupt_num % 32U) != 0U)) {
		return FALSE;
	}
	gic->interrupt_num = interrupt_num;
	for (i = 0U; i < (interrupt_num - GICV2_PRIVATE_NUM); i++) {
		gic->shared[i] = (GicV2InterruptType){ .targets = (cpu_num == 1U) ? 1U : 0U };
	}
	for (cpu = 0U; cpu < GICV2_CPU_MAX; cpu++) {
		for (i = 0U; i < GICV2_PRIVATE_NUM; i++) {
			uint8 sgi = (i < GICV2_SGI_NUM) ? 1U : 0U;	/* always enabled, edge-triggered */

			gic->cpus[cpu].interrupts[i] = (GicV2InterruptType){ .enabled = sgi, .edge = sgi };
		}
		gic->cpus[cpu].ctlr = 0U;
		gic->cpus[cpu].priority_mask = GICV2_PRIORITY_BITS;
		gic->cpus[cpu].binary_point = GICV2_BPR_MIN;
		gic->cpus[cpu].active_priorities = 0U;
	}
	gic->cpu_num = cpu_num;
	gic->ctlr = 0U;
	return TRUE;
}

static inline void gicv2_reset(GicV2Type *gic, uint32 cpu_num)
{
	(void)gicv2_reset_with(gic, cpu_num, GICV2_INTERRUPTS);
}

/* A device's line: a level, or an edge that is latched. For an SPI the CPU does not matter. */
static inline void gicv2_set_line(GicV2Type *gic, uint32 cpu, uint32 id, std_bool asserted)
{
	GicV2InterruptType *interrupt;

	if (!gicv2_is_implemented(gic, id)) {
		return;
	}
	interrupt = gicv2_interrupt(gic, cpu, id);
	if (asserted && (interrupt->edge != 0U) && (interrupt->line == 0U)) {
		interrupt->pending = 1U;
	}
	interrupt->line = asserted ? 1U : 0U;
}

static inline std_bool gicv2_is_pending(const GicV2InterruptType *interrupt)
{
	return (interrupt->pending != 0U) || ((interrupt->edge == 0U) && (interrupt->line != 0U));
}

/* ------------------------------------------------------------------ */
/* Which interrupt a CPU gets */

/* The pending interrupt with the highest priority (the lowest value; the lowest number among equals) */
static inline uint32 gicv2_highest_pending(GicV2Type *gic, uint32 cpu, uint32 *priority)
{
	uint32 best = GICV2_SPURIOUS;
	uint32 id;

	*priority = GICV2_PRIORITY_IDLE;
	for (id = 0U; id < gic->interrupt_num; id++) {
		const GicV2InterruptType *interrupt = gicv2_interrupt(gic, cpu, id);

		if ((interrupt->enabled == 0U) || (interrupt->active != 0U) || !gicv2_is_pending(interrupt)) {
			continue;
		}
		if ((id >= GICV2_PRIVATE_NUM) && ((interrupt->targets & (1U << cpu)) == 0U)) {
			continue;
		}
		if (interrupt->priority < *priority) {
			*priority = interrupt->priority;
			best = id;
		}
	}
	return best;
}

/* GICC_HPPIR: enabled, and above the priority mask */
static inline uint32 gicv2_presented(GicV2Type *gic, uint32 cpu, uint32 *priority)
{
	uint32 id;

	*priority = GICV2_PRIORITY_IDLE;
	if ((gic->ctlr == 0U) || ((gic->cpus[cpu].ctlr & GICC_CTLR_ENABLE) == 0U)) {
		return GICV2_SPURIOUS;
	}
	id = gicv2_highest_pending(gic, cpu, priority);
	return (*priority < gic->cpus[cpu].priority_mask) ? id : GICV2_SPURIOUS;
}

/* The group priority of the active interrupt with the highest one */
static inline uint32 gicv2_running_priority(const GicV2Type *gic, uint32 cpu)
{
	uint32 active = gic->cpus[cpu].active_priorities;
	uint32 i;

	for (i = 0U; i < 32U; i++) {
		if ((active & (1U << i)) != 0U) {
			return i << 3U;
		}
	}
	return GICV2_PRIORITY_IDLE;
}

/* The interrupt that is signalled to the CPU: it preempts the running priority; or GICV2_SPURIOUS */
static inline uint32 gicv2_signalled(GicV2Type *gic, uint32 cpu)
{
	uint32 priority;
	uint32 id = gicv2_presented(gic, cpu, &priority);

	return (priority < gicv2_running_priority(gic, cpu)) ? id : GICV2_SPURIOUS;
}

static inline std_bool gicv2_irq(GicV2Type *gic, uint32 cpu)
{
	return gicv2_signalled(gic, cpu) != GICV2_SPURIOUS;
}

/* The sender of a pending SGI: the lowest number of several */
static inline uint32 gicv2_sgi_source(const GicV2InterruptType *sgi)
{
	uint32 source = 0U;

	while ((sgi->sources & (1U << source)) == 0U) {
		source++;
	}
	return source;
}

/* GICC_IAR: it becomes active, and its priority the running one. An SGI comes with its sender. */
static inline uint32 gicv2_acknowledge(GicV2Type *gic, uint32 cpu)
{
	uint32 id = gicv2_signalled(gic, cpu);
	GicV2InterruptType *interrupt;
	uint32 group_priority;
	uint32 source = 0U;

	if (id == GICV2_SPURIOUS) {
		return id;
	}
	interrupt = gicv2_interrupt(gic, cpu, id);
	if (id < GICV2_SGI_NUM) {
		source = gicv2_sgi_source(interrupt);
		interrupt->sources &= (uint8)~(1U << source);
	}
	interrupt->pending = (interrupt->sources != 0U) ? 1U : 0U;
	interrupt->active = 1U;
	group_priority = interrupt->priority & (0xFFU << gic->cpus[cpu].binary_point);
	gic->cpus[cpu].active_priorities |= 1U << (group_priority >> 3U);
	return id | (source << 10U);
}

/* GICC_EOIR: the priority drops; with EOImode 0 the interrupt is no longer active either. */
static inline void gicv2_end(GicV2Type *gic, uint32 cpu, uint32 id)
{
	uint32 *active = &gic->cpus[cpu].active_priorities;

	if (!gicv2_is_implemented(gic, id) || (*active == 0U)) {
		return;
	}
	*active &= *active - 1U;	/* the highest priority is the lowest bit */
	if ((gic->cpus[cpu].ctlr & GICC_CTLR_EOIMODE) == 0U) {
		gicv2_interrupt(gic, cpu, id)->active = 0U;
	}
}

/* GICC_DIR, with EOImode 1 */
static inline void gicv2_deactivate(GicV2Type *gic, uint32 cpu, uint32 id)
{
	if (gicv2_is_implemented(gic, id) && ((gic->cpus[cpu].ctlr & GICC_CTLR_EOIMODE) != 0U)) {
		gicv2_interrupt(gic, cpu, id)->active = 0U;
	}
}

/* ------------------------------------------------------------------ */
/* Priorities as Non-secure software reads and writes them */

static inline uint32 gicv2_priority_view(uint32 priority)
{
	return ((priority & GICV2_PRIORITY_NON_SECURE) != 0U) ? ((priority << 1U) & 0xFFU) : 0U;
}

static inline uint8 gicv2_priority_kept(uint32 value)
{
	return (uint8)((GICV2_PRIORITY_NON_SECURE | ((value & 0xFFU) >> 1U)) & GICV2_PRIORITY_BITS);
}

/* ------------------------------------------------------------------ */
/* The CPU interface's registers: words */

static inline uint32 gicv2_cpu_read(GicV2Type *gic, uint32 cpu, uint32 offset)
{
	uint32 priority;
	uint32 id;

	switch (offset) {
	case GICC_CTLR:
		return gic->cpus[cpu].ctlr;
	case GICC_PMR:
		return gicv2_priority_view(gic->cpus[cpu].priority_mask);
	case GICC_BPR:
		return gic->cpus[cpu].binary_point;
	case GICC_IAR:
		return gicv2_acknowledge(gic, cpu);
	case GICC_RPR:
		priority = gicv2_running_priority(gic, cpu);
		return (priority == GICV2_PRIORITY_IDLE) ? 0xFFU : gicv2_priority_view(priority);
	case GICC_HPPIR:
		id = gicv2_presented(gic, cpu, &priority);
		return (id < GICV2_SGI_NUM) ? (id | (gicv2_sgi_source(gicv2_interrupt(gic, cpu, id)) << 10U)) : id;
	case GICC_APR0:
		return gic->cpus[cpu].active_priorities >> 16U;
	case GICC_IIDR:
		return 0x0202143BU;
	default:
		return 0U;
	}
}

static inline void gicv2_cpu_write(GicV2Type *gic, uint32 cpu, uint32 offset, uint32 value)
{
	GicV2CpuType *interface = &gic->cpus[cpu];

	switch (offset) {
	case GICC_CTLR:
		interface->ctlr = value & GICC_CTLR_WRITABLE;
		break;
	case GICC_PMR:
		interface->priority_mask = gicv2_priority_kept(value);
		break;
	case GICC_BPR:
		value &= 7U;
		interface->binary_point = (value < GICV2_BPR_MIN) ? GICV2_BPR_MIN : value;
		break;
	case GICC_EOIR:
		gicv2_end(gic, cpu, value & 0x3FFU);
		break;
	case GICC_APR0:
		interface->active_priorities = value << 16U;
		break;
	case GICC_DIR:
		gicv2_deactivate(gic, cpu, value & 0x3FFU);
		break;
	default:
		break;
	}
}

/* ------------------------------------------------------------------ */
/* The distributor's registers: bytes, but for a few words */

/* One bit of a register with a bit for each interrupt */
static inline uint32 gicv2_dist_read_bit(const GicV2InterruptType *interrupt, uint32 reg)
{
	switch (reg) {
	case GICD_ISENABLER:
	case GICD_ICENABLER:
		return interrupt->enabled;
	case GICD_ISPENDR:
	case GICD_ICPENDR:
		return gicv2_is_pending(interrupt) ? 1U : 0U;
	default:	/* GICD_ISACTIVER, GICD_ICACTIVER */
		return interrupt->active;
	}
}

static inline void gicv2_dist_write_bit(GicV2InterruptType *interrupt, uint32 reg, std_bool sgi)
{
	switch (reg) {
	case GICD_ISENABLER:
		interrupt->enabled = 1U;
		break;
	case GICD_ICENABLER:
		interrupt->enabled = sgi ? 1U : 0U;
		break;
	case GICD_ISPENDR:
		interrupt->pending = sgi ? interrupt->pending : 1U;
		break;
	case GICD_ICPENDR:
		interrupt->pending = sgi ? interrupt->pending : 0U;
		break;
	case GICD_ISACTIVER:
		interrupt->active = 1U;
		break;
	default:	/* GICD_ICACTIVER */
		interrupt->active = 0U;
		break;
	}
}

/* An SGI's senders, for one CPU: set or cleared by GICD_SPENDSGIR and GICD_CPENDSGIR */
static inline void gicv2_set_sources(GicV2InterruptType *interrupt, uint32 sources)
{
	interrupt->sources = (uint8)sources;
	interrupt->pending = (sources != 0U) ? 1U : 0U;
}

static inline uint32 gicv2_dist_id(uint32 offset)
{
	static const uint8 ids[12] = { 0x04U, 0U, 0U, 0U, 0x90U, 0xB4U, 0x2BU, 0U, 0x0DU, 0xF0U, 0x05U, 0xB1U };

	return ((offset & 3U) == 0U) ? ids[(offset - GICD_ID) / 4U] : 0U;
}

static inline uint32 gicv2_dist_word(const GicV2Type *gic, uint32 offset)
{
	switch (offset) {
	case GICD_CTLR:
		return gic->ctlr;
	case GICD_TYPER:	/* 31 lockable SPIs, the Security Extensions */
		return 0xFC00U | ((gic->cpu_num - 1U) << 5U) | ((gic->interrupt_num / 32U) - 1U);
	case GICD_IIDR:
		return 0x0200143BU;
	default:
		return 0U;
	}
}

static inline uint32 gicv2_dist_read_byte(GicV2Type *gic, uint32 cpu, uint32 offset)
{
	uint32 value = 0U;
	uint32 id;
	uint32 i;

	if (offset < GICD_ISENABLER) {
		return (gicv2_dist_word(gic, offset & ~3U) >> (8U * (offset & 3U))) & 0xFFU;
	}
	if (offset < GICD_IPRIORITYR) {
		id = (offset & 0x7FU) * 8U;
		for (i = 0U; (i < 8U) && gicv2_is_implemented(gic, id); i++) {
			value |= gicv2_dist_read_bit(gicv2_interrupt(gic, cpu, id + i), offset & ~0x7FU) << i;
		}
		return value;
	}
	if (offset < GICD_ITARGETSR) {
		id = offset - GICD_IPRIORITYR;
		return gicv2_is_implemented(gic, id) ? gicv2_priority_view(gicv2_interrupt(gic, cpu, id)->priority) : 0U;
	}
	if (offset < GICD_ICFGR) {
		id = offset - GICD_ITARGETSR;
		if (!gicv2_is_implemented(gic, id) || (gic->cpu_num == 1U)) {
			return 0U;
		}
		return (id < GICV2_PRIVATE_NUM) ? (1U << cpu) : gicv2_interrupt(gic, cpu, id)->targets;
	}
	if (offset < GICD_SGIR) {
		id = (offset - GICD_ICFGR) * 4U;
		for (i = 0U; (i < 4U) && gicv2_is_implemented(gic, id); i++) {
			value |= (uint32)gicv2_interrupt(gic, cpu, id + i)->edge << ((2U * i) + 1U);
		}
		return value;
	}
	if ((offset >= GICD_CPENDSGIR) && (offset < (GICD_SPENDSGIR + GICV2_SGI_NUM))) {
		return gic->cpus[cpu].interrupts[offset & 0xFU].sources;
	}
	return (offset >= GICD_ID) ? gicv2_dist_id(offset) : 0U;
}

static inline void gicv2_dist_write_byte(GicV2Type *gic, uint32 cpu, uint32 offset, uint32 value)
{
	uint32 id;
	uint32 i;

	if (offset < GICD_ISENABLER) {
		if (offset == GICD_CTLR) {
			gic->ctlr = value & 1U;
		}
	}
	else if (offset < GICD_IPRIORITYR) {
		id = (offset & 0x7FU) * 8U;
		for (i = 0U; (i < 8U) && gicv2_is_implemented(gic, id); i++) {
			if ((value & (1U << i)) != 0U) {
				gicv2_dist_write_bit(gicv2_interrupt(gic, cpu, id + i), offset & ~0x7FU, id < GICV2_SGI_NUM);
			}
		}
	}
	else if (offset < GICD_ITARGETSR) {
		id = offset - GICD_IPRIORITYR;
		if (gicv2_is_implemented(gic, id)) {
			gicv2_interrupt(gic, cpu, id)->priority = gicv2_priority_kept(value);
		}
	}
	else if (offset < GICD_ICFGR) {
		id = offset - GICD_ITARGETSR;
		if ((id >= GICV2_PRIVATE_NUM) && gicv2_is_implemented(gic, id) && (gic->cpu_num != 1U)) {
			gicv2_interrupt(gic, cpu, id)->targets = (uint8)(value & ((1U << gic->cpu_num) - 1U));
		}
	}
	else if (offset < GICD_SGIR) {
		id = (offset - GICD_ICFGR) * 4U;
		for (i = 0U; (i < 4U) && (id >= GICV2_PRIVATE_NUM) && gicv2_is_implemented(gic, id); i++) {
			gicv2_interrupt(gic, cpu, id + i)->edge = (uint8)((value >> ((2U * i) + 1U)) & 1U);
		}
	}
	else if ((offset >= GICD_CPENDSGIR) && (offset < (GICD_SPENDSGIR + GICV2_SGI_NUM))) {
		GicV2InterruptType *sgi = &gic->cpus[cpu].interrupts[offset & 0xFU];

		gicv2_set_sources(sgi, (offset < GICD_SPENDSGIR) ? (sgi->sources & ~value) : (sgi->sources | (value & 0xFFU)));
	}
}

/* GICD_SGIR: to the CPUs of the list, to all but this one, or to this one */
static inline void gicv2_send_sgi(GicV2Type *gic, uint32 cpu, uint32 value)
{
	uint32 filter = (value >> 24U) & 3U;
	uint32 targets = (value >> 16U) & 0xFFU;
	uint32 i;

	if (filter == 1U) {
		targets = ~(1U << cpu);
	}
	else if (filter == 2U) {
		targets = 1U << cpu;
	}
	else if (filter == 3U) {		/* reserved */
		targets = 0U;
	}
	for (i = 0U; i < gic->cpu_num; i++) {
		if ((targets & (1U << i)) != 0U) {
			GicV2InterruptType *sgi = &gic->cpus[i].interrupts[value & 0xFU];

			gicv2_set_sources(sgi, sgi->sources | (1U << cpu));
		}
	}
}

/* An access of 1, 2 or 4 bytes; GICD_SGIR is written as a word. */
static inline uint32 gicv2_dist_read(GicV2Type *gic, uint32 cpu, uint32 offset, uint32 size)
{
	uint32 value = 0U;
	uint32 i;

	for (i = 0U; i < size; i++) {
		value |= gicv2_dist_read_byte(gic, cpu, offset + i) << (8U * i);
	}
	return value;
}

static inline void gicv2_dist_write(GicV2Type *gic, uint32 cpu, uint32 offset, uint32 size, uint32 value)
{
	uint32 i;

	if (offset == GICD_SGIR) {
		gicv2_send_sgi(gic, cpu, value);
		return;
	}
	for (i = 0U; i < size; i++) {
		gicv2_dist_write_byte(gic, cpu, offset + i, (value >> (8U * i)) & 0xFFU);
	}
}

#endif /* ARM_COMMON_ARM_GICV2_H */
