/*
 * Pseudo-code of the A64 load and store instructions (general registers).
 *
 * Constrained unpredictable cases (write-back to a register that is also
 * loaded or stored, a pair loaded into one register, a status register that
 * is also the data or the base) run through the pseudo-code as it stands.
 */
#ifndef ARM_COMMON_A64_PSEUDO_LS_H
#define ARM_COMMON_A64_PSEUDO_LS_H

#include "a64_profile.h"

typedef enum {
	A64Index_OFFSET = 0,	/* [Xn, #offset]: no write-back */
	A64Index_PRE,		/* [Xn, #offset]! */
	A64Index_POST,		/* [Xn], #offset */
} A64IndexType;

/*
 * The base register of an access
 *     if n == 31 then CheckSPAlignment(); address = SP[]; else address = X[n, 64];
 */
static inline Std_ReturnType A64LoadStoreBase(TargetCoreType *core, uint32 n, uint64 *address)
{
	Std_ReturnType err;

	if (n == A64_REG_ZR) {
		err = A64CheckSPAlignment(core);
		if (err != STD_E_OK) {
			return err;
		}
	}
	*address = A64XSP(core, n, 64U);
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;	/* 8, 16, 32 or 64: the memory access */
	uint32 regsize;		/* 32 or 64: the register a load writes */
	std_bool is_signed;	/* a load sign-extends to regsize */
	uint32 t;
	uint32 n;
	uint64 offset;		/* sign-extended */
	A64IndexType index;
	A64AccessType access;
} a64_ls_imm_input_type;

/*
 * Loads with an immediate offset (LDR, LDRB, LDRH, LDRSB, LDRSH, LDRSW in
 * their unsigned-offset, pre- and post-indexed forms, LDUR..., LDTR...)
 *     if !postindex then address = address + offset;
 *     data = Mem[address, datasize DIV 8, accdesc];
 *     X[t, regsize] = if signed then SignExtend(data, regsize) else ZeroExtend(data, regsize);
 *     if wback then
 *         if postindex then address = address + offset;
 *         if n == 31 then SP[] = address; else X[n, 64] = address;
 */
static inline Std_ReturnType a64_pseudo_ldr_imm(TargetCoreType *core, const a64_ls_imm_input_type *in)
{
	uint64 base;
	uint64 address;
	uint64 data;
	Std_ReturnType err;

	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	address = base;
	if (in->index != A64Index_POST) {
		address = base + in->offset;
	}
	err = A64MemRead(core, address, in->datasize / 8U, in->access, &data);
	if (err != STD_E_OK) {
		return err;
	}
	if (in->is_signed) {
		data = A64SignExtend(data, in->datasize, in->regsize);
	}
	A64XZRWrite(core, in->t, in->regsize, data);
	if (in->index != A64Index_OFFSET) {
		A64XSPWrite(core, in->n, 64U, base + in->offset);
	}
	return STD_E_OK;
}

/*
 * Stores with an immediate offset (STR, STRB, STRH, STUR..., STTR...)
 *     if !postindex then address = address + offset;
 *     Mem[address, datasize DIV 8, accdesc] = X[t, datasize];
 *     if wback then ... as the loads
 */
static inline Std_ReturnType a64_pseudo_str_imm(TargetCoreType *core, const a64_ls_imm_input_type *in)
{
	uint64 base;
	uint64 address;
	Std_ReturnType err;

	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	address = base;
	if (in->index != A64Index_POST) {
		address = base + in->offset;
	}
	err = A64MemWrite(core, address, in->datasize / 8U, in->access, A64XZR(core, in->t, in->datasize));
	if (err != STD_E_OK) {
		return err;
	}
	if (in->index != A64Index_OFFSET) {
		A64XSPWrite(core, in->n, 64U, base + in->offset);
	}
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 regsize;
	std_bool is_signed;
	uint32 t;
	uint32 n;
	uint32 m;
	A64ExtendType extend_type;	/* option */
	uint32 shift;			/* if S == '1' then scale else 0 */
} a64_ls_reg_input_type;

/*
 * The address of the register-offset forms
 *     if option<1> == '0' then UNDEFINED;    // sub-word index
 *     offset = ExtendReg(m, extend_type, shift, 64);
 *     address = base + offset;
 */
static inline Std_ReturnType A64LoadStoreRegisterAddress(TargetCoreType *core, const a64_ls_reg_input_type *in,
	uint64 *address)
{
	uint64 base;
	Std_ReturnType err;

	if (((uint32)in->extend_type & 2U) == 0U) {
		return STD_E_DECODE;
	}
	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	*address = base + A64ExtendReg(64U, A64XZR(core, in->m, 64U), in->extend_type, in->shift);
	return STD_E_OK;
}

