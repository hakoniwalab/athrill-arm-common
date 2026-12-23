/*
 * Pseudo-code of the A64 data-processing instructions (integer).
 *
 * The input structures hold the operands after the encoding's decode
 * pseudo-code: register numbers, datasize (32 or 64) and immediates. An
 * instruction whose 32-bit form allows fewer values checks them here
 * (UNDEFINED: STD_E_DECODE).
 */
#ifndef ARM_COMMON_A64_PSEUDO_DP_H
#define ARM_COMMON_A64_PSEUDO_DP_H

#include "a64_profile.h"

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 imm12;
	uint32 sh;		/* 1: imm12 is shifted left by 12 */
	std_bool sub_op;
	std_bool setflags;
} a64_addsub_imm_input_type;

/*
 * ADD, ADDS, SUB, SUBS (immediate)
 *     case sh of
 *         when '0' imm = ZeroExtend(imm12, datasize);
 *         when '1' imm = ZeroExtend(imm12:Zeros(12), datasize);
 *     operand1 = if n == 31 then SP[]<datasize-1:0> else X[n, datasize];
 *     operand2 = imm;
 *     if sub_op then operand2 = NOT(operand2); carry_in = '1'; else carry_in = '0';
 *     (result, nzcv) = AddWithCarry(operand1, operand2, carry_in);
 *     if setflags then PSTATE.<N,Z,C,V> = nzcv;
 *     if d == 31 && !setflags then SP[] = ZeroExtend(result, 64); else X[d, datasize] = result;
 */
static inline Std_ReturnType a64_pseudo_addsub_imm(TargetCoreType *core, const a64_addsub_imm_input_type *in)
{
	uint64 operand1 = A64XSP(core, in->n, in->datasize);
	uint64 operand2 = (uint64)in->imm12 << (12U * in->sh);
	uint8 carry_in = 0U;
	A64FlagsType flags;
	uint64 result;

	if (in->sub_op) {
		operand2 = ~operand2 & A64Ones(in->datasize);
		carry_in = 1U;
	}
	result = A64AddWithCarry(in->datasize, operand1, operand2, carry_in, &flags);
	if (in->setflags) {
		A64FlagsWrite(core, flags);
		A64XZRWrite(core, in->d, in->datasize, result);
	}
	else {
		A64XSPWrite(core, in->d, in->datasize, result);
	}
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 m;
	A64ShiftType shift_type;
	uint32 shift_amount;	/* imm6 */
	std_bool sub_op;
	std_bool setflags;
} a64_addsub_shift_input_type;

/*
 * ADD, ADDS, SUB, SUBS (shifted register)
 *     if shift == '11' then UNDEFINED;
 *     if sf == '0' && imm6<5> == '1' then UNDEFINED;
 *     operand1 = X[n, datasize];
 *     operand2 = ShiftReg(m, shift_type, shift_amount, datasize);
 *     if sub_op then operand2 = NOT(operand2); carry_in = '1'; else carry_in = '0';
 *     (result, nzcv) = AddWithCarry(operand1, operand2, carry_in);
 *     if setflags then PSTATE.<N,Z,C,V> = nzcv;
 *     X[d, datasize] = result;
 */
static inline Std_ReturnType a64_pseudo_addsub_shift(TargetCoreType *core, const a64_addsub_shift_input_type *in)
{
	uint64 operand1;
	uint64 operand2;
	uint8 carry_in = 0U;
	A64FlagsType flags;
	uint64 result;

	if ((in->shift_type == A64ShiftType_ROR) || (in->shift_amount >= in->datasize)) {
		return STD_E_DECODE;
	}
	operand1 = A64XZR(core, in->n, in->datasize);
	operand2 = A64ShiftReg(in->datasize, A64XZR(core, in->m, in->datasize), in->shift_type, in->shift_amount);
	if (in->sub_op) {
		operand2 = ~operand2 & A64Ones(in->datasize);
		carry_in = 1U;
	}
	result = A64AddWithCarry(in->datasize, operand1, operand2, carry_in, &flags);
	if (in->setflags) {
		A64FlagsWrite(core, flags);
	}
	A64XZRWrite(core, in->d, in->datasize, result);
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 m;
	A64ExtendType extend_type;
	uint32 shift;		/* imm3 */
	std_bool sub_op;
	std_bool setflags;
} a64_addsub_ext_input_type;

