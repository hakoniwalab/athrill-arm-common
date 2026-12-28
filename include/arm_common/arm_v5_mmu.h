#ifndef ARM_COMMON_ARM_V5_MMU_H
#define ARM_COMMON_ARM_V5_MMU_H

#include "arm_v5_state.h"

typedef enum {
	ARM_V5_READ, ARM_V5_WRITE, ARM_V5_EXECUTE
} ArmV5Access;

typedef struct {
	uint32 physical;
	uint32 mask;
	uint32 domain;
	uint32 permissions;
} ArmV5Translation;

typedef bool (*ArmV5ReadDescriptor)(void *context, uint32 physical, uint32 *word);

static inline bool arm_v5_permitted(const ArmV5State *state, uint32 ap, bool user, bool write)
{
	switch (ap) {
	case 3:
		return TRUE;
	case 2:
		return !user || !write;
	case 1:
		return !user;
	default: {
		uint32 sr = state->sctlr & (SCTLR_SYSTEM | SCTLR_ROM);

		return !write && (sr == SCTLR_ROM || (!user && sr == SCTLR_SYSTEM));
	}
	}
}

static inline uint32 arm_v5_walk_page(uint32 first, uint32 address, ArmV5ReadDescriptor read,
	void *context, ArmV5Translation *result)
{
	bool fine = (first & 3U) == 3U;
	uint32 table = first & (fine ? 0xfffff000U : 0xfffffc00U);
	uint32 index = (address >> (fine ? 10U : 12U)) & (fine ? 1023U : 255U);
	uint32 second;
	uint32 shift;

	if (!read(context, table + index * 4U, &second)) {
		return 14U;
	}
	switch (second & 3U) {
	case 1:
		result->mask = 0xffffU;
		shift = 4U + ((address >> 13U) & 6U);
		break;
	case 2:
		result->mask = 0xfffU;
		shift = 4U + ((address >> 9U) & 6U);
		break;
	case 3:
		if (!fine) {
			return 7U;
		}
		result->mask = 0x3ffU;
		shift = 4U;
		break;
	default:
		return 7U;
	}
	result->permissions = (second >> shift) & 3U;
	result->physical = (second & ~result->mask) | (address & result->mask);
	return 0;
}

/* A successful walk supplies the AP for this quarter and the size of the
 * original mapping, so invalidation by address can discard its other quarters. */
static inline uint32 arm_v5_walk(const ArmV5State *state, uint32 address,
	ArmV5ReadDescriptor read, void *context, ArmV5Translation *result)
{
	uint32 first;
	uint32 table = state->ttbr + (address >> 20U) * 4U;

	*result = (ArmV5Translation){ .physical = address, .mask = 0xfffffU, .permissions = 3U };
	if (!(state->sctlr & SCTLR_MMU)) {
		return 0;
	}
	if (!read(context, table, &first)) {
		return 12U;
	}
	if (!(first & 3U)) {
		return 5U;
	}
	result->domain = (first >> 5U) & 15U;
	if ((first & 3U) == 2U) {
		result->physical = (first & ~result->mask) | (address & result->mask);
		result->permissions = (first >> 10U) & 3U;
	}
	else {
		uint32 status = arm_v5_walk_page(first, address, read, context, result);

		if (status) {
			return status;
		}
	}
	uint32 domain = (state->dacr >> (2U * result->domain)) & 3U;

	if (domain == 3U) {
		result->permissions = 3U;
	}
	else if (domain != 1U) {
		return result->mask == 0xfffffU ? 9U : 11U;
	}
	return 0;
}

static inline uint32 arm_v5_fault_status(const ArmV5Translation *translation, uint32 status)
{
	return (translation->domain << 4U) | status;
}

#endif