/* Loads with a register offset: X[t, regsize] = Extend(Mem[address, datasize DIV 8, accdesc]); */
static inline Std_ReturnType a64_pseudo_ldr_reg(TargetCoreType *core, const a64_ls_reg_input_type *in)
{
	uint64 address;
	uint64 data;
	Std_ReturnType err;

	err = A64LoadStoreRegisterAddress(core, in, &address);
	if (err != STD_E_OK) {
		return err;
	}
	err = A64MemRead(core, address, in->datasize / 8U, A64AccessType_NORMAL, &data);
	if (err != STD_E_OK) {
		return err;
	}
	if (in->is_signed) {
		data = A64SignExtend(data, in->datasize, in->regsize);
	}
	A64XZRWrite(core, in->t, in->regsize, data);
	return STD_E_OK;
}

/* Stores with a register offset: Mem[address, datasize DIV 8, accdesc] = X[t, datasize]; */
static inline Std_ReturnType a64_pseudo_str_reg(TargetCoreType *core, const a64_ls_reg_input_type *in)
{
	uint64 address;
	Std_ReturnType err;

	err = A64LoadStoreRegisterAddress(core, in, &address);
	if (err != STD_E_OK) {
		return err;
	}
	return A64MemWrite(core, address, in->datasize / 8U, A64AccessType_NORMAL, A64XZR(core, in->t, in->datasize));
}

/*
 * PRFM (register): a hint; only its UNDEFINED case has an effect
 *     if option<1> == '0' then UNDEFINED;
 */
static inline Std_ReturnType a64_pseudo_prfm_reg(TargetCoreType *core, const a64_ls_reg_input_type *in)
{
	(void)core;
	if (((uint32)in->extend_type & 2U) == 0U) {
		return STD_E_DECODE;
	}
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;	/* 32 or 64 */
	std_bool is_signed;	/* LDRSW: to 64 bits */
	uint32 t;
	uint64 offset;
} a64_ls_lit_input_type;

/*
 * LDR, LDRSW (literal)
 *     address = PC64[] + offset;
 *     data = Mem[address, size, accdesc];
 *     X[t, size * 8] = data, or for LDRSW X[t, 64] = SignExtend(data, 64);
 */
static inline Std_ReturnType a64_pseudo_ldr_lit(TargetCoreType *core, const a64_ls_lit_input_type *in)
{
	uint64 data;
	Std_ReturnType err;

	err = A64MemRead(core, A64PC(core) + in->offset, in->datasize / 8U, A64AccessType_NORMAL, &data);
	if (err != STD_E_OK) {
		return err;
	}
	if (in->is_signed) {
		data = A64SignExtend(data, in->datasize, 64U);
	}
	A64XZRWrite(core, in->t, 64U, data);
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;	/* 32 or 64: each register's access */
	std_bool is_signed;	/* LDPSW */
	uint32 t;
	uint32 t2;
	uint32 n;
	uint64 offset;		/* sign-extended and scaled */
	A64IndexType index;
} a64_ls_pair_input_type;

/*
 * LDP, LDNP, LDPSW
 *     if !postindex then address = address + offset;
 *     data1 = Mem[address, dbytes, accdesc];
 *     data2 = Mem[address+dbytes, dbytes, accdesc];
 *     X[t] = data1; X[t2] = data2;    // LDPSW: SignExtend(data, 64)
 *     if wback then ... as the single loads
 */
static inline Std_ReturnType a64_pseudo_ldp(TargetCoreType *core, const a64_ls_pair_input_type *in)
{
	uint32 dbytes = in->datasize / 8U;
	uint64 base;
	uint64 address;
	uint64 data1;
	uint64 data2;
	Std_ReturnType err;

	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	address = base;
	if (in->index != A64Index_POST) {
		address = base + in->offset;
	}
	err = A64MemRead(core, address, dbytes, A64AccessType_NORMAL, &data1);
	if (err != STD_E_OK) {
		return err;
	}
	err = A64MemRead(core, address + dbytes, dbytes, A64AccessType_NORMAL, &data2);
	if (err != STD_E_OK) {
		return err;
	}
	if (in->is_signed) {
		data1 = A64SignExtend(data1, in->datasize, 64U);
		data2 = A64SignExtend(data2, in->datasize, 64U);
	}
	A64XZRWrite(core, in->t, 64U, data1);
	A64XZRWrite(core, in->t2, 64U, data2);
	if (in->index != A64Index_OFFSET) {
		A64XSPWrite(core, in->n, 64U, base + in->offset);
	}
	return STD_E_OK;
}

/*
 * STP, STNP
 *     if !postindex then address = address + offset;
 *     Mem[address, dbytes, accdesc] = X[t]; Mem[address+dbytes, dbytes, accdesc] = X[t2];
 *     if wback then ... as the single loads
 */
