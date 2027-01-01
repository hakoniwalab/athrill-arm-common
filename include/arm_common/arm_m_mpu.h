/*
 * Armv7-M PMSAv7. TEX, S, C and B are stored. The checks model access
 * permissions and execute-never, without cache or memory ordering effects.
 */
#ifndef ARM_COMMON_ARM_M_MPU_H
#define ARM_COMMON_ARM_M_MPU_H

#include "arm_m_types.h"

#define ARM_M_MPU_ENABLE	1U
#define ARM_M_MPU_HFNMIENA	2U
#define ARM_M_MPU_PRIVDEFENA	4U
#define ARM_M_MPU_RASR_MASK	0x173FFF3FU

#define ARM_M_MPU_READ		1U
#define ARM_M_MPU_WRITE		2U
#define ARM_M_MPU_EXEC		4U

static inline void ArmMMPUReset(ArmMStateType *m, uint32 count)
{
	uint32 i;

	m->mpu_regions = count <= ARM_M_MPU_MAX_REGIONS ? count : ARM_M_MPU_MAX_REGIONS;
	m->mpu_ctrl = 0U;
	m->mpu_rnr = 0U;
	m->mmfar = 0U;
	for (i = 0U; i < ARM_M_MPU_MAX_REGIONS; i++) {
		m->mpu_rbar[i] = 0U;
		m->mpu_rasr[i] = 0U;
	}
}

/* The alias pairs replace the low two bits of RNR. */
static inline uint32 ArmMMPURegion(const ArmMStateType *m, uint32 offset)
{
	if (offset <= 0xDA0U) {
		return m->mpu_rnr;
	}
	return (m->mpu_rnr & ~3U) | ((offset - 0xD9CU) >> 3);
}

static inline uint32 ArmMMPURead(const ArmMStateType *m, uint32 offset)
{
	uint32 n;

	switch (offset) {
	case 0xD90U:
		return m->mpu_regions << 8;
	case 0xD94U:
		return m->mpu_ctrl;
	case 0xD98U:
		return m->mpu_rnr;
	default:
		n = ArmMMPURegion(m, offset);
		if (n >= m->mpu_regions) {
			return 0U;
		}
		return (offset & 4U) ? m->mpu_rbar[n] | n : m->mpu_rasr[n];
	}
}

static inline void ArmMMPUWrite(ArmMStateType *m, uint32 offset, uint32 value, uint32 mask)
{
	uint32 n;

	value &= mask;
	switch (offset) {
	case 0xD90U:
		return;
	case 0xD94U:
		m->mpu_ctrl = ((m->mpu_ctrl & ~mask) | value) & 7U;
		return;
	case 0xD98U:
		m->mpu_rnr = ((m->mpu_rnr & ~mask) | value) & 0xFFU;
		return;
	default:
		n = ArmMMPURegion(m, offset);
		if ((offset & 4U) && (value & 16U)) {
			m->mpu_rnr = value & 15U;
			n = m->mpu_rnr;
		}
		if (n >= m->mpu_regions) {
			return;
		}
		if (offset & 4U) {
			m->mpu_rbar[n] = ((m->mpu_rbar[n] & ~mask) | value) & ~31U;
		}
		else {
			m->mpu_rasr[n] = ((m->mpu_rasr[n] & ~mask) | value) & ARM_M_MPU_RASR_MASK;
		}
	}
}

static inline bool ArmMMPUActive(const ArmMStateType *m)
{
	return (m->mpu_ctrl & ARM_M_MPU_ENABLE) &&
		((m->mpu_ctrl & ARM_M_MPU_HFNMIENA) ||
		(!m->faultmask && !m->active[ARM_M_EXC_NMI] && !m->active[ARM_M_EXC_HARDFAULT]));
}

static inline uint32 ArmMMPUPermissions(uint32 rasr, bool privileged)
{
	uint32 ap = (rasr >> 24) & 7U;
	uint32 rights = 0U;

	if (ap == 3U || (privileged && (ap == 1U || ap == 2U))) {
		rights = ARM_M_MPU_READ | ARM_M_MPU_WRITE;
	}
	else if (ap == 2U || ap >= 6U || (privileged && ap == 5U)) {
		rights = ARM_M_MPU_READ;
	}
	if (rights && !(rasr & (1U << 28))) {
		rights |= ARM_M_MPU_EXEC;
	}
	return rights;
}

/* Half-open bounds include the end of the 32-bit address space. */
typedef struct {
	uint64 start;
	uint64 end;
	uint32 rights;
} ArmMMPURange;

