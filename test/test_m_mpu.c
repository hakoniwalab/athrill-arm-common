/* PMSAv7 register, permission and exception checks. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "arm_common/arm_m_scs.h"

static TargetCoreType core;
static ArmMSysTickType st;
static ArmMScsConfigType cfg;
static ArmMStateType *m = &core.m;

static void reset(uint32 count)
{
	test_core_init(&core, TestProfile_M, 0x8000100U);
	ArmMReset(m, 16U, 4U, TRUE);
	ArmMMPUReset(m, count);
	m->vtor = TEST_MEM_BASE;
	core.r[13] = TEST_MEM_BASE + 256U;
	core.mem[12] = 0x31U;
	core.mem[16] = 0x41U;
	m->enabled[4] = 1U;
}

static void write_reg(uint32 offset, uint32 value)
{
	ArmMScsWrite(&core, m, &st, &cfg, offset, 4U, value);
}

static uint32 read_reg(uint32 offset)
{
	return ArmMScsRead(m, &st, &cfg, offset, 4U);
}

static void registers(void)
{
	reset(8U);
	assert(read_reg(0xD90U) == 0x800U);
	assert(read_reg(0xD94U) == 0U && read_reg(0xD98U) == 0U);
	write_reg(0xD90U, 0U);
	assert(read_reg(0xD90U) == 0x800U);
	write_reg(0xD94U, ~0U);
	assert(read_reg(0xD94U) == 7U);
	write_reg(0xD9CU, 0x20000035U);
	assert(read_reg(0xD98U) == 5U && read_reg(0xD9CU) == 0x20000025U);
	write_reg(0xDA0U, ~0U);
	assert(read_reg(0xDA0U) == 0x173FFF3FU);
	write_reg(0xD98U, 4U);
	for (uint32 i = 1U; i <= 3U; i++) {
		write_reg(0xD9CU + i * 8U, 0x8000000U + i * 32U);
		write_reg(0xDA0U + i * 8U, 0x3000009U + i * 2U);
		assert(read_reg(0xD98U) == 4U);
	}
	for (uint32 i = 1U; i <= 3U; i++) {
		write_reg(0xD98U, i + 4U);
		assert(read_reg(0xD9CU) == 0x8000004U + i * 33U);
		assert(read_reg(0xDA0U) == 0x3000009U + i * 2U);
	}
	write_reg(0xD98U, 8U);
	write_reg(0xDA0U, 1U);
	assert(read_reg(0xDA0U) == 0U);
	reset(16U);
	assert(read_reg(0xD90U) == 0x1000U && read_reg(0xD94U) == 0U);
	write_reg(0xD98U, 7U);
	assert(read_reg(0xDA0U) == 0U && read_reg(0xD9CU) == 7U);
	write_reg(0xDB4U, 0x2000001FU);
	assert(read_reg(0xD98U) == 15U && read_reg(0xD9CU) == 0x2000000FU);
}

static void regions(void)
{
	reset(8U);
	write_reg(0xD94U, 1U);
	write_reg(0xD9CU, 0x20000010U);
	write_reg(0xDA0U, 0x03000013U);
	write_reg(0xD9CU, 0x20000217U);
	write_reg(0xDA0U, 0x0100020FU);
	assert(!ArmMMPUAllows(m, 0x20000200U, 1U, FALSE, 1U));
	assert(ArmMMPUAllows(m, 0x20000220U, 1U, FALSE, 1U));
	assert(!ArmMMPUAllows(m, 0x20000240U, 1U, FALSE, 1U));
	assert(ArmMMPUAllows(m, 0x200001FFU, 1U, FALSE, 1U));
	assert(!ArmMMPUAllows(m, 0x200001FFU, 4U, FALSE, 1U));
	assert(!ArmMMPUAllows(m, 0x2000023FU, 2U, FALSE, 2U));
	assert(ArmMMPUAllows(m, 0x200001FFU, 4U, TRUE, 2U));
	assert(!ArmMMPUAllows(m, 0x200003FFU, 2U, TRUE, 1U));
	ArmMMPURange span = ArmMMPUWindow(m, 0x20000220U, FALSE);
	assert(span.start == 0x20000220U && span.end == 0x20000240U);
	write_reg(0xDA0U, 0x0100FF0DU);
	assert(!ArmMMPUAllows(m, 0x20000220U, 1U, FALSE, 1U));
	write_reg(0xDA0U, 0x0100FF0CU);
	assert(ArmMMPUAllows(m, 0x20000220U, 1U, FALSE, 1U));
	write_reg(0xDA0U, 0x01000007U);
	assert(ArmMMPUAllows(m, 0x20000220U, 1U, FALSE, 1U));
}

static void permissions(void)
{
	const uint32 expected[2][8] = {{0, 0, 5, 7, 0, 0, 5, 5}, {0, 7, 7, 7, 0, 5, 5, 5}};

	reset(8U);
	write_reg(0xD94U, 1U);
	for (uint32 priv = 0; priv <= 1; priv++) {
		for (uint32 ap = 0; ap < 8; ap++) {
			write_reg(0xDA0U, (ap << 24) | 0x3FU);
			assert(ArmMMPUSpan(m, 0xFFFFFFFCU, priv).rights == (expected[priv][ap] & 3U));
			assert(ArmMMPUSpan(m, 0x08000000U, priv).rights == expected[priv][ap]);
			write_reg(0xDA0U, (ap << 24) | 0x1000003FU);
			assert(ArmMMPUSpan(m, 0x08000000U, priv).rights == (expected[priv][ap] & 3U));
		}
	}
}

static void background(void)
{
	reset(8U);
	write_reg(0xD94U, 1U);
	assert(!ArmMMPUAllows(m, 0x20000000U, 1U, TRUE, 1U));
	write_reg(0xD94U, 5U);
	assert(!ArmMMPUAllows(m, 0x20000000U, 1U, FALSE, 1U));
	const uint32 exec[8] = {7, 7, 3, 7, 7, 3, 3, 3};
	for (uint32 i = 0; i < 8; i++) {
		assert(ArmMMPUSpan(m, i << 29, TRUE).rights == exec[i]);
	}
	write_reg(0xDA0U, 0x3FU);
	assert(ArmMMPUAllows(m, 0xE0000000U, 1U, FALSE, 2U));
	assert(ArmMMPUAllows(m, 0xE00FFFFFU, 1U, FALSE, 1U));
	assert(!ArmMMPUAllows(m, 0xE00FFFFFU, 2U, TRUE, 1U));
	assert(!ArmMMPUAllows(m, 0xE0000000U, 1U, TRUE, 4U));
	for (uint32 i = 2U; i <= 4U; i++) {
		m->active[i] = 1U;
		assert(ArmMMPUAllows(m, 0U, 4U, TRUE, 1U) == (i != 4U));
		m->active[i] = 0U;
	}
	m->faultmask = 1U;
	assert(ArmMMPUAllows(m, 0U, 4U, TRUE, 1U));
	write_reg(0xD94U, 3U);
	assert(!ArmMMPUAllows(m, 0U, 4U, TRUE, 1U));
	m->faultmask = 0U;
	m->active[3] = 1U;
	assert(!ArmMMPUAllows(m, 0U, 4U, TRUE, 1U));
}

static void faults(void)
{
	reset(8U);
	write_reg(0xD94U, 1U);
	write_reg(0xD9CU, 0x200000E0U);
	write_reg(0xDA0U, 0x01000009U);
	assert(!ArmMMPUAllows(m, 0x200000E0U, 4U, FALSE, 1U));
	assert(ArmMMPUAllows(m, 0x200000E0U, 4U, TRUE, 1U));
	ArmMMPUDataFault(m, 0x20000402U);
	assert(read_reg(0xD28U) == 0x82U && read_reg(0xD34U) == 0x20000402U);
	assert(ArmMTakeSynchronous(&core, 4U, 0x8000100U) == STD_E_OK);
	assert(m->ipsr == 4U && core.next_pc == 0x40U);
	assert(core.mem[248] == 0U && core.mem[249] == 1U && core.mem[251] == 8U);
	write_reg(0xD28U, 0x82U);
	assert(read_reg(0xD28U) == 0U);
	reset(8U);
	write_reg(0xD34U, 0x1234U);
	assert(ArmMInstructionFault(&core, 0x8000100U) == STD_E_OK);
	assert(read_reg(0xD28U) == 1U && read_reg(0xD34U) == 0x1234U);
	for (uint32 enabled = 0; enabled <= 1; enabled++) {
		reset(8U);
		m->enabled[4] = enabled;
		m->primask = enabled;
		assert(ArmMInstructionFault(&core, 0x8000100U) == STD_E_OK);
		assert(m->ipsr == 3U && m->hfsr == 0x40000000U);
	}
	reset(8U);
	write_reg(0xD94U, 1U);
	m->priority[11] = 0x80U;
	assert(ArmMExceptionEntry(&core, 11U, 0x8000100U) == STD_E_OK);
	assert(m->ipsr == 4U && m->cfsr == 0x10U && core.r[13] == TEST_MEM_BASE + 224U);
	reset(8U);
	assert(ArmMExceptionEntry(&core, 11U, 0x8000100U) == STD_E_OK);
	write_reg(0xD94U, 1U);
	assert(ArmMExceptionReturn(&core, 0xFFFFFFF9U) == STD_E_OK);
	assert(m->ipsr == 4U && m->cfsr == 8U && core.r[13] == TEST_MEM_BASE + 224U);
	reset(8U);
	m->fpccr |= 3U;
	m->fpcar = TEST_MEM_BASE + 128U;
	write_reg(0xD94U, 5U);
	assert(ArmMExecuteFPCheck(&core) == STD_E_PERM && m->cfsr == 0x20U);
}

static uint32 random_word(void)
{
	static uint32 seed = 7919U;

	seed = seed * 1664525U + 1013904223U;
	return seed;
}

/* Independent, byte at a time. Walk upwards and replace the previous match. */
static uint32 reference(uint32 addr, bool priv)
{
	bool ppb = addr >= 0xE0000000U && addr <= 0xE00FFFFFU;
	bool enabled = (m->mpu_ctrl & 1U) && ((m->mpu_ctrl & 2U) ||
		(!m->faultmask && !m->active[2] && !m->active[3]));
	uint32 rights = 0U;

	if (!enabled || ppb || (priv && (m->mpu_ctrl & 4U))) {
		rights = (addr < 0x40000000U || (addr >= 0x60000000U && addr < 0xA0000000U)) ? 7U : 3U;
	}
	if (enabled && !ppb) {
		for (uint32 n = 0; n < m->mpu_regions; n++) {
			uint32 attr = m->mpu_rasr[n];
			uint64 length = 2ULL << ((attr / 2U) % 32U);
			uint64 base = m->mpu_rbar[n] / length * length;
			if (!(attr & 1U) || length < 32U || addr < base || addr >= base + length) {
				continue;
			}
			uint32 eighth = (uint32)((addr - base) * 8U / length);
			if (length >= 256U && ((attr >> (8U + eighth)) & 1U)) {
				continue;
			}
			const uint32 table[8] = {0, 0x30, 0x31, 0x33, 0, 0x10, 0x11, 0x11};
			rights = (table[(attr >> 24) % 8U] >> (priv ? 4U : 0U)) & 3U;
			if (rights && !(attr & 0x10000000U) && addr < 0xE0000000U) {
				rights |= 4U;
			}
		}
	}
	return rights;
}

