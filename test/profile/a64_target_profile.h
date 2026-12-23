/*
 * The A64 profile of the tests: registers, 64 bytes of memory at address
 * TEST_MEMORY, and switches that make an operation fail.
 */
#ifndef TEST_A64_TARGET_PROFILE_H
#define TEST_A64_TARGET_PROFILE_H

#include "arm_common/a64_types.h"

#define TEST_MEMORY 0x1000U
#define TEST_MEMORY_SIZE 64U

typedef struct {
	uint64 x[31];
	uint64 sp;
	uint64 pc;
	uint64 next_pc;
	A64FlagsType flags;
	uint8 memory[TEST_MEMORY_SIZE];
	uint32 accesses;		/* made so far */
	uint32 failing_access;		/* the access with this number fails; 0: none */
	A64AccessType last_type;
	std_bool monitor;
	uint32 monitor_size;
} TargetCoreType;

static inline uint64 A64X(const TargetCoreType *core, uint32 n)
{
	return core->x[n];
}

static inline void A64XWrite(TargetCoreType *core, uint32 n, uint64 value)
{
	core->x[n] = value;
}

static inline uint64 A64SP(const TargetCoreType *core)
{
	return core->sp;
}

static inline void A64SPWrite(TargetCoreType *core, uint64 value)
{
	core->sp = value;
}

static inline uint64 A64PC(const TargetCoreType *core)
{
	return core->pc;
}

static inline void A64BranchTo(TargetCoreType *core, uint64 address)
{
	core->next_pc = address;
}

static inline A64FlagsType A64Flags(const TargetCoreType *core)
{
	return core->flags;
}

static inline void A64FlagsWrite(TargetCoreType *core, A64FlagsType flags)
{
	core->flags = flags;
}

static inline Std_ReturnType A64CheckSPAlignment(TargetCoreType *core)
{
	return ((core->sp & 15U) != 0U) ? STD_E_SEGV : STD_E_OK;
}

static inline Std_ReturnType A64AlignmentFault(TargetCoreType *core, uint64 address)
{
	(void)core;
	(void)address;
	return STD_E_INVALID;
}

static inline Std_ReturnType test_access(TargetCoreType *core, uint64 address, uint32 size, A64AccessType type)
{
	core->accesses++;
	core->last_type = type;
	if ((core->accesses == core->failing_access) || (address < TEST_MEMORY)
		|| (address > (TEST_MEMORY + TEST_MEMORY_SIZE - size))) {
		return STD_E_SEGV;
	}
	return STD_E_OK;
}

static inline Std_ReturnType A64MemRead(TargetCoreType *core, uint64 address, uint32 size, A64AccessType type, uint64 *value)
{
	uint32 i;

	if (test_access(core, address, size, type) != STD_E_OK) {
		return STD_E_SEGV;
	}
	*value = 0U;
	for (i = 0U; i < size; i++) {
		*value |= (uint64)core->memory[(address - TEST_MEMORY) + i] << (8U * i);
	}
	return STD_E_OK;
}

static inline Std_ReturnType A64MemWrite(TargetCoreType *core, uint64 address, uint32 size, A64AccessType type, uint64 value)
{
	uint32 i;

	if (test_access(core, address, size, type) != STD_E_OK) {
		return STD_E_SEGV;
	}
	for (i = 0U; i < size; i++) {
		core->memory[(address - TEST_MEMORY) + i] = (uint8)(value >> (8U * i));
	}
	return STD_E_OK;
}

static inline void A64SetExclusiveMonitors(TargetCoreType *core, uint64 address, uint32 size)
{
	(void)address;
	core->monitor = TRUE;
	core->monitor_size = size;
}

static inline std_bool A64ExclusiveMonitorsPass(TargetCoreType *core, uint64 address, uint32 size)
{
	std_bool pass = core->monitor && (core->monitor_size == size);

	(void)address;
	core->monitor = FALSE;
	return pass;
}

static inline void A64ClearExclusiveLocal(TargetCoreType *core)
{
	core->monitor = FALSE;
}

#endif
