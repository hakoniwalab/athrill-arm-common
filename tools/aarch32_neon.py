"""Advanced SIMD operands, validation and calls to the shared vector calculations."""
from dataclasses import dataclass

from aarch32_vfp import ROUNDING, register


@dataclass(frozen=True)
class Operation:
    group: str
    op: str
    sizes: tuple = (0, 1, 2)


def operations():
    table = {}

    def add(group, words, sizes=(0, 1, 2)):
        for word in words.split():
            key, _, value = word.partition(":")
            table[group, key] = Operation(group, value or key, sizes)

    add("integer", "ADD SUB QADD QSUB SHL QSHL RSHL QRSHL", (0, 1, 2, 3))
    add("integer", "HADD RHADD HSUB CGT:CMGT CGE:CMGE CEQ:CMEQ TST:CMTST MLA MLS MUL MAX MIN ABD ABA PADD:ADD PMAX:MAX PMIN:MIN")
    add("integer", "QDMULH QRDMULH", (1, 2))
    add("logical", "AND ORR ORN BIC EOR BSL BIT BIF", ())
    add("unary", "ABS NEG CLS CLZ QABS QNEG CGT:CMGT0 CGE:CMGE0 CEQ:CMEQ0 CLE:CMLE0 CLT:CMLT0")
    add("unary", "CNT MVN:NOT", (0,))
    add("reverse", "REV64:64")
    add("reverse", "REV32:32", (0, 1))
    add("reverse", "REV16:16", (0,))
    add("long", "ADDL SUBL ABDL ABAL MLAL MLSL MULL")
    add("long", "QDMLAL QDMLSL QDMULL", (1, 2))
    add("wide", "ADDW SUBW")
    add("high_narrow", "ADDHN SUBHN RADDHN RSUBHN")
    add("pair_long", "PADDL PADAL")
    add("shift_long", "SHLL MOVL")
    add("narrow", "MOVN QMOVN QMOVUN SHRN RSHRN QSHRN QRSHRN QSHRUN QRSHRUN")
    add("shift", "SHR SRA:SHR RSHR:SHR RSRA:SHR SHL QSHL QSHLU SRI SLI", (0, 1, 2, 3))
    add("fp", "ADD SUB MUL ABD MAX MIN MAXNM MINNM PADD:ADD PMAX:MAX PMIN:MIN FMA:MLA FMS:MLS CGT:CMGT CGE:CMGE CEQ:CMEQ ACGE ACGT", (2,))
    add("product", "MLA MLS RECPS RSQRTS", (2,))
    add("fp_unary", "ABS NEG RECPE RSQRTE RINTA:RINT RINTN:RINT RINTP:RINT RINTM:RINT RINTZ:RINT RINTX", (2,))
    add("fp_compare_zero", "CGT:CMGT CGE:CMGE CEQ:CMEQ CLE:CMGE CLT:CMGT", (2,))
    add("fp_integer", "CVT CVTA CVTN CVTP CVTM", (2,))
    add("precision", "CVT", (1,))
    add("permute", "TRN UZP ZIP")
    add("swap", "SWP", ())
    add("extract", "EXT", ())
    add("table", "TBL TBX", ())
    add("imm", "MOV MVN ORR BIC", ())
    add("dup", "DUP")
    add("scalar", "MOV")
    return table


def operation(name, fields):
    op, form, *_ = name[1:].split("_")
    if op.startswith(("LD", "ST")):
        return Operation("memory", op)
    if op == "MOV" and form in ("rs", "sr"):
        return OPS["scalar", op]
    if "imm3" in fields:
        return OPS["imm", op]
    if op.startswith("CVT"):
        return OPS["precision" if form in ("sh", "hs") else "fp_integer", op]
    if "imm6" in fields and ("shift", op) in OPS:
        return OPS["shift", op]
    if "F" in fields and op not in ("RECPE", "RSQRTE"):
        return OPS["integer" if "Vn" in fields else "unary", op]
    if "sz" in fields:
        return OPS["product" if ("product", op) in OPS else "fp", op]
    if op.startswith(("RINT", "RECPE", "RSQRTE")):
        return OPS["fp_unary", op]
    return DEFAULT[op]


