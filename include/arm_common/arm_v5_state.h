#ifndef ARM_COMMON_ARM_V5_STATE_H
#define ARM_COMMON_ARM_V5_STATE_H

#include "arm_types.h"
#include "std_errno.h"
#include <string.h>

enum {
	ARM_USR = 0x10, ARM_FIQ = 0x11, ARM_IRQ = 0x12, ARM_SVC = 0x13,
	ARM_ABT = 0x17, ARM_UND = 0x1b, ARM_SYS = 0x1f
};

enum {
	BANK_USER, BANK_FIQ, BANK_IRQ, BANK_SVC, BANK_ABT, BANK_UND, BANK_COUNT
};

#define ARM_MODE_MASK 0x1fU
#define ARM_THUMB 0x20U
#define ARM_MASK_FIQ 0x40U
#define ARM_MASK_IRQ 0x80U
#define ARM_FLAGS 0xf8000000U
#define SCTLR_MMU 1U
#define SCTLR_ALIGNMENT 2U
#define SCTLR_SYSTEM 0x100U
#define SCTLR_ROM 0x200U
#define SCTLR_VECTORS 0x2000U
#define SCTLR_RESET 0x00050078U
#define SCTLR_WRITABLE 0x00007307U

typedef struct {
	uint32 r[16];
	uint32 cpsr;
	uint32 stack_link[BANK_COUNT][2];
	uint32 user_high[5];
	uint32 fiq_high[5];
	uint32 spsr[BANK_COUNT];
	uint32 sctlr;
	uint32 ttbr;
	uint32 dacr;
	uint32 data_status;
	uint32 instruction_status;
	uint32 far;
	uint32 cache_lockdown[2];
	uint32 tlb_lockdown[2];
	uint32 pid;
} ArmV5State;

static inline uint32 arm_v5_bank(uint32 mode)
{
	switch (mode) {
	case ARM_USR:
	case ARM_SYS:
		return BANK_USER;
	case ARM_FIQ:
		return BANK_FIQ;
	case ARM_IRQ:
		return BANK_IRQ;
	case ARM_SVC:
		return BANK_SVC;
	case ARM_ABT:
		return BANK_ABT;
	case ARM_UND:
		return BANK_UND;
	default:
		return BANK_COUNT;
	}
}

static inline Std_ReturnType arm_v5_write_cpsr(ArmV5State *state, uint32 value)
{
	uint32 old = arm_v5_bank(state->cpsr & ARM_MODE_MASK);
	uint32 next = arm_v5_bank(value & ARM_MODE_MASK);

	if (old == BANK_COUNT || next == BANK_COUNT) {
		return STD_E_INVALID;
	}
	if (old != next) {
		memcpy(state->stack_link[old], &state->r[13], sizeof(state->stack_link[old]));
		memcpy(&state->r[13], state->stack_link[next], sizeof(state->stack_link[next]));
		if (old == BANK_FIQ || next == BANK_FIQ) {
			uint32 *save = old == BANK_FIQ ? state->fiq_high : state->user_high;
			uint32 *load = old == BANK_FIQ ? state->user_high : state->fiq_high;

			memcpy(save, &state->r[8], sizeof(state->fiq_high));
			memcpy(&state->r[8], load, sizeof(state->fiq_high));
		}
	}
	state->cpsr = value;
	return STD_E_OK;
}

static inline Std_ReturnType arm_v5_msr(ArmV5State *state, bool saved, uint32 mask, uint32 value)
{
	uint32 mode = state->cpsr & ARM_MODE_MASK;
	uint32 current = arm_v5_bank(mode);
	uint32 fields = (mask & 8U) ? ARM_FLAGS : 0U;

	if ((mask & 1U) && mode != ARM_USR) {
		fields |= saved ? 0xffU : (0xffU & ~ARM_THUMB);
	}
	if (saved) {
		if (current == BANK_USER) {
			return STD_E_INVALID;
		}
		state->spsr[current] = (state->spsr[current] & ~fields) | (value & fields);
		return STD_E_OK;
	}
	return arm_v5_write_cpsr(state, (state->cpsr & ~fields) | (value & fields));
}

typedef enum {
	ARM_V5_UNDEFINED = 4, ARM_V5_SVC = 8, ARM_V5_PREFETCH_ABORT = 12,
	ARM_V5_DATA_ABORT = 16, ARM_V5_IRQ = 24, ARM_V5_FIQ = 28
} ArmV5Exception;

static inline void arm_v5_enter(ArmV5State *state, ArmV5Exception exception)
{
	uint32 mode = ARM_ABT;
	uint32 saved = state->cpsr;
	uint32 link = state->r[15] + (exception == ARM_V5_DATA_ABORT ? 8U : 4U);
	uint32 flags = (saved & (ARM_FLAGS | ARM_MASK_FIQ)) | ARM_MASK_IRQ;

	switch (exception) {
	case ARM_V5_UNDEFINED:
		mode = ARM_UND;
		break;
	case ARM_V5_SVC:
		mode = ARM_SVC;
		break;
	case ARM_V5_IRQ:
		mode = ARM_IRQ;
		break;
	case ARM_V5_FIQ:
		mode = ARM_FIQ;
		flags |= ARM_MASK_FIQ;
		break;
	case ARM_V5_DATA_ABORT:
	case ARM_V5_PREFETCH_ABORT:
		break;
	}
	arm_v5_write_cpsr(state, flags | mode);
	state->spsr[arm_v5_bank(mode)] = saved;
	state->r[14] = link;
	state->r[15] = ((state->sctlr & SCTLR_VECTORS) ? 0xffff0000U : 0U) + exception;
}

#endif
