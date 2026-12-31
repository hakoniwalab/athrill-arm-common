/* A64 atomic instructions (FEAT_LSE). The cores run in one thread. */
#ifndef ARM_COMMON_A64_PSEUDO_ATOMIC_H
#define ARM_COMMON_A64_PSEUDO_ATOMIC_H

#include "a64_pseudo_ls.h"

typedef struct {
	uint32 datasize;	/* bits per register */
	A64MemAtomicOp op;
	std_bool pair;
	uint32 s;
	uint32 t;
	uint32 n;
} a64_atomic_input_type;

/* CASP puts the first register in the low half of the access. */
static inline void a64_atomic_operand(const TargetCoreType *core, uint32 reg, uint32 bits, std_bool pair, uint64 value[2])
{
	value[0] = A64XZR(core, reg, bits);
	value[1] = 0U;
	if (pair) {
		uint64 high = A64XZR(core, reg + 1U, bits);

		if (bits == 32U) {
			value[0] |= high << 32U;
		}
		else {
			value[1] = high;
		}
	}
}

/* Read all inputs before writing the result: the registers may coincide. */
static inline Std_ReturnType a64_pseudo_atomic(TargetCoreType *core, const a64_atomic_input_type *in)
{
	uint32 bits = in->datasize;
	uint32 size = (in->pair ? 2U : 1U) * (bits / 8U);
	uint32 result = in->t;
	uint64 address;
	uint64 operand[2];
	uint64 expected[2] = { 0U, 0U };
	uint64 old[2];
	Std_ReturnType err;

	if (in->pair && (((in->s | in->t) & 1U) != 0U)) {
		return STD_E_DECODE;
	}
	err = A64LoadStoreBase(core, in->n, &address);
	if (err != STD_E_OK) {
		return err;
	}
	if (in->op == A64MemAtomic_CAS) {
		a64_atomic_operand(core, in->s, bits, in->pair, expected);
		a64_atomic_operand(core, in->t, bits, in->pair, operand);
		result = in->s;
	}
	else {
		a64_atomic_operand(core, in->s, bits, FALSE, operand);
	}
	err = A64MemAtomic(core, address, size, in->op, operand, expected, old);
	if (err != STD_E_OK) {
		return err;
	}
	A64XZRWrite(core, result, bits, old[0]);
	if (in->pair) {
		A64XZRWrite(core, result + 1U, bits, (bits == 32U) ? (old[0] >> 32U) : old[1]);
	}
	return STD_E_OK;
}

#endif