def fp_operation(op):
    for group in ("product", "fp_unary", "fp_compare_zero", "fp"):
        if (group, op) in OPS:
            return OPS[group, op]
    raise ValueError(op)


OPS = operations()
DEFAULT = {key: value for (group, key), value in reversed(OPS.items())
           if group not in ("imm", "shift", "scalar", "fp", "product", "fp_unary", "fp_compare_zero",
                            "fp_integer", "precision")}


def width(name):
    # The A32 VRSRA leaf names have bit 6 reversed.
    if name.startswith("VRSRA_A1_"):
        return int(name.endswith("_D"))
    return int(name.endswith("_Q"))


def check(condition):
    return [f"if ({condition}) {{", "\treturn STD_E_DECODE;", "}"]


def access():
    return ["Std_ReturnType err = ArmExecuteFPCheck(core);", "if (err != STD_E_OK) {", "\treturn err;", "}"]


def memory(name, fields):
    op, form, encoding, wb = name.split("_")
    rm = {"nowb": "15U", "posti": "13U", "postr": "Rm"}[wb]
    body = [f"NeonTransfer in = {{ .load = {int(op.startswith('VLD'))}U, .d = {register('D', True)},",
            f"\t.rn = Rn, .rm = {rm}, .count = {op[-1]}U, .size = {('size' if form != '1' else str(int(encoding[1])-1)+'U')} }};",
            *check("Rn == 15U")]
    if form == "m":
        typ = "itype" if "itype" in fields else "(insn >> 8U) & 15U"
        body.append(f"return neon_multiple(core, in, {typ}, align);")
    elif form == "1":
        body.append("return neon_lane(core, in, index_align);")
    else:
        body.append(f"return neon_all(core, in, T, {'a' if 'a' in fields else '0U'});")
    return body


def core_move(name, q):
    read = name.startswith("VMOV_sr")
    body = [f"uint32 d = {register('N' if read else 'D', True)};", *check("Rt == 15U")]
    if name.startswith("VDUP"):
        body.extend(check("(B && E)" + (" || (d & 1U)" if q else "")))
        body.extend(access())
        body.append(f"neon_duplicate(core, d, {q}U, B ? 0U : 2U - E, ArmR(core, Rt));")
    else:
        body.extend(["uint32 code = (opc1 << 2U) | opc2;",
                     "uint32 size = (code & 8U) ? 0U : ((code & 1U) ? 1U : 2U);",
                     "uint32 index = ((code >> size) & (7U >> size));"])
        body.extend(check("(code & 11U) == 2U" + (" || (U && size == 2U)" if read else "")))
        body.extend(access())
        body.append(f"neon_scalar(core, d, Rt, size, index, {int(read)}U, {'U' if read else 'FALSE'});")
    return body + ["return STD_E_OK;"]


def immediate(name, fields, q):
    op = name.split("_")[0][1:]
    code = op + "I" if op in ("MOV", "MVN") else op
    cmode = "cmode" if "cmode" in fields else "14U"
    body = [f"a64_simd_imm_input_type in = {{ .operation = A64ImmediateOp_{code}, .Q = {q}U,",
            f"\t.op = {int(op in ('MVN', 'BIC') or cmode == '14U')}U, .cmode = {cmode},",
            f"\t.imm8 = (i << 7U) | (imm3 << 4U) | imm4, .d = d }};"]
    if op == "MVN" and cmode == "cmode":
        body.extend(check("cmode >= 14U"))
    return body + access() + ["neon_write(core, d, in.Q, A64SimdImm(&in, neon_read(core, d, in.Q)));",
                              "return STD_E_OK;"]


def shift_fields(op, group, fields):
    if "imm3H" in fields:
        return ["uint32 size = A64ShiftSize(imm3H);", "uint32 shift = 0U;"]
    if "imm6" not in fields:
        return ["uint32 shift = 8U << size;"] if group == "shift_long" else []
    value = "(L << 6U) | imm6" if "L" in fields else "imm6"
    lines = [f"uint32 immediate = {value};", "uint32 size = A64ShiftSize(immediate >> 3U);"]
    if group == "shift":
        return lines[:1]
    if group == "shift_long":
        lines.append("uint32 shift = immediate - (8U << size);")
    elif group in ("narrow", "fp_integer"):
        lines.append("uint32 shift = (16U << size) - immediate;")
    return lines