/*
 * ADD, ADDS, SUB, SUBS (extended register)
 *     if shift > 4 then UNDEFINED;
 *     operand1 = if n == 31 then SP[]<datasize-1:0> else X[n, datasize];
 *     operand2 = ExtendReg(m, extend_type, shift, datasize);
 *     if sub_op then operand2 = NOT(operand2); carry_in = '1'; else carry_in = '0';
 *     (result, nzcv) = AddWithCarry(operand1, operand2, carry_in);
 *     if setflags then PSTATE.<N,Z,C,V> = nzcv;
 *     if d == 31 && !setflags then SP[] = ZeroExtend(result, 64); else X[d, datasize] = result;
 */
static inline Std_ReturnType a64_pseudo_addsub_ext(TargetCoreType *core, const a64_addsub_ext_input_type *in)
{
	uint64 operand1;
	uint64 operand2;
	uint8 carry_in = 0U;
	A64FlagsType flags;
	uint64 result;

	if (in->shift > 4U) {
		return STD_E_DECODE;
	}
	operand1 = A64XSP(core, in->n, in->datasize);
	operand2 = A64ExtendReg(in->datasize, A64XZR(core, in->m, in->datasize), in->extend_type, in->shift);
	if (in->sub_op) {
		operand2 = ~operand2 & A64Ones(in->datasize);
		carry_in = 1U;
	}
	result = A64AddWithCarry(in->datasize, operand1, operand2, carry_in, &flags);
	if (in->setflags) {
		A64FlagsWrite(core, flags);
		A64XZRWrite(core, in->d, in->datasize, result);
	}
	else {
		A64XSPWrite(core, in->d, in->datasize, result);
	}
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 m;
	std_bool sub_op;
	std_bool setflags;
} a64_addsub_carry_input_type;

/*
 * ADC, ADCS, SBC, SBCS
 *     operand1 = X[n, datasize]; operand2 = X[m, datasize];
 *     if sub_op then operand2 = NOT(operand2);
 *     (result, nzcv) = AddWithCarry(operand1, operand2, PSTATE.C);
 *     if setflags then PSTATE.<N,Z,C,V> = nzcv;
 *     X[d, datasize] = result;
 */
static inline Std_ReturnType a64_pseudo_addsub_carry(TargetCoreType *core, const a64_addsub_carry_input_type *in)
{
	uint64 operand1 = A64XZR(core, in->n, in->datasize);
	uint64 operand2 = A64XZR(core, in->m, in->datasize);
	A64FlagsType flags = A64Flags(core);
	uint64 result;

	if (in->sub_op) {
		operand2 = ~operand2 & A64Ones(in->datasize);
	}
	result = A64AddWithCarry(in->datasize, operand1, operand2, flags.c, &flags);
	if (in->setflags) {
		A64FlagsWrite(core, flags);
	}
	A64XZRWrite(core, in->d, in->datasize, result);
	return STD_E_OK;
}

typedef enum {
	A64LogicalOp_AND = 0,
	A64LogicalOp_ORR,
	A64LogicalOp_EOR,
} A64LogicalOp;

static inline uint64 A64Logical(A64LogicalOp op, uint64 operand1, uint64 operand2)
{
	if (op == A64LogicalOp_AND) {
		return operand1 & operand2;
	}
	if (op == A64LogicalOp_ORR) {
		return operand1 | operand2;
	}
	return operand1 ^ operand2;
}

/* PSTATE.<N,Z,C,V> = result<datasize-1>:IsZeroBit(result):'00' */
static inline void A64LogicalFlagsWrite(TargetCoreType *core, uint64 result, uint32 datasize)
{
	A64FlagsType flags;

	flags.n = (uint8)((result >> (datasize - 1U)) & 1U);
	flags.z = (uint8)(result == 0U);
	flags.c = 0U;
	flags.v = 0U;
	A64FlagsWrite(core, flags);
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 immN;
	uint32 imms;
	uint32 immr;
	A64LogicalOp op;
	std_bool setflags;
} a64_logical_imm_input_type;

