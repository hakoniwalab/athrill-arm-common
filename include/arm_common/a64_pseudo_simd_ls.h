/*
 * Pseudo-code of the A64 loads and stores of the SIMD&FP registers: single
 * registers, pairs, and the structures of LD1 to LD4 and ST1 to ST4. The
 * constrained unpredictable cases run through it, as in a64_pseudo_ls.h.
 */
#ifndef ARM_COMMON_A64_PSEUDO_SIMD_LS_H
#define ARM_COMMON_A64_PSEUDO_SIMD_LS_H

#include "a64_pseudo_fp.h"
#include "a64_pseudo_ls.h"

/* V[t, datasize] = Mem[address, datasize DIV 8]; 8 to 128 bits, the rest zero */
static inline Std_ReturnType A64VectorLoad(TargetCoreType *core, uint64 address, uint32 datasize, A64VectorType *value)
{
	Std_ReturnType err;

	*value = A64VectorZero();
	if (datasize != 128U) {
		return A64MemRead(core, address, datasize / 8U, A64AccessType_NORMAL, &value->part[0]);
	}
	err = A64MemRead(core, address, 8U, A64AccessType_NORMAL, &value->part[0]);
	if (err != STD_E_OK) {
		return err;
	}
	return A64MemRead(core, address + 8U, 8U, A64AccessType_NORMAL, &value->part[1]);
}

/* Mem[address, datasize DIV 8] = V[t, datasize]; */
static inline Std_ReturnType A64VectorStore(TargetCoreType *core, uint64 address, uint32 datasize, A64VectorType value)
{
	Std_ReturnType err;

	if (datasize != 128U) {
		return A64MemWrite(core, address, datasize / 8U, A64AccessType_NORMAL, value.part[0] & A64Ones(datasize));
	}
	err = A64MemWrite(core, address, 8U, A64AccessType_NORMAL, value.part[0]);
	if (err != STD_E_OK) {
		return err;
	}
	return A64MemWrite(core, address + 8U, 8U, A64AccessType_NORMAL, value.part[1]);
}

/* One register to or from memory */
static inline Std_ReturnType A64VectorTransfer(TargetCoreType *core, std_bool load, uint64 address, uint32 datasize, uint32 t)
{
	A64VectorType value;
	Std_ReturnType err;

	if (!load) {
		return A64VectorStore(core, address, datasize, A64V(core, t));
	}
	err = A64VectorLoad(core, address, datasize, &value);
	if (err != STD_E_OK) {
		return err;
	}
	A64VWrite(core, t, value);
	return STD_E_OK;
}

typedef struct {
	std_bool load;
	uint32 datasize;	/* 8, 16, 32, 64 or 128 */
	uint32 t;
	uint32 n;
	uint64 offset;		/* sign-extended */
	A64IndexType index;
} a64_simd_ls_imm_input_type;

/* LDR, STR, LDUR, STUR (immediate, SIMD&FP), as the general registers' */
static inline Std_ReturnType a64_pseudo_simd_ls_imm(TargetCoreType *core, const a64_simd_ls_imm_input_type *in)
{
	uint64 base;
	uint64 address;
	Std_ReturnType err;

	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	address = (in->index == A64Index_POST) ? base : (base + in->offset);
	err = A64VectorTransfer(core, in->load, address, in->datasize, in->t);
	if (err != STD_E_OK) {
		return err;
	}
	if (in->index != A64Index_OFFSET) {
		A64XSPWrite(core, in->n, 64U, base + in->offset);
	}
	return STD_E_OK;
}

typedef struct {
	std_bool load;
	uint32 datasize;
	uint32 t;
	uint32 n;
	uint32 m;
	A64ExtendType extend_type;
	uint32 shift;
} a64_simd_ls_reg_input_type;

/* LDR, STR (register, SIMD&FP): if option<1> == '0' then UNDEFINED; address = base + ExtendReg(m, extend_type, shift) */
static inline Std_ReturnType a64_pseudo_simd_ls_reg(TargetCoreType *core, const a64_simd_ls_reg_input_type *in)
{
	uint64 base;
	uint64 offset;
	Std_ReturnType err;

	if (((uint32)in->extend_type & 2U) == 0U) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	offset = A64ExtendReg(64U, A64XZR(core, in->m, 64U), in->extend_type, in->shift);
	return A64VectorTransfer(core, in->load, base + offset, in->datasize, in->t);
}