def setup(name, fields, operation, q):
    op, form, *_ = name[1:].split("_")
    group = operation.group
    scalar = (form == "s" and op != "DUP") or (op.startswith(("QD", "QRDMUL")) and form[1] == "2")
    long = group in ("long", "wide", "shift_long") or form == "sh"
    narrow = group in ("high_narrow", "narrow") or form == "hs"
    dq = int(long or q)
    nq = int(group in ("high_narrow", "wide") or q)
    mq = int(narrow or (q and not scalar and group != "dup"))
    body = [f"uint32 d = {register('D', True)};"]
    if "Vn" in fields:
        body.append(f"uint32 n = {register('N', True)};")
    if "Vm" in fields:
        body.append("uint32 m = size == 1U ? (Vm & 7U) : Vm;" if scalar else f"uint32 m = {register('M', True)};")
    body.extend(shift_fields(op, group, fields))
    invalid = [f"({reg} & 1U)" for reg, is_q in (("d", dq), ("n", nq), ("m", mq))
               if is_q and (reg == "d" or "V" + reg in fields)]
    if "Q" in fields:
        invalid.append("Q")
    if ("size" in fields or "imm6" in fields or "imm3H" in fields) and group != "shift":
        if operation.sizes == (2,):
            invalid.append("size != 2U")
        elif operation.sizes == (1,):
            invalid.append("size != 1U")
        elif operation.sizes != (0, 1, 2, 3):
            invalid.append(f"size > {max(operation.sizes)}U")
    if (scalar or operation.sizes == (1, 2)) and "size" in fields:
        invalid.append("size == 0U")
    if "F" in fields and group in ("integer", "unary"):
        invalid.append("F && size != 2U")
    if op in ("UZP", "ZIP") and not q:
        invalid.append("size == 2U")
    if group == "extract" and not q:
        invalid.append("imm4 >= 8U")
    if group == "table":
        invalid.append("n + len >= 32U")
    if group == "dup":
        body.append("uint32 size = A64CopySize(imm4);")
        invalid.append("size > 2U")
    if "imm6" in fields and group == "fp_integer":
        invalid.append("op < 2U")
    if invalid:
        body.extend(check(" || ".join(f"({item})" if " && " in item else item for item in invalid)))
    return body, (dq, nq, mq, scalar)


def inputs(op, form, fields, operation, q, scalar):
    group = operation.group
    code = operation.op
    values = {}
    if q:
        values["Q"] = "1U"
    if "size" in fields or "imm6" in fields or "imm3H" in fields:
        values["size"] = "size"
    if scalar:
        values.update(by_element="TRUE", index="size == 1U ? (M << 1U) | (Vm >> 3U) : M")
    if "U" in fields and group != "narrow":
        values["is_unsigned"] = "U"
    if op.startswith("P") and group in ("integer", "fp"):
        values["pairwise"] = "TRUE"
    prefixes = {
        "integer": "IntegerOp", "long": "LongOp", "unary": "UnaryOp", "logical": "VectorLogic",
        "fp": "FPOp", "product": "FPOp", "fp_unary": "FPUnaryOp", "fp_compare_zero": "FPOp",
    }
    if group in prefixes:
        prefix = "A64" + prefixes[group] + "_"
        values["op"] = prefix + code
        if group in ("integer", "long") and "op" in fields:
            values["op"] = f"op ? {prefix}P{op} : {prefix}{op}"
    if group == "reverse":
        values["container"] = code + "U"
    if group == "pair_long":
        values.update(is_unsigned="op", accumulate=str(int(op == "PADAL")) + "U")
    if group in ("wide", "high_narrow"):
        values["subtract"] = str(int("SUB" in op)) + "U"
    if group == "high_narrow":
        values["rounding"] = str(int(op.startswith("R"))) + "U"
    if group == "shift_long":
        values["shift"] = "shift"
    if group == "shift":
        values.pop("size")
        values.update(op="A64ShiftOp_" + code, immh="immediate >> 3U", immb="immediate & 7U",
                      rounding=str(int(op.startswith("R"))) + "U", accumulate=str(int(op.endswith("RA"))) + "U")
    if group == "narrow":
        values["narrow"] = "A64Narrow_TRUNCATE"
        if op.endswith("UN"):
            values["narrow"] = "A64Narrow_SIGNED_TO_UNSIGNED"
        elif op.startswith("Q"):
            unsigned = "U" if "U" in fields else "(op & 1U)"
            values["narrow"] = f"{unsigned} ? A64Narrow_UNSIGNED : A64Narrow_SIGNED"
        if "imm6" in fields:
            values.update(shift="shift", rounding=str(int(op.startswith("R") or op.startswith("QR"))) + "U")
    if group == "extract":
        values["position"] = "imm4"
    if group in ("fp", "product"):
        values["size"] = "2U"
    if group == "fp_compare_zero":
        values["zero_first"] = str(int(op in ("CLE", "CLT"))) + "U"
    if group == "fp_unary":
        if op.startswith("RINT"):
            values["rounding"] = "FPRounding_" + ROUNDING.get(op[-1], "TIEEVEN")
        if op in ("RECPE", "RSQRTE"):
            values["op"] = f"F ? A64FPUnaryOp_{op} : A64FPUnaryOp_U{op}"
    if group == "fp_integer":
        values["is_unsigned"] = "U" if "U" in fields else "op & 1U" if op == "CVT" else "op"
        values["to_fp"] = "!(op & 1U)" if form == "xs" else "!(op & 2U)" if form == "is" else "FALSE"
        values["rounding"] = "FPRounding_" + ROUNDING.get(op[-1], "ZERO")
        if form == "xs":
            values["fraction_bits"] = "shift"
    return values