static inline Std_ReturnType a64_pseudo_stp(TargetCoreType *core, const a64_ls_pair_input_type *in)
{
	uint32 dbytes = in->datasize / 8U;
	uint64 base;
	uint64 address;
	Std_ReturnType err;

	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	address = base;
	if (in->index != A64Index_POST) {
		address = base + in->offset;
	}
	err = A64MemWrite(core, address, dbytes, A64AccessType_NORMAL, A64XZR(core, in->t, in->datasize));
	if (err != STD_E_OK) {
		return err;
	}
	err = A64MemWrite(core, address + dbytes, dbytes, A64AccessType_NORMAL, A64XZR(core, in->t2, in->datasize));
	if (err != STD_E_OK) {
		return err;
	}
	if (in->index != A64Index_OFFSET) {
		A64XSPWrite(core, in->n, 64U, base + in->offset);
	}
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;	/* 8, 16, 32 or 64: each register's access */
	std_bool pair;
	uint32 s;		/* the status register of a store */
	uint32 t;
	uint32 t2;		/* of a pair */
	uint32 n;
} a64_ls_exclusive_input_type;

/*
 * LDXR, LDXRB, LDXRH, LDXP and LDAXR, LDAXRB, LDAXRH, LDAXP
 *     AArch64.SetExclusiveMonitors(address, dbytes);
 *     data = Mem[address, dbytes, accdesc];
 *     X[t] = data; for a pair X[t] and X[t2] from its low and high half
 * The ordered forms differ only in the order other observers see.
 */
static inline Std_ReturnType a64_pseudo_ldxr(TargetCoreType *core, const a64_ls_exclusive_input_type *in)
{
	uint32 elements = in->pair ? 2U : 1U;
	uint32 bytes = in->datasize / 8U;
	uint64 address;
	uint64 data;
	uint64 data2 = 0U;
	Std_ReturnType err;

	err = A64LoadStoreBase(core, in->n, &address);
	if (err != STD_E_OK) {
		return err;
	}
	if ((address & ((elements * bytes) - 1U)) != 0U) {
		/* The whole access is aligned: the first element's check would let a pair pass. */
		return A64AlignmentFault(core, address, FALSE);
	}
	err = A64MemRead(core, address, bytes, A64AccessType_EXCLUSIVE, &data);
	if (err != STD_E_OK) {
		return err;
	}
	if (in->pair) {
		err = A64MemRead(core, address + bytes, bytes, A64AccessType_EXCLUSIVE, &data2);
		if (err != STD_E_OK) {
			return err;
		}
		A64XZRWrite(core, in->t2, 64U, data2);
	}
	A64SetExclusiveMonitors(core, address, elements * bytes);
	A64XZRWrite(core, in->t, 64U, data);
	return STD_E_OK;
}

/*
 * STXR, STXRB, STXRH, STXP and STLXR, STLXRB, STLXRH, STLXP
 *     status = '1';
 *     if AArch64.ExclusiveMonitorsPass(address, dbytes, accdesc) then
 *         Mem[address, dbytes, accdesc] = data;
 *         status = ExclusiveMonitorsStatus();
 *     X[s, 32] = ZeroExtend(status, 32);
 */
static inline Std_ReturnType a64_pseudo_stxr(TargetCoreType *core, const a64_ls_exclusive_input_type *in)
{
	uint32 elements = in->pair ? 2U : 1U;
	uint32 bytes = in->datasize / 8U;
	uint64 address;
	uint32 status = 1U;
	Std_ReturnType err;

	err = A64LoadStoreBase(core, in->n, &address);
	if (err != STD_E_OK) {
		return err;
	}
	if ((address & ((elements * bytes) - 1U)) != 0U) {
		return A64AlignmentFault(core, address, TRUE);
	}
	if (A64ExclusiveMonitorsPass(core, address, elements * bytes)) {
		err = A64MemWrite(core, address, bytes, A64AccessType_EXCLUSIVE, A64XZR(core, in->t, in->datasize));
		if (err != STD_E_OK) {
			return err;
		}
		if (in->pair) {
			err = A64MemWrite(core, address + bytes, bytes, A64AccessType_EXCLUSIVE,
				A64XZR(core, in->t2, in->datasize));
			if (err != STD_E_OK) {
				return err;
			}
		}
		status = 0U;
	}
	A64XZRWrite(core, in->s, 32U, status);
	return STD_E_OK;
}

/* CLREX: ClearExclusiveLocal(ProcessorID()); */
static inline Std_ReturnType a64_pseudo_clrex(TargetCoreType *core)
{
	A64ClearExclusiveLocal(core);
	return STD_E_OK;
}

#endif /* ARM_COMMON_A64_PSEUDO_LS_H */
