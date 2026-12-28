"""A32 and T32 scalar floating-point operands and arm-common calls."""

ROUNDING = {
    "A": "TIEAWAY", "N": "TIEEVEN", "P": "POSINF", "M": "NEGINF",
    "Z": "ZERO",
}
SELECT = {"VSELEQ": 0, "VSELVS": 6, "VSELGE": 10, "VSELGT": 12}
CORE = {
    "tos": "s", "s": "s", "toss": "ss", "ss": "ss", "tod": "d", "d": "d",
}
CONVERT = {
    "ds": "fp", "sd": "fp", "vi": "from_int", "siv": "to_int", "uiv": "to_int",
    "toxv": "from_fixed", "xv": "to_fixed", "vfp": "to_int",
}


def is_vfp(name):
    return name.startswith(("V", "F"))


def register(letter, double):
    if double:
        return f"({letter} << 4U) | V{letter.lower()}"
    return f"(V{letter.lower()} << 1U) | {letter}"


def core_move(op, form):
    system = op in ("VMRS", "VMSR")
    read = op == "VMRS" if system else not form.startswith("to")
    kind = None if system else CORE[form]
    call = "vmrs_vmsr" if system else "vmov_core_" + kind
    body = ["arm_fp_core_input_type in = { .cond = ARM_COND_AL };", "arm_fp_output_type out;"]
    if system:
        body.extend(["if (reg != 1U) {", "\treturn STD_E_DECODE;", "}"])
    if op != "VMRS":
        body.extend(["if (Rt == 15U) {", "\treturn STD_E_DECODE;", "}"])
    if kind:
        letter = "N" if kind == "s" else "M"
        body.append(f"in.fp = {register(letter, kind == 'd')};")
    if kind in ("d", "ss"):
        invalid = "Rt2 == 15U"
        if read:
            invalid += " || Rt == Rt2"
        if kind == "ss":
            invalid += " || in.fp == 31U"
        body.extend([f"if ({invalid}) {{", "\treturn STD_E_DECODE;", "}",
                     "ARM_SET_REG(core, &in, Rt2, Rt2);"])
    body.extend(["ARM_SET_REG(core, &in, Rt, Rt);",
                 f"in.to_arm_registers = {'TRUE' if read else 'FALSE'};",
                 f"return arm_pseudo_{call}(core, &in, &out);"])
    return body


def memory(op, fields, double, thumb):
    body = ["arm_fp_ls_input_type in = { .cond = ARM_COND_AL };", "arm_fp_output_type out;",
            f"in.single_regs = {'FALSE' if double else 'TRUE'};",
            f"in.d = {register('D', double)};",
            f"ARM_SET_REG(core, &in, Rn, {'Rn' if 'Rn' in fields else 'ARM_REG_PC'});",
            "in.imm32 = imm8 * 4U;"]
    if op in ("VLDR", "VSTR"):
        if op == "VSTR" and thumb:
            body.extend(["if (Rn == ARM_REG_PC) {", "\treturn STD_E_DECODE;", "}"])
        body.append("in.add = U;")
        call = op.lower()
    else:
        call = "vldm" if "LDM" in op else "vstm"
        invalid_pc = "Rn == ARM_REG_PC" if thumb else "Rn == ARM_REG_PC && in.wback"
        body.extend([f"in.add = {'FALSE' if 'DB' in op else 'TRUE'};",
                     f"in.wback = {'W' if 'W' in fields else 'TRUE'};",
                     "in.regs = imm8 >> 1U;" if double else "in.regs = imm8;",
                     f"if ({invalid_pc}) {{",
                     "\treturn STD_E_DECODE;", "}"])
    body.append(f"return arm_pseudo_{call}(core, &in, &out);")
    return body


def conversion(op, form, precision):
    double = "D" in precision or form == "sd"
    to_int = form in ("uiv", "siv") or form == "vfp" and op.startswith("VCVT")
    dest = form == "ds" or double and form != "sd" and not to_int and not precision.startswith("H")
    source = double and form not in ("ds", "vi") and not precision.endswith("H")
    body = ["arm_fp_cvt_input_type in = { .cond = ARM_COND_AL };", "arm_fp_output_type out;",
            f"in.dp_operation = {'TRUE' if double else 'FALSE'};",
            f"in.d = {register('D', dest)};"]
    if form not in ("toxv", "xv"):
        body.append(f"in.m = {register('M', source)};")
    if op.startswith("VRINT"):
        call = "vrint"
        if op == "VRINTX":
            body.append("in.exact = TRUE;")
    elif op in ("VCVTB", "VCVTT"):
        call = "vcvt_to_half" if precision.startswith("H") else "vcvt_from_half"
        if op == "VCVTT":
            body.append("in.top = TRUE;")
    else:
        call = "vcvt_" + CONVERT[form]
        if form in ("toxv", "xv"):
            body.extend(["in.unsigned_int = U;", "in.size = sx ? 32U : 16U;",
                         "in.fraction_bits = in.size - ((imm4 << 1U) | i);",
                         "if (in.fraction_bits > in.size) {", "\treturn STD_E_DECODE;", "}"])
        elif form in ("vi", "vfp"):
            body.append("in.unsigned_int = !op;")
        elif form == "uiv":
            body.append("in.unsigned_int = TRUE;")
    if call in ("vrint", "vcvt_to_int"):
        if op in ("VRINTR", "VRINTX", "VCVTR"):
            body.append("in.fpscr_rounding = TRUE;")
        else:
            mode = "ZERO" if op == "VCVT" else ROUNDING[op[-1]]
            body.append(f"in.rounding = FPRounding_{mode};")
    body.append(f"return arm_pseudo_{call}(core, &in, &out);")
    return body