def calculation(name, fields, operation, widths):
    op, form, *_ = name[1:].split("_")
    dq, nq, mq, scalar = widths
    group = operation.group
    q = width(name)
    n = f"neon_read(core, n, {nq}U)"
    m = f"neon_read(core, m, {mq}U)"
    d = f"neon_read(core, d, {dq}U)"
    if group == "integer" and op in ("SHL", "QSHL", "RSHL", "QRSHL"):
        n, m = m, n
    if group == "swap":
        return [f"neon_swap(core, d, m, {q}U);"]
    if group == "table":
        return [f"neon_table(core, d, n, m, len + 1U, {int(op == 'TBX')}U);"]
    if group == "dup":
        return [f"A64VectorType source = {m};",
                f"neon_duplicate(core, d, {q}U, size, A64Elem(&source, imm4 >> (size + 1U), 8U << size));"]
    if group == "permute":
        return [f"a64_simd_permute_input_type in = {{ .op = A64Permutation_{op}, .Q = {q}U,",
                "	.size = size, .d = d, .m = m };", "neon_permute(core, in);"]

    values = inputs(op, form, fields, operation, q, scalar)
    kind = {"product": "fp", "precision": "fp_precision"}.get(group, group)
    body = [f"a64_simd_{kind}_input_type in = {{"]
    body.extend(f"\t.{key} = {value}," for key, value in values.items())
    body.append("};")
    if group.startswith("fp") or group in ("precision", "product"):
        body.append("uint32 status = neon_status(core);")
    if group in ("integer", "unary", "shift", "long", "narrow"):
        body.append("std_bool saturated = FALSE;")
    if group == "long":
        body.extend(["A64VectorType result = A64VectorZero();",
                     f"A64SimdLong(&in, {n}, {m}, {d}, &saturated, &result);"])
    else:
        calls = {
            "integer": f"ArmNeonInteger(&in, {n}, {m}, {d}, &saturated)",
            "logical": f"A64SimdLogical(&in, {n}, {m}, {d})",
            "unary": f"ArmNeonUnary(&in, {m}, &saturated)",
            "reverse": f"A64SimdReverse(&in, {m})",
            "wide": f"A64SimdWide(&in, {n}, {m})",
            "high_narrow": f"ArmNeonHighNarrow(&in, {n}, {m})",
            "pair_long": f"ArmNeonPairLong(&in, {m}, {d})",
            "shift_long": f"A64SimdShiftLong(&in, {m})",
            "shift": f"ArmNeonShift(&in, {m}, {d}, &saturated)",
            "narrow": f"A64SimdNarrow(&in, {m}, &saturated)",
            "extract": f"A64SimdExt(&in, {n}, {m})",
            "fp": f"A64SimdFp(&in, {n}, {m}, {d}, &status)",
            "product": f"ArmNeonFpProduct(&in, {n}, {m}, {d}, &status)",
            "fp_unary": f"A64SimdFpUnary(&in, {m}, &status)",
            "fp_compare_zero": f"A64SimdFpCompareZero(&in, {m}, &status)",
            "fp_integer": f"ArmNeonFpInteger(&in, {m}, &status)",
            "precision": f"A64SimdFcvt{'l' if form == 'sh' else 'n'}(&in, {m}, &status)",
        }
        body.append("A64VectorType result = " + calls[group] + ";")
    body.append(f"neon_write(core, d, {dq}U, result);")
    if group.startswith("fp") or group in ("precision", "product"):
        body.append("A64FPStatusWrite(core, status);")
    if group in ("integer", "unary", "shift", "long", "narrow"):
        body.append("A64SaturatedWrite(core, saturated);")
    return body


