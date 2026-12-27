/*
 * The A64 profile of the tests: registers, 64 bytes of memory at address
 * TEST_MEMORY, and switches that make an operation fail.
 */
#ifndef TEST_A64_TARGET_PROFILE_H
#define TEST_A64_TARGET_PROFILE_H

#include "arm_common/a64_types.h"
#include "a64_sysreg.h"

#define TEST_MEMORY 0x1000U
#define TEST_MEMORY_SIZE 64U

typedef struct {
	uint64 x[31];
	A64VectorType v[32];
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
	A64PstateType pstate;
	uint64 sysreg[A64_SYSREG_NUM];
	std_bool system_fails;		/* A64SystemRead() and A64SystemWrite() */
	std_bool event;
	uint32 events_sent;	/* by SEV */
	uint32 event_waits;	/* of WFE */
	uint32 interrupt_lines;
	std_bool waiting;		/* A64WaitForInterrupt() */
	uint64 counter;			/* the system counter */
	std_bool last_fault_write;
	struct {
		uint64 address;
		uint64 value;
	} descriptors[4];		/* the translation tables; an address that is not here fails */
} TargetCoreType;

static inline uint64 A64X(const TargetCoreType *core, uint32 n)
{
	return core->x[n];
}

static inline void A64XWrite(TargetCoreType *core, uint32 n, uint64 value)
{
	core->x[n] = value;
}

static inline A64VectorType A64V(const TargetCoreType *core, uint32 n)
{
	return core->v[n];
}

static inline void A64VWrite(TargetCoreType *core, uint32 n, A64VectorType value)
{
	core->v[n] = value;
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

static inline Std_ReturnType A64AlignmentFault(TargetCoreType *core, uint64 address, std_bool write)
{
	(void)address;
	core->last_fault_write = write;
	return STD_E_INVALID;
}

static inline Std_ReturnType A64PhysicalRead64(TargetCoreType *core, uint64 address, uint64 *value)
{
	uint32 i;

	for (i = 0U; i < 4U; i++) {
		if (core->descriptors[i].address == address) {
			*value = core->descriptors[i].value;
			return STD_E_OK;
		}
	}
	return STD_E_SEGV;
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

static inline std_bool A64AArch32EL0(const TargetCoreType *core)
{
	(void)core;
	return FALSE;
}

static inline uint32 A64InstructionLength(const TargetCoreType *core)
{
	(void)core;
	return 4U;
}

static inline A64PstateType A64PSTATE(const TargetCoreType *core)
{
	return core->pstate;
}

static inline void A64PSTATEWrite(TargetCoreType *core, A64PstateType pstate)
{
	core->pstate = pstate;
}

static inline uint64 A64SysReg(const TargetCoreType *core, uint32 id)
{
	return core->sysreg[id];
}

static inline void A64SysRegWrite(TargetCoreType *core, uint32 id, uint64 value)
{
	core->sysreg[id] = value;
}

static inline Std_ReturnType A64SystemRead(TargetCoreType *core, uint32 id, uint64 *value)
{
	if (core->system_fails) {
		return STD_E_EXEC;
	}
	*value = core->sysreg[id];
	return STD_E_OK;
}

static inline Std_ReturnType A64SystemWrite(TargetCoreType *core, uint32 id, uint64 value)
{
	if (core->system_fails) {
		return STD_E_EXEC;
	}
	core->sysreg[id] = value;
	return STD_E_OK;
}

static inline std_bool A64EventRegister(const TargetCoreType *core)
{
	return core->event;
}

static inline void A64EventRegisterWrite(TargetCoreType *core, std_bool set)
{
	core->event = set;
}

static inline void A64SendEvent(TargetCoreType *core)
{
	core->event = TRUE;
	core->events_sent++;
}

static inline void A64WaitForEvent(TargetCoreType *core)
{
	core->event_waits++;
}

static inline uint32 A64InterruptLines(const TargetCoreType *core)
{
	return core->interrupt_lines;
}

static inline void A64WaitForInterrupt(TargetCoreType *core)
{
	core->waiting = TRUE;
}

static inline uint64 A64PhysicalCounter(const TargetCoreType *core)
{
	return core->counter;
}

#endif