typedef struct {
	uint32 datasize;
	uint32 t;
	uint64 offset;
} a64_simd_ls_lit_input_type;

/* LDR (literal, SIMD&FP): V[t, size * 8] = Mem[PC64[] + offset, size]; */
static inline Std_ReturnType a64_pseudo_simd_ldr_lit(TargetCoreType *core, const a64_simd_ls_lit_input_type *in)
{
	Std_ReturnType err = a64_check_fp_enabled(core);

	if (err != STD_E_OK) {
		return err;
	}
	return A64VectorTransfer(core, TRUE, A64PC(core) + in->offset, in->datasize, in->t);
}

typedef struct {
	std_bool load;
	uint32 datasize;	/* 32, 64 or 128 */
	uint32 t;
	uint32 t2;
	uint32 n;
	uint64 offset;
	A64IndexType index;
} a64_simd_ls_pair_input_type;

/* LDP, LDNP, STP, STNP (SIMD&FP); a load writes its registers when both accesses have passed */
static inline Std_ReturnType a64_pseudo_simd_ls_pair(TargetCoreType *core, const a64_simd_ls_pair_input_type *in)
{
	uint32 dbytes = in->datasize / 8U;
	A64VectorType data1;
	A64VectorType data2;
	uint64 base;
	uint64 address;
	Std_ReturnType err;

	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	address = (in->index == A64Index_POST) ? base : (base + in->offset);
	if (in->load) {
		err = A64VectorLoad(core, address, in->datasize, &data1);
		if (err != STD_E_OK) {
			return err;
		}
		err = A64VectorLoad(core, address + dbytes, in->datasize, &data2);
		if (err != STD_E_OK) {
			return err;
		}
		A64VWrite(core, in->t, data1);
		A64VWrite(core, in->t2, data2);
	}
	else {
		err = A64VectorStore(core, address, in->datasize, A64V(core, in->t));
		if (err != STD_E_OK) {
			return err;
		}
		err = A64VectorStore(core, address + dbytes, in->datasize, A64V(core, in->t2));
		if (err != STD_E_OK) {
			return err;
		}
	}
	if (in->index != A64Index_OFFSET) {
		A64XSPWrite(core, in->n, 64U, base + in->offset);
	}
	return STD_E_OK;
}

static inline uint32 A64StructureRegister(uint32 first, uint32 repeat, uint32 element, uint32 step)
{
	return (first + repeat + element * step) % 32U;
}

/* One element of V[t] to or from memory; the register's other elements stay */
static inline Std_ReturnType A64ElementTransfer(TargetCoreType *core, std_bool load, uint64 address, uint32 t, uint32 e,
	uint32 esize)
{
	A64VectorType value = A64V(core, t);
	uint64 element;
	Std_ReturnType err;

	if (!load) {
		return A64MemWrite(core, address, esize / 8U, A64AccessType_NORMAL, A64Elem(&value, e, esize));
	}
	err = A64MemRead(core, address, esize / 8U, A64AccessType_NORMAL, &element);
	if (err != STD_E_OK) {
		return err;
	}
	A64ElemWrite(&value, e, esize, element);
	A64VWrite(core, t, value);
	return STD_E_OK;
}

/*
 * The write-back of the structures
 *     if m != 31 then offs = X[m, 64];    // else the bytes transferred
 *     address = address + offs;
 */
static inline void A64StructureWriteBack(TargetCoreType *core, uint32 n, uint32 m, uint64 base, uint64 transferred)
{
	uint64 offset = (m == A64_REG_ZR) ? transferred : A64X(core, m);

	A64XSPWrite(core, n, 64U, base + offset);
}

typedef struct {
	std_bool load;
	uint32 repeat;		/* rpt: LD1, ST1 of 1 to 4 registers */
	uint32 selem;		/* the structure's elements: LD2 to LD4, ST2 to ST4 */
	std_bool wback;
	uint32 Q;
	uint32 size;
	uint32 t;
	uint32 n;
	uint32 m;
} a64_simd_ls_multiple_input_type;

/*
 * LD1 to LD4, ST1 to ST4 (multiple structures)
 *     if size:Q == '110' && selem != 1 then UNDEFINED;
 *     for r = 0 to rpt-1
 *         for e = 0 to elements-1
 *             tt = (t + r) MOD 32;
 *             for s = 0 to selem-1
 *                 Elem[V[tt, datasize], e, esize] = Mem[address+offs, ebytes];
 *                 offs = offs + ebytes; tt = (tt + 1) MOD 32;
 * A load of 64 bits clears the upper half of its registers.
 */