def handler(name, fields):
    q = width(name)
    operation_info = operation(name, fields)
    if operation_info.group == "memory":
        return memory(name, fields)
    if "Rt" in fields:
        return core_move(name, q)
    body, widths = setup(name, fields, operation_info, q)
    if operation_info.group == "imm":
        return body + immediate(name, fields, q)
    body.extend(access())
    if "F" in fields and operation_info.group in ("integer", "unary"):
        fp_info = fp_operation(name[1:].split("_")[0])
        body.append("if (F) {")
        body.extend("\t" + line for line in calculation(name, fields, fp_info, widths))
        body.extend(["\treturn STD_E_OK;", "}"])
    body.extend(calculation(name, fields, operation_info, widths))
    return body + ["return STD_E_OK;"]


def encode(rule, values):
    result = rule.base
    for field, (start, bits) in rule.fields.items():
        value = values.get(field, 0)
        mask = (((1 << bits) - 1) << start) & ~rule.fixed
        result = (result & ~mask) | ((value << start) & mask)
    assert rule.matches(result), (hex(result), values)
    return result


def memory_cases(name, rule):
    op, form, encoding, _ = name.split("_")
    count = int(op[-1])
    if form == "m":
        typ = (rule.base >> 8) & 15
        maximum = (3, 3, 3, 3, 1, 1, 1, 1, 2, 2, 2)[typ]
        for size in range(4 if count == 1 else 3):
            for align in range(maximum + 1):
                for itype in range(typ, typ + 1 + int("itype" in rule.fields)):
                    yield dict(size=size, align=align, itype=itype)
    elif form == "1":
        size = int(encoding[1]) - 1
        codes = ((0,), (0, 1), (0,), (0, 1))[count - 1]
        if size == 1 and count == 1:
            codes = (0, 1)
        if size == 2:
            codes = ((0, 3), (0, 1), (0,), (0, 1, 2))[count - 1]
        for step in range(1 + int(count > 1 and size > 0)):
            for code in codes:
                yield dict(index_align=(16 - (2 << size)) | (step << size) | code)
    else:
        for size in range(3):
            for t in range(2):
                for a in range(1 + int(count != 3 and (size or count != 1))):
                    yield dict(size=size, T=t, a=a)
        if count == 4:
            for t in range(2):
                yield dict(size=3, T=t, a=1)