/*
 * AND, ANDS, ORR, EOR (immediate)
 *     if sf == '0' && N != '0' then UNDEFINED;
 *     (imm, -) = DecodeBitMasks(N, imms, immr, TRUE, datasize);
 *     result = X[n, datasize] op imm;
 *     if setflags then PSTATE.<N,Z,C,V> = result<datasize-1>:IsZeroBit(result):'00';
 *     if d == 31 && !setflags then SP[] = ZeroExtend(result, 64); else X[d, datasize] = result;
 */
static inline Std_ReturnType a64_pseudo_logical_imm(TargetCoreType *core, const a64_logical_imm_input_type *in)
{
	uint64 imm;
	uint64 tmask;
	uint64 result;

	if (!A64DecodeBitMasks(in->immN, in->imms, in->immr, TRUE, &imm, &tmask)) {
		return STD_E_DECODE;
	}
	result = A64Logical(in->op, A64XZR(core, in->n, in->datasize), imm & A64Ones(in->datasize));
	if (in->setflags) {
		A64LogicalFlagsWrite(core, result, in->datasize);
		A64XZRWrite(core, in->d, in->datasize, result);
	}
	else {
		A64XSPWrite(core, in->d, in->datasize, result);
	}
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 m;
	A64ShiftType shift_type;
	uint32 shift_amount;	/* imm6 */
	A64LogicalOp op;
	std_bool invert;
	std_bool setflags;
} a64_logical_shift_input_type;

/*
 * AND, ANDS, BIC, BICS, ORR, ORN, EOR, EON (shifted register)
 *     if sf == '0' && imm6<5> == '1' then UNDEFINED;
 *     operand2 = ShiftReg(m, shift_type, shift_amount, datasize);
 *     if invert then operand2 = NOT(operand2);
 *     result = X[n, datasize] op operand2;
 *     if setflags then PSTATE.<N,Z,C,V> = result<datasize-1>:IsZeroBit(result):'00';
 *     X[d, datasize] = result;
 */
static inline Std_ReturnType a64_pseudo_logical_shift(TargetCoreType *core, const a64_logical_shift_input_type *in)
{
	uint64 operand2;
	uint64 result;

	if (in->shift_amount >= in->datasize) {
		return STD_E_DECODE;
	}
	operand2 = A64ShiftReg(in->datasize, A64XZR(core, in->m, in->datasize), in->shift_type, in->shift_amount);
	if (in->invert) {
		operand2 = ~operand2 & A64Ones(in->datasize);
	}
	result = A64Logical(in->op, A64XZR(core, in->n, in->datasize), operand2);
	if (in->setflags) {
		A64LogicalFlagsWrite(core, result, in->datasize);
	}
	A64XZRWrite(core, in->d, in->datasize, result);
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 imm16;
	uint32 pos;		/* UInt(hw:'0000') */
} a64_movewide_input_type;

/* MOVN: result = Zeros(); result<pos+15:pos> = imm16; X[d, datasize] = NOT(result); */
static inline Std_ReturnType a64_pseudo_movn(TargetCoreType *core, const a64_movewide_input_type *in)
{
	A64XZRWrite(core, in->d, in->datasize, ~((uint64)in->imm16 << in->pos));
	return STD_E_OK;
}

/* MOVZ: result = Zeros(); result<pos+15:pos> = imm16; X[d, datasize] = result; */
static inline Std_ReturnType a64_pseudo_movz(TargetCoreType *core, const a64_movewide_input_type *in)
{
	A64XZRWrite(core, in->d, in->datasize, (uint64)in->imm16 << in->pos);
	return STD_E_OK;
}

/* MOVK: result = X[d, datasize]; result<pos+15:pos> = imm16; X[d, datasize] = result; */
static inline Std_ReturnType a64_pseudo_movk(TargetCoreType *core, const a64_movewide_input_type *in)
{
	uint64 result = A64XZR(core, in->d, in->datasize);

	result &= ~(0xFFFFULL << in->pos);
	result |= (uint64)in->imm16 << in->pos;
	A64XZRWrite(core, in->d, in->datasize, result);
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 immr;
	uint32 imms;
} a64_bitfield_input_type;

/*
 * The part the bitfield moves share
 *     if sf == '1' && N != '1' then UNDEFINED;
 *     if sf == '0' && (N != '0' || immr<5> != '0' || imms<5> != '0') then UNDEFINED;
 *     r = UInt(immr); s = UInt(imms);
 *     (wmask, tmask) = DecodeBitMasks(N, imms, immr, FALSE, datasize);
 *     bot = ROR(src, r) AND wmask;
 * (N is sf in every encoding the decoder gives.)
 */