static void random_settings(void)
{
	for (uint32 run = 0; run < 1000U; run++) {
		reset(run % 2U ? 8U : 16U);
		m->mpu_ctrl = (random_word() >> 16) & 7U;
		m->faultmask = (random_word() >> 30) == 0U;
		m->active[2] = (random_word() >> 30) == 0U;
		for (uint32 n = 0; n < m->mpu_regions; n++) {
			m->mpu_rbar[n] = random_word() & ~31U;
			m->mpu_rasr[n] = random_word() & 0x173FFF3FU;
		}
		for (uint32 i = 0; i < 64U; i++) {
			uint32 addr = random_word();
			if (i < m->mpu_regions) {
				addr = m->mpu_rbar[i] + (addr % 9U) - 4U;
			}
			bool priv = (random_word() >> 31) != 0U;
			uint32 size = 1U + (random_word() % 8U);
			ArmMMPURange range = ArmMMPUWindow(m, addr, priv);
			assert(range.start <= addr && addr < range.end);
			assert(range.rights == reference(addr, priv));
			assert(range.rights == reference((uint32)range.start, priv));
			assert(range.rights == reference((uint32)(range.end - 1U), priv));
			assert(!range.start || reference((uint32)(range.start - 1U), priv) != range.rights);
			assert(range.end == (1ULL << 32) || reference((uint32)range.end, priv) != range.rights);
			uint32 rights = 7U;
			for (uint32 j = 0; j < size; j++) {
				rights &= reference(addr + j, priv);
			}
			for (uint32 op = 1U; op <= 4U; op <<= 1) {
				bool expected = !(m->mpu_ctrl & 1U) || (rights & op);
				assert(ArmMMPUAllows(m, addr, size, priv, op) == expected);
			}
		}
	}
}

int main(void)
{
	registers();
	regions();
	permissions();
	background();
	faults();
	random_settings();
	puts("PMSAv7 checks passed");
	return 0;
}
