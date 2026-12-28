#ifndef ARM_COMMON_ARM_V5_CP15_H
#define ARM_COMMON_ARM_V5_CP15_H

#include "arm_v5_state.h"

typedef enum {
	ARM_V5_CP15_OK, ARM_V5_CP15_UNDEFINED, ARM_V5_CP15_WAIT, ARM_V5_CP15_PID,
	ARM_V5_CP15_INVALIDATE
} ArmV5Cp15Action;

typedef struct {
	uint32 crm;
	uint32 opcode;
	uint32 rd;
	bool read;
} ArmV5Cp15Transfer;

static inline ArmV5Cp15Action arm_v5_cp15_control(uint32 *reg, uint32 value)
{
	if (*reg == value) {
		return ARM_V5_CP15_OK;
	}
	*reg = value;
	return ARM_V5_CP15_INVALIDATE;
}

static inline ArmV5Cp15Action arm_v5_cp15_cache(ArmV5Cp15Transfer transfer, uint32 *value)
{
	if (transfer.read) {
		if (transfer.rd == 15U && transfer.opcode == 3U &&
			(transfer.crm == 10U || transfer.crm == 14U)) {
			*value = ARM_APSR_Z;
			return ARM_V5_CP15_OK;
		}
		return ARM_V5_CP15_UNDEFINED;
	}
	if (transfer.crm == 0U && transfer.opcode == 4U) {
		return ARM_V5_CP15_WAIT;
	}
	return ARM_V5_CP15_OK;
}

static inline ArmV5Cp15Action arm_v5_cp15(ArmV5State *state, uint32 insn, uint32 *value)
{
	ArmV5Cp15Transfer transfer = {
		.crm = insn & 15U,
		.opcode = (insn >> 5U) & 7U,
		.rd = (insn >> 12U) & 15U,
		.read = (insn >> 20U) & 1U
	};
	uint32 crn = (insn >> 16U) & 15U;
	uint32 *reg = NULL;

	if ((state->cpsr & ARM_MODE_MASK) == ARM_USR || (insn >> 28U) == 15U ||
		(insn & 0x0fe00f10U) != 0x0e000f10U || (!transfer.read && transfer.rd == 15U)) {
		return ARM_V5_CP15_UNDEFINED;
	}
	if (crn == 7U) {
		return arm_v5_cp15_cache(transfer, value);
	}
	if (crn == 8U && !transfer.read && transfer.crm >= 5U && transfer.crm <= 7U &&
		transfer.opcode <= 1U) {
		return ARM_V5_CP15_INVALIDATE;
	}
	if (transfer.crm != 0U || transfer.opcode > 1U) {
		return ARM_V5_CP15_UNDEFINED;
	}
	if (crn == 0U && transfer.read) {
		*value = transfer.opcode ? 0x01dd20d2U : 0x41069265U;
		return ARM_V5_CP15_OK;
	}
	if (crn == 5U) {
		reg = transfer.opcode ? &state->instruction_status : &state->data_status;
		*value &= 0xffU;
	}
	else if (crn == 9U || crn == 10U) {
		reg = crn == 9U ? &state->cache_lockdown[transfer.opcode] :
			&state->tlb_lockdown[transfer.opcode];
	}
	else if (transfer.opcode == 0U) {
		switch (crn) {
		case 1:
			reg = &state->sctlr;
			if (!transfer.read) {
				return arm_v5_cp15_control(reg, SCTLR_RESET | (*value & SCTLR_WRITABLE));
			}
			break;
		case 2:
			reg = &state->ttbr;
			*value &= 0xffffc000U;
			break;
		case 3:
			reg = &state->dacr;
			if (!transfer.read) {
				return arm_v5_cp15_control(reg, *value);
			}
			break;
		case 6:
			reg = &state->far;
			break;
		case 13:
			reg = &state->pid;
			*value &= 0xfe000000U;
			if (!transfer.read && *value) {
				state->pid = *value;
				return ARM_V5_CP15_PID;
			}
			break;
		}
	}
	if (reg == NULL) {
		return ARM_V5_CP15_UNDEFINED;
	}
	if (transfer.read) {
		*value = *reg;
	}
	else {
		*reg = *value;
	}
	return ARM_V5_CP15_OK;
}

#endif