static inline Std_ReturnType A64BitfieldBegin(const TargetCoreType *core, const a64_bitfield_input_type *in,
	uint64 *src, uint64 *bot, uint64 *wmask, uint64 *tmask)
{
	if ((in->immr >= in->datasize) || (in->imms >= in->datasize)) {
		return STD_E_DECODE;
	}
	(void)A64DecodeBitMasks(in->datasize >> 6U, in->imms, in->immr, FALSE, wmask, tmask);
	*src = A64XZR(core, in->n, in->datasize);
	*bot = A64Ror(in->datasize, *src, in->immr) & *wmask;
	return STD_E_OK;
}

/*
 * SBFM
 *     top = Replicate(src<s>);
 *     X[d, datasize] = (top AND NOT(tmask)) OR (bot AND tmask);
 */
static inline Std_ReturnType a64_pseudo_sbfm(TargetCoreType *core, const a64_bitfield_input_type *in)
{
	uint64 src;
	uint64 bot;
	uint64 wmask;
	uint64 tmask;
	uint64 top = 0U;
	Std_ReturnType err;

	err = A64BitfieldBegin(core, in, &src, &bot, &wmask, &tmask);
	if (err != STD_E_OK) {
		return err;
	}
	if (((src >> in->imms) & 1U) != 0U) {
		top = A64Ones(64U);
	}
	A64XZRWrite(core, in->d, in->datasize, (top & ~tmask) | (bot & tmask));
	return STD_E_OK;
}

/*
 * BFM
 *     dst = X[d, datasize];
 *     bot = (dst AND NOT(wmask)) OR (ROR(src, r) AND wmask);
 *     X[d, datasize] = (dst AND NOT(tmask)) OR (bot AND tmask);
 */
static inline Std_ReturnType a64_pseudo_bfm(TargetCoreType *core, const a64_bitfield_input_type *in)
{
	uint64 dst = A64XZR(core, in->d, in->datasize);
	uint64 src;
	uint64 bot;
	uint64 wmask;
	uint64 tmask;
	Std_ReturnType err;

	err = A64BitfieldBegin(core, in, &src, &bot, &wmask, &tmask);
	if (err != STD_E_OK) {
		return err;
	}
	bot |= dst & ~wmask;
	A64XZRWrite(core, in->d, in->datasize, (dst & ~tmask) | (bot & tmask));
	return STD_E_OK;
}

/* UBFM: X[d, datasize] = bot AND tmask; */
static inline Std_ReturnType a64_pseudo_ubfm(TargetCoreType *core, const a64_bitfield_input_type *in)
{
	uint64 src;
	uint64 bot;
	uint64 wmask;
	uint64 tmask;
	Std_ReturnType err;

	err = A64BitfieldBegin(core, in, &src, &bot, &wmask, &tmask);
	if (err != STD_E_OK) {
		return err;
	}
	A64XZRWrite(core, in->d, in->datasize, bot & tmask);
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 m;
	uint32 lsb;		/* imms */
} a64_extract_input_type;

/*
 * EXTR
 *     if sf == '0' && imms<5> == '1' then UNDEFINED;
 *     concat = X[n, datasize]:X[m, datasize];
 *     X[d, datasize] = concat<lsb+datasize-1:lsb>;
 */
static inline Std_ReturnType a64_pseudo_extr(TargetCoreType *core, const a64_extract_input_type *in)
{
	uint64 high = A64XZR(core, in->n, in->datasize);
	uint64 result = A64XZR(core, in->m, in->datasize);

	if (in->lsb >= in->datasize) {
		return STD_E_DECODE;
	}
	if (in->lsb != 0U) {
		result = (result >> in->lsb) | (high << (in->datasize - in->lsb));
	}
	A64XZRWrite(core, in->d, in->datasize, result);
	return STD_E_OK;
}

typedef struct {
	uint32 d;
	uint64 imm;		/* sign-extended; for ADRP a multiple of 4096 */
} a64_adr_input_type;