static inline Std_ReturnType a64_pseudo_simd_ls_multiple(TargetCoreType *core, const a64_simd_ls_multiple_input_type *in)
{
	uint32 esize = 8U << in->size;
	uint32 elements = (8U << in->Q) >> in->size;
	uint64 offset = 0U;
	uint64 base;
	A64VectorType value;
	uint32 tt;
	uint32 r;
	uint32 e;
	uint32 s;
	Std_ReturnType err;

	if ((in->size == 3U) && (in->Q == 0U) && (in->selem != 1U)) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	for (r = 0U; r < in->repeat; r++) {
		for (e = 0U; e < elements; e++) {
			for (s = 0U; s < in->selem; s++) {
				tt = A64StructureRegister(in->t, r, s, 1U);
				err = A64ElementTransfer(core, in->load, base + offset, tt, e, esize);
				if (err != STD_E_OK) {
					return err;
				}
				if (in->load && (in->Q == 0U)) {
					value = A64V(core, tt);
					value.part[1] = 0U;
					A64VWrite(core, tt, value);
				}
				offset += esize / 8U;
			}
		}
	}
	if (in->wback) {
		A64StructureWriteBack(core, in->n, in->m, base, offset);
	}
	return STD_E_OK;
}

typedef struct {
	std_bool load;
	uint32 selem;
	std_bool wback;
	std_bool reserved;	/* size<0> == '1' of the forms with 16-bit elements */
	uint32 size;
	uint32 index;
	uint32 t;
	uint32 n;
	uint32 m;
} a64_simd_ls_single_input_type;

/*
 * LD1 to LD4, ST1 to ST4 (single structure)
 *     for s = 0 to selem-1
 *         Elem[V[t, 128], index, esize] = Mem[address+offs, ebytes];
 *         offs = offs + ebytes; t = (t + 1) MOD 32;
 */
static inline Std_ReturnType a64_pseudo_simd_ls_single(TargetCoreType *core, const a64_simd_ls_single_input_type *in)
{
	uint32 ebytes = 1U << in->size;
	uint64 base;
	uint32 s;
	Std_ReturnType err;

	if (in->reserved) {
		return STD_E_DECODE;
	}
	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	for (s = 0U; s < in->selem; s++) {
		err = A64ElementTransfer(core, in->load, base + ((uint64)s * ebytes), (in->t + s) % 32U, in->index, 8U * ebytes);
		if (err != STD_E_OK) {
			return err;
		}
	}
	if (in->wback) {
		A64StructureWriteBack(core, in->n, in->m, base, (uint64)in->selem * ebytes);
	}
	return STD_E_OK;
}

typedef struct {
	uint32 selem;
	std_bool wback;
	uint32 Q;
	uint32 size;
	uint32 t;
	uint32 n;
	uint32 m;
} a64_simd_ls_replicate_input_type;

/* LD1R to LD4R: V[t, datasize] = Replicate(Mem[address+offs, ebytes]); for each register */
static inline Std_ReturnType a64_pseudo_simd_ls_replicate(TargetCoreType *core, const a64_simd_ls_replicate_input_type *in)
{
	uint32 ebytes = 1U << in->size;
	A64VectorType value = A64VectorZero();
	uint64 element;
	uint64 base;
	uint32 s;
	Std_ReturnType err;

	err = a64_check_fp_enabled(core);
	if (err != STD_E_OK) {
		return err;
	}
	err = A64LoadStoreBase(core, in->n, &base);
	if (err != STD_E_OK) {
		return err;
	}
	for (s = 0U; s < in->selem; s++) {
		err = A64MemRead(core, base + ((uint64)s * ebytes), ebytes, A64AccessType_NORMAL, &element);
		if (err != STD_E_OK) {
			return err;
		}
		value.part[0] = A64Replicate(element, 8U * ebytes);
		value.part[1] = (in->Q == 1U) ? value.part[0] : 0U;
		A64VWrite(core, (in->t + s) % 32U, value);
	}
	if (in->wback) {
		A64StructureWriteBack(core, in->n, in->m, base, (uint64)in->selem * ebytes);
	}
	return STD_E_OK;
}

#endif /* ARM_COMMON_A64_PSEUDO_SIMD_LS_H */
