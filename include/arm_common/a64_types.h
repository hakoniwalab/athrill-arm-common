/*
 * Types of the A64 pseudo-code (Armv8-A, AArch64 state).
 */
#ifndef ARM_COMMON_A64_TYPES_H
#define ARM_COMMON_A64_TYPES_H

#include "std_types.h"
#include "std_errno.h"

/* PSTATE.N, Z, C, V */
typedef struct {
	uint8 n;
	uint8 z;
	uint8 c;
	uint8 v;
} A64FlagsType;

/* A SIMD&FP register: bits 63:0 and 127:64 */
typedef struct {
	uint64 part[2];
} A64VectorType;

/* ShiftType: the encoding of the shift field */
typedef enum {
	A64ShiftType_LSL = 0,
	A64ShiftType_LSR = 1,
	A64ShiftType_ASR = 2,
	A64ShiftType_ROR = 3,
} A64ShiftType;

/* ExtendType: the encoding of the option field */
typedef enum {
	A64ExtendType_UXTB = 0,
	A64ExtendType_UXTH = 1,
	A64ExtendType_UXTW = 2,
	A64ExtendType_UXTX = 3,
	A64ExtendType_SXTB = 4,
	A64ExtendType_SXTH = 5,
	A64ExtendType_SXTW = 6,
	A64ExtendType_SXTX = 7,
} A64ExtendType;

/* How an instruction accesses memory (the pseudo-code's access descriptor) */
typedef enum {
	A64AccessType_NORMAL = 0,	/* LDR, STR and the like */
	A64AccessType_UNPRIV,		/* LDTR, STTR: as EL0 */
	A64AccessType_ORDERED,		/* LDAR, STLR: aligned */
	A64AccessType_EXCLUSIVE,	/* LDXR, STXR and their ordered forms: aligned */
} A64AccessType;

typedef enum {
	A64MemAtomic_CAS,
	A64MemAtomic_SWP,
	A64MemAtomic_ADD,
	A64MemAtomic_CLR,
	A64MemAtomic_EOR,
	A64MemAtomic_SET,
	A64MemAtomic_SMAX,
	A64MemAtomic_SMIN,
	A64MemAtomic_UMAX,
	A64MemAtomic_UMIN,
} A64MemAtomicOp;

/* PSTATE without NZCV */
typedef struct {
	uint8 el;	/* 0 to 2 */
	uint8 sp;	/* 0: SP_EL0, 1: the exception level's own stack pointer */
	uint8 daif;	/* the masks: D = 8, A = 4, I = 2, F = 1 */
	uint8 ss;	/* software step */
	union {
		struct {
			uint8 il;	/* Illegal Execution state */
			uint8 mode;	/* 0: AArch64, otherwise AArch32 M[4:0] */
		};
		uint16 il_or_aarch32;
	};
	uint8 thumb;
	uint8 it;
	uint8 q;
	uint8 ge : 4;
	uint8 big_endian : 1;
} A64PstateType;

/*
 * An instruction that takes an exception returns this instead of STD_E_OK.
 * The core is in the state of the handler's first instruction then, its
 * address given to A64BranchTo().
 */
#define A64_E_EXCEPTION 8U	/* after the core's STD_E_ values */

#define A64_REG_ZR 31U		/* register number 31: XZR, or SP where the instruction says so */
#define A64_REG_LR 30U

#endif /* ARM_COMMON_A64_TYPES_H */