/* ADR: X[d, 64] = PC64[] + imm; */
static inline Std_ReturnType a64_pseudo_adr(TargetCoreType *core, const a64_adr_input_type *in)
{
	A64XZRWrite(core, in->d, 64U, A64PC(core) + in->imm);
	return STD_E_OK;
}

/* ADRP: base = PC64[]; base<11:0> = Zeros(12); X[d, 64] = base + imm; */
static inline Std_ReturnType a64_pseudo_adrp(TargetCoreType *core, const a64_adr_input_type *in)
{
	A64XZRWrite(core, in->d, 64U, (A64PC(core) & ~0xFFFULL) + in->imm);
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
} a64_unary_input_type;

/* RBIT: X[d, datasize] = BitReverse(X[n, datasize]); */
static inline Std_ReturnType a64_pseudo_rbit(TargetCoreType *core, const a64_unary_input_type *in)
{
	A64XZRWrite(core, in->d, in->datasize, A64BitReverse(in->datasize, A64XZR(core, in->n, in->datasize)));
	return STD_E_OK;
}

/* REV16: the bytes reversed in each halfword */
static inline Std_ReturnType a64_pseudo_rev16(TargetCoreType *core, const a64_unary_input_type *in)
{
	A64XZRWrite(core, in->d, in->datasize, A64ReverseBytes(in->datasize, A64XZR(core, in->n, in->datasize), 2U));
	return STD_E_OK;
}

/* REV32: the bytes reversed in each word */
static inline Std_ReturnType a64_pseudo_rev32(TargetCoreType *core, const a64_unary_input_type *in)
{
	A64XZRWrite(core, in->d, in->datasize, A64ReverseBytes(in->datasize, A64XZR(core, in->n, in->datasize), 4U));
	return STD_E_OK;
}

/* REV: all the bytes reversed */
static inline Std_ReturnType a64_pseudo_rev(TargetCoreType *core, const a64_unary_input_type *in)
{
	A64XZRWrite(core, in->d, in->datasize,
		A64ReverseBytes(in->datasize, A64XZR(core, in->n, in->datasize), in->datasize / 8U));
	return STD_E_OK;
}

/* CLZ: X[d, datasize] = CountLeadingZeroBits(X[n, datasize]); */
static inline Std_ReturnType a64_pseudo_clz(TargetCoreType *core, const a64_unary_input_type *in)
{
	A64XZRWrite(core, in->d, in->datasize, A64CountLeadingZeroBits(in->datasize, A64XZR(core, in->n, in->datasize)));
	return STD_E_OK;
}

/* CLS: X[d, datasize] = CountLeadingSignBits(X[n, datasize]); */
static inline Std_ReturnType a64_pseudo_cls(TargetCoreType *core, const a64_unary_input_type *in)
{
	A64XZRWrite(core, in->d, in->datasize, A64CountLeadingSignBits(in->datasize, A64XZR(core, in->n, in->datasize)));
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 m;
} a64_binary_input_type;

/*
 * UDIV
 *     if IsZero(operand2) then result = 0;
 *     else result = RoundTowardsZero(UInt(operand1) / UInt(operand2));
 */
static inline Std_ReturnType a64_pseudo_udiv(TargetCoreType *core, const a64_binary_input_type *in)
{
	uint64 operand1 = A64XZR(core, in->n, in->datasize);
	uint64 operand2 = A64XZR(core, in->m, in->datasize);
	uint64 result = 0U;

	if (operand2 != 0U) {
		result = operand1 / operand2;
	}
	A64XZRWrite(core, in->d, in->datasize, result);
	return STD_E_OK;
}

/*
 * SDIV
 *     if IsZero(operand2) then result = 0;
 *     else result = RoundTowardsZero(SInt(operand1) / SInt(operand2));
 * The quotient of the magnitudes, negated when the signs differ: the most
 * negative value by -1 gives itself, without the host's overflow.
 */
static inline Std_ReturnType a64_pseudo_sdiv(TargetCoreType *core, const a64_binary_input_type *in)
{
	uint64 operand1 = A64SignExtend(A64XZR(core, in->n, in->datasize), in->datasize, 64U);
	uint64 operand2 = A64SignExtend(A64XZR(core, in->m, in->datasize), in->datasize, 64U);
	std_bool negative = (((operand1 ^ operand2) >> 63U) != 0U);
	uint64 result = 0U;

	if ((operand1 >> 63U) != 0U) {
		operand1 = 0U - operand1;
	}
	if ((operand2 >> 63U) != 0U) {
		operand2 = 0U - operand2;
	}
	if (operand2 != 0U) {
		result = operand1 / operand2;
	}
	if (negative) {
		result = 0U - result;
	}
	A64XZRWrite(core, in->d, in->datasize, result);
	return STD_E_OK;
}