def handler(name, fields):
    op, form, *_ = name.split("_")
    precision = name.split("_")[-1]
    double = precision == "D"
    if op.startswith(("VL", "VST", "FL", "FS")):
        return memory(op, fields, double or precision in ("A1", "T1"), "_T" in name)
    if op in ("VMRS", "VMSR") or op == "VMOV" and form in CORE:
        return core_move(op, form)
    if op.startswith(("VRINT", "VCVT")):
        return conversion(op, form, precision)
    body = ["arm_fp_input_type in = { .cond = ARM_COND_AL };", "arm_fp_output_type out;",
            f"in.dp_operation = {'TRUE' if double else 'FALSE'};"]
    for letter in "DNM":
        if letter in fields:
            body.append(f"in.{letter.lower()} = {register(letter, double)};")
    call = op.lower()
    if op == "VMOV":
        call = "vmov_imm" if form == "i" else "vmov_reg"
        if form == "i":
            body.append(f"in.imm64 = VFPExpandImm((imm4H << 4U) | imm4L, {64 if double else 32}U);")
    if op in SELECT:
        call = "vsel"
        body.append(f"in.sel_cond = {SELECT[op]}U;")
    if op in ("VCMP", "VCMPE") and "Vm" not in fields:
        call += "_zero"
    body.append(f"return arm_pseudo_{call}(core, &in, &out);")
    return body


def encode(name, rule, **overrides):
    fields = dict(cond=14, D=0 if name.startswith("F") else 1, Vd=12, N=1, Vn=8, M=1, Vm=4, Rt=0, Rt2=2, Rn=1,
                  reg=1, W=1, U=1, op=1, sx=1, imm4=7, i=1, imm4H=7, imm4L=3,
                  imm8=4 if name.startswith("V") else 5)
    fields.update(overrides)
    word = rule.base
    for key, (start, size) in rule.fields.items():
        value = fields[key]
        assert value < 1 << size
        word |= value << start
    assert word & rule.fixed == rule.base and rule.matches(word), name
    return word


def pool(name):
    op, form, *_ = name.split("_")
    if op.startswith(("VL", "VST", "FL", "FS", "VMOV", "VMRS", "VMSR", "VSEL")):
        return 0
    if form in ("vi", "xv"):
        return 3
    if name.endswith(("SH", "DH")):
        return 4
    if name.endswith(("D", "HD")) or form == "sd":
        return 2
    return 1


def record(name, word, thumb, condition=None, access=0, inputs=0, alias=0, flags=0x40000000):
    status = flags | (0x30 if thumb else 0x10)
    if not thumb and condition is not None:
        word = (word & 0xfffffff) | (condition << 28)
    yield f"/* {name} */"
    yield f".word 0x{status:08x}, {inputs}, {access}, {alias}"
    if thumb:
        if condition is not None:
            yield f".hword 0xbf{condition:x}8"
        yield f".hword 0x{word >> 16:04x}, 0x{word & 0xffff:04x}, 0xdf00"
        if condition is None:
            yield ".hword 0"
    else:
        yield f".word 0x{word:08x}, 0xef000000"
    yield ".quad 0x123456789abcdef0"


def programs(arm, wide):
    for thumb, rules in enumerate((arm, wide)):
        groups = set()
        for name, rule in rules:
            if rule.neon or not is_vfp(name):
                continue
            inputs = pool(name)
            literal = "_l_" in name
            word = encode(name, rule, imm8=thumb) if literal else encode(name, rule)
            yield from record(name, word, thumb, inputs=inputs)
            if word >> 28 != 15:
                for condition in (0, 1):
                    yield from record(name, word, thumb, condition)
            if "op" in rule.fields:
                yield from record(name, encode(name, rule, op=0), thumb, inputs=inputs)
            if "sx" in rule.fields:
                yield from record(name, encode(name, rule, sx=0, U=0), thumb, inputs=inputs)
            if name.startswith("VSEL"):
                flags = 0x80000000 if name.startswith("VSELGE") else 0x10000000
                yield from record(name, word, thumb, flags=flags)
            if name.startswith("VMRS"):
                yield from record(name, encode(name, rule, Rt=15), thumb)
            if name.startswith(("VLDM_", "VSTMDB_")):
                yield from record(name, encode(name, rule, Rn=13), thumb)
            group = name.split("_")[0]
            if group not in groups:
                groups.add(group)
                for access in (1, 2):
                    yield from record(name, word, thumb, access=access)
                    if word >> 28 != 15:
                        yield from record(name, word, thumb, 1, access=access)
        for name, word in (("S0-S31", 0xec810a20), ("D0-D15", 0xec810b20), ("D16-D31", 0xecc10b20)):
            yield from record(name, word, thumb, alias=1)
            yield from record(name, word | 0x100000, thumb, alias=1)