def variants(name, rule, info):
    fields = rule.fields
    op, form, *_ = name[1:].split("_")
    if info.group == "memory":
        yield from memory_cases(name, rule)
        return
    if info.group == "scalar":
        for code in (0, 4, 1, 7, 8, 15):
            for u in range(1 + int("U" in fields and code not in (0, 4))):
                yield dict(opc1=code >> 2, opc2=code & 3, U=u)
        return
    if info.group == "dup":
        for size in info.sizes:
            yield dict(B=int(size == 0), E=int(size == 1), imm4=16 - (1 << size))
        return
    if info.group == "imm":
        for cmode in range(16):
            if op == "MVN" and cmode >= 14:
                continue
            if (cmode << 8) & rule.fixed == rule.base & 0xf00 and "cmode" in fields:
                yield dict(cmode=cmode, i=1, imm3=2, imm4=5)
        if "cmode" not in fields:
            yield dict(i=1, imm3=2, imm4=5)
        return
    if info.group == "table":
        for length in range(4):
            yield dict(len=length)
        return
    if info.group == "extract":
        for pos in (0, 3, (8 << width(name)) - 1):
            yield dict(imm4=pos)
        return
    if info.group == "swap" or info.group == "logical":
        yield {}
        return
    for size in info.sizes:
        if form == "s" and size == 0 or size == 2 and op in ("UZP", "ZIP") and not width(name):
            continue
        for unsigned in range(1 + int("U" in fields or info.group == "pair_long")):
            values = dict(size=size, U=unsigned)
            if info.group == "pair_long":
                values["op"] = unsigned
            if "imm3H" in fields:
                values["imm3H"] = 1 << size
            if "imm6" in fields:
                bits = 8 << size
                left = info.group == "shift_long" or op in ("SHL", "SLI", "QSHL", "QSHLU")
                for amount in (1, bits // 2, bits - int(left)):
                    encoded = bits + amount if left else 2 * bits - amount
                    for direction in range(2 if info.group == "fp_integer" else 1):
                        yield dict(values, imm6=encoded & 63, L=encoded >> 6, op=2 + direction)
                continue
            if "op" in fields and info.group in ("narrow", "fp_integer"):
                for code in range(4 if form == "is" else 2):
                    yield dict(values, op=code)
                continue
            yield values
            if "op" in fields and op in ("MUL", "MULL") and size == 0 and not unsigned:
                yield dict(values, op=1)
            if "F" in fields and size == 2:
                yield dict(values, F=1)


def words(name, rule):
    info = operation(name, rule.fields)
    op, form, *_ = name[1:].split("_")
    q = width(name)
    long = info.group in ("long", "wide", "shift_long") or form == "sh"
    scalar = (form == "s" and op != "DUP") or (op.startswith(("QD", "QRDMUL")) and form[1] == "2")
    d = 28 if q or long else 29
    if info.group == "memory":
        d = 20
    if info.group == "scalar" and form == "sr":
        d = 18
    fixed = dict(cond=14, D=d >> 4, Vd=d & 15, N=1, Vn=2, M=1, Vm=8, Rt=0, Rn=1, Rm=2)
    if info.group not in ("table", "scalar"):
        fixed["N"] = 0
    if scalar:
        fixed.update(M=1, Vm=14)
    for values in variants(name, rule, info):
        word = encode(rule, {**fixed, **values})
        size = values.get("size", 0)
        pool = size + 1
        if info.group in ("fp", "fp_unary", "product", "fp_integer", "precision") or values.get("F"):
            pool = 5
            if form == "sh":
                pool = 6
            if info.group == "fp_integer" and (form == "is" and values["op"] < 2 or form == "xs" and values["op"] == 2):
                pool = 3
            if op in ("RECPE", "RSQRTE") and not values.get("F"):
                pool = 3
        elif info.group in ("narrow", "high_narrow"):
            pool = size + 2
        elif info.group == "integer" and op.endswith("SHL"):
            pool = size + 7
        elif info.group in ("memory", "scalar", "dup", "imm", "permute", "swap", "extract", "table", "logical", "reverse"):
            pool = 0
        yield word, pool, d


def programs(arm, wide):
    from aarch32_vfp import record

    for thumb, rules in enumerate((arm, wide)):
        groups = set()
        for name, rule in rules:
            if not rule.neon:
                continue
            info = operation(name, rule.fields)
            cases = list(words(name, rule))
            for word, pool, d in cases:
                yield from record(name, word, thumb, inputs=pool, alias=d)
            word, pool, d = cases[0]
            if thumb:
                for cond in (0, 1):
                    yield from record(name, word, thumb, condition=cond, alias=d)
            if info.group not in groups:
                groups.add(info.group)
                for access in (1, 2):
                    yield from record(name, word, thumb, access=access, alias=d)
            if info.group in ("integer", "long", "fp") and "Vn" in rule.fields and "Vm" in rule.fields:
                if name.startswith(("VADD_i_", "VADDL_", "VADD_f_")):
                    for source in ("n", "m"):
                        if source == "m" and not width(name):
                            continue
                        mask = (15 << (16 if source == "n" else 0)) | (1 << (7 if source == "n" else 5))
                        value = ((d & 15) << (16 if source == "n" else 0)) | (1 << (7 if source == "n" else 5))
                        yield from record(name, (word & ~mask) | value, thumb, inputs=pool, alias=d)