/*
 * LSLV, LSRV, ASRV, RORV
 *     operand2 = X[m, datasize];
 *     X[d, datasize] = ShiftReg(n, shift_type, UInt(operand2) MOD datasize, datasize);
 */
static inline Std_ReturnType a64_pseudo_shiftv(TargetCoreType *core, const a64_binary_input_type *in, A64ShiftType shift_type)
{
	uint32 amount = (uint32)(A64XZR(core, in->m, in->datasize) & (in->datasize - 1U));
	uint64 operand1 = A64XZR(core, in->n, in->datasize);

	A64XZRWrite(core, in->d, in->datasize, A64ShiftReg(in->datasize, operand1, shift_type, amount));
	return STD_E_OK;
}

static inline Std_ReturnType a64_pseudo_lslv(TargetCoreType *core, const a64_binary_input_type *in)
{
	return a64_pseudo_shiftv(core, in, A64ShiftType_LSL);
}

static inline Std_ReturnType a64_pseudo_lsrv(TargetCoreType *core, const a64_binary_input_type *in)
{
	return a64_pseudo_shiftv(core, in, A64ShiftType_LSR);
}

static inline Std_ReturnType a64_pseudo_asrv(TargetCoreType *core, const a64_binary_input_type *in)
{
	return a64_pseudo_shiftv(core, in, A64ShiftType_ASR);
}

static inline Std_ReturnType a64_pseudo_rorv(TargetCoreType *core, const a64_binary_input_type *in)
{
	return a64_pseudo_shiftv(core, in, A64ShiftType_ROR);
}

/* SMULH: X[d, 64] = (SInt(X[n, 64]) * SInt(X[m, 64]))<127:64>; */
static inline Std_ReturnType a64_pseudo_smulh(TargetCoreType *core, const a64_binary_input_type *in)
{
	A64XZRWrite(core, in->d, 64U, A64MultiplyHighSigned(A64XZR(core, in->n, 64U), A64XZR(core, in->m, 64U)));
	return STD_E_OK;
}

/* UMULH: X[d, 64] = (UInt(X[n, 64]) * UInt(X[m, 64]))<127:64>; */
static inline Std_ReturnType a64_pseudo_umulh(TargetCoreType *core, const a64_binary_input_type *in)
{
	A64XZRWrite(core, in->d, 64U, A64MultiplyHighUnsigned(A64XZR(core, in->n, 64U), A64XZR(core, in->m, 64U)));
	return STD_E_OK;
}

typedef struct {
	uint32 d;
	uint32 n;		/* the accumulator, 32 bits */
	uint32 m;
	uint32 size;		/* bytes of X[m] */
	std_bool crc32c;
} a64_crc32_input_type;

/*
 * CRC32B, CRC32H, CRC32W, CRC32X, CRC32CB, CRC32CH, CRC32CW, CRC32CX
 *     poly = if crc32c then 0x1EDC6F41 else 0x04C11DB7;
 *     tempacc = BitReverse(acc):Zeros(size); tempval = BitReverse(val):Zeros(32);
 *     X[d, 32] = BitReverse(Poly32Mod2(tempacc EOR tempval, poly));
 */
static inline Std_ReturnType a64_pseudo_crc32(TargetCoreType *core, const a64_crc32_input_type *in)
{
	uint32 accumulator = (uint32)A64XZR(core, in->n, 32U);
	uint64 value = A64XZR(core, in->m, 64U);
	uint32 reversed_polynomial = 0xEDB88320U;

	if (in->crc32c) {
		reversed_polynomial = 0x82F63B78U;
	}
	A64XZRWrite(core, in->d, 32U, A64Crc32(accumulator, value, in->size, reversed_polynomial));
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 m;
	uint32 a;
	std_bool sub_op;
} a64_madd_input_type;