static inline void ArmMMPUCut(ArmMMPURange *range, uint32 addr, uint64 edge)
{
	if (edge <= addr && edge > range->start) {
		range->start = edge;
	}
	if (edge > addr && edge < range->end) {
		range->end = edge;
	}
}

/* Stop at the first match. Higher regions can cut holes in that match. */
static inline ArmMMPURange ArmMMPUSpan(const ArmMStateType *m, uint32 addr, bool privileged)
{
	ArmMMPURange range = {0U, 1ULL << 32, 0U};
	bool active = ArmMMPUActive(m);
	bool ppb = (addr >> 20) == 0xE00U;
	uint32 n;

	if (active) {
		ArmMMPUCut(&range, addr, 0xE0000000U);
		ArmMMPUCut(&range, addr, 0xE0100000U);
	}
	if (active && !ppb) {
		for (n = m->mpu_regions; n > 0U; n--) {
			uint32 rasr = m->mpu_rasr[n - 1U];
			uint32 bits = ((rasr >> 1) & 31U) + 1U;
			uint64 size;
			uint64 base;

			if (!(rasr & 1U) || bits < 5U) {
				continue;
			}
			size = 1ULL << bits;
			base = m->mpu_rbar[n - 1U] & ~(size - 1U);
			ArmMMPUCut(&range, addr, base);
			ArmMMPUCut(&range, addr, base + size);
			if (addr < base || addr >= base + size) {
				continue;
			}
			if (bits >= 8U && (rasr & 0xFF00U)) {
				uint32 sub = (uint32)((addr - base) >> (bits - 3U));

				ArmMMPUCut(&range, addr, base + sub * (size >> 3));
				ArmMMPUCut(&range, addr, base + (sub + 1U) * (size >> 3));
				if (rasr & (0x100U << sub)) {
					continue;
				}
			}
			range.rights = ArmMMPUPermissions(rasr, privileged);
			if (addr >= 0xE0000000U) {
				range.rights &= ~ARM_M_MPU_EXEC;
			}
			return range;
		}
		if (!privileged || !(m->mpu_ctrl & ARM_M_MPU_PRIVDEFENA)) {
			return range;
		}
	}
	/* The default map marks peripheral, external device and system space XN. */
	ArmMMPUCut(&range, addr, 0x40000000U);
	ArmMMPUCut(&range, addr, 0x60000000U);
	ArmMMPUCut(&range, addr, 0xA0000000U);
	ArmMMPUCut(&range, addr, 0xE0000000U);
	range.rights = ARM_M_MPU_READ | ARM_M_MPU_WRITE;
	if (addr < 0x40000000U || (addr >= 0x60000000U && addr < 0xA0000000U)) {
		range.rights |= ARM_M_MPU_EXEC;
	}
	return range;
}

/* Join adjacent spans when their permissions agree. */
static inline ArmMMPURange ArmMMPUWindow(const ArmMStateType *m, uint32 addr, bool privileged)
{
	ArmMMPURange range = ArmMMPUSpan(m, addr, privileged);

	while (range.start != 0U) {
		ArmMMPURange left = ArmMMPUSpan(m, (uint32)(range.start - 1U), privileged);

		if (left.rights != range.rights) {
			break;
		}
		range.start = left.start;
	}
	while (range.end != (1ULL << 32)) {
		ArmMMPURange right = ArmMMPUSpan(m, (uint32)range.end, privileged);

		if (right.rights != range.rights) {
			break;
		}
		range.end = right.end;
	}
	return range;
}

/* Check the whole transfer before touching memory. */
static inline bool ArmMMPUAllows(const ArmMStateType *m, uint32 addr, uint32 size, bool privileged, uint32 access)
{
	uint64 end = (uint64)addr + size;

	if (!(m->mpu_ctrl & ARM_M_MPU_ENABLE)) {
		return TRUE;
	}
	while (size != 0U) {
		ArmMMPURange range = ArmMMPUSpan(m, addr, privileged);

		if (!(range.rights & access)) {
			return FALSE;
		}
		if (range.end >= end) {
			break;
		}
		size -= (uint32)(range.end - addr);
		addr = (uint32)range.end;
		end = (uint64)addr + size;
	}
	return TRUE;
}

static inline void ArmMMPUDataFault(ArmMStateType *m, uint32 address)
{
	m->mmfar = address;
	m->cfsr |= ARM_M_MMFSR_DACCVIOL | ARM_M_MMFSR_MMARVALID;
}

#endif