/* MADD, MSUB: X[d, datasize] = X[a] +/- (X[n] * X[m]), the low datasize bits */
static inline Std_ReturnType a64_pseudo_madd(TargetCoreType *core, const a64_madd_input_type *in)
{
	uint64 product = A64XZR(core, in->n, in->datasize) * A64XZR(core, in->m, in->datasize);
	uint64 result = A64XZR(core, in->a, in->datasize);

	if (in->sub_op) {
		result -= product;
	}
	else {
		result += product;
	}
	A64XZRWrite(core, in->d, in->datasize, result);
	return STD_E_OK;
}

typedef struct {
	uint32 d;
	uint32 n;
	uint32 m;
	uint32 a;
	std_bool sub_op;
	std_bool is_unsigned;
} a64_maddl_input_type;

/* SMADDL, SMSUBL, UMADDL, UMSUBL: X[d, 64] = X[a, 64] +/- (Int(X[n, 32]) * Int(X[m, 32])) */
static inline Std_ReturnType a64_pseudo_maddl(TargetCoreType *core, const a64_maddl_input_type *in)
{
	uint64 operand1 = A64XZR(core, in->n, 32U);
	uint64 operand2 = A64XZR(core, in->m, 32U);
	uint64 result = A64XZR(core, in->a, 64U);

	if (!in->is_unsigned) {
		operand1 = A64SignExtend(operand1, 32U, 64U);
		operand2 = A64SignExtend(operand2, 32U, 64U);
	}
	if (in->sub_op) {
		result -= operand1 * operand2;
	}
	else {
		result += operand1 * operand2;
	}
	A64XZRWrite(core, in->d, 64U, result);
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 d;
	uint32 n;
	uint32 m;
	uint32 cond;
	std_bool else_inv;
	std_bool else_inc;
} a64_condsel_input_type;

/*
 * CSEL, CSINC, CSINV, CSNEG
 *     if ConditionHolds(cond) then result = X[n, datasize];
 *     else
 *         result = X[m, datasize];
 *         if else_inv then result = NOT(result);
 *         if else_inc then result = result + 1;
 *     X[d, datasize] = result;
 */
static inline Std_ReturnType a64_pseudo_condsel(TargetCoreType *core, const a64_condsel_input_type *in)
{
	A64FlagsType flags = A64Flags(core);
	uint64 result;

	if (A64ConditionHolds(in->cond, &flags)) {
		result = A64XZR(core, in->n, in->datasize);
	}
	else {
		result = A64XZR(core, in->m, in->datasize);
		if (in->else_inv) {
			result = ~result;
		}
		if (in->else_inc) {
			result += 1U;
		}
	}
	A64XZRWrite(core, in->d, in->datasize, result);
	return STD_E_OK;
}

typedef struct {
	uint32 datasize;
	uint32 n;
	uint64 operand2;	/* X[m, datasize] or the 5-bit immediate */
	uint32 cond;
	uint32 nzcv;		/* the flags when the condition fails */
	std_bool sub_op;
} a64_condcmp_input_type;

/*
 * CCMN, CCMP (register and immediate)
 *     if ConditionHolds(cond) then
 *         if sub_op then operand2 = NOT(operand2); carry_in = '1'; else carry_in = '0';
 *         (-, flags) = AddWithCarry(operand1, operand2, carry_in);
 *     PSTATE.<N,Z,C,V> = flags;
 */
static inline Std_ReturnType a64_pseudo_condcmp(TargetCoreType *core, const a64_condcmp_input_type *in)
{
	A64FlagsType flags = A64Flags(core);
	uint64 operand2 = in->operand2;
	uint8 carry_in = 0U;

	if (A64ConditionHolds(in->cond, &flags)) {
		if (in->sub_op) {
			operand2 = ~operand2 & A64Ones(in->datasize);
			carry_in = 1U;
		}
		(void)A64AddWithCarry(in->datasize, A64XZR(core, in->n, in->datasize), operand2, carry_in, &flags);
	}
	else {
		flags.n = (uint8)((in->nzcv >> 3U) & 1U);
		flags.z = (uint8)((in->nzcv >> 2U) & 1U);
		flags.c = (uint8)((in->nzcv >> 1U) & 1U);
		flags.v = (uint8)(in->nzcv & 1U);
	}
	A64FlagsWrite(core, flags);
	return STD_E_OK;
}

#endif /* ARM_COMMON_A64_PSEUDO_DP_H */
