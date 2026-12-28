"""Map the AArch32 encoding fields to arm-common inputs."""
import re
import sys
import aarch32_vfp
import aarch32_neon

DP = "ADD SUB ADC SBC RSB RSC CMP CMN AND ORR ORN EOR BIC TST TEQ MOV MVN".split()
TESTS = {"CMP", "CMN", "TST", "TEQ"}
HINTS = {"NOP", "YIELD", "DBG", "PLD", "PLDW", "PLI", "CSDB"}
def is_arm(name):
    return "_A1" in name or "_A2" in name


def flag(value):
    return "TRUE" if value else "FALSE"


def check(condition):
    return [f"if ({condition}) {{", "\treturn STD_E_DECODE;", "}"]


def pseudo(kind, call, regs, values=None, checks=(), setup=()):
    output = "ls" if kind.startswith("ls_") else "b" if kind in ("b", "blx_reg", "cb", "tb") else "dp"
    if kind in ("mul_long", "dsp_long"):
        output = "mul_long"
    initial = "0" if kind == "cb" else ".cond = ARM_COND_AL"
    body = [f"arm_{kind}_input_type in = {{ {initial} }};", f"arm_{output}_output_type out;"]
    body.extend(setup)
    for condition in checks:
        body.extend(check(condition))
    for key, value in regs.items():
        if value is None:
            body.append(f"ARM_NO_REG(&in, {key});")
        else:
            body.append(f"ARM_SET_REG(core, &in, {key}, {value});")
    for key, value in (values or {}).items():
        body.append(f"in.{key} = {value};")
    body.append(f"return arm_pseudo_{call.lower()}(core, &in, &out);")
    return body


def dp_registers(name, op, fields):
    d = "Rd" if "Rd" in fields else "Rdn"
    n = "Rn" if "Rn" in fields else "Rdn"
    m = "Rm"
    if op in TESTS:
        d = None
    if op in ("MOV", "MVN"):
        n = None
    if name == "ADD_r_T2":
        d = n = "((DN << 3U) | Rdn)"
    if name == "CMP_r_T2":
        n = "((N << 3U) | Rn)"
    if name == "MOV_r_T1":
        d = "((D << 3U) | Rd)"
    if "_SP_" in name:
        n = "13U"
        if name == "ADD_SP_r_T1":
            d = m = "((DM << 3U) | Rdm)"
        if name in ("ADD_SP_r_T2", "ADD_SP_i_T2", "SUB_SP_i_T1"):
            d = "13U"
    return d, n, m


def dp_checks(name, op, width, d, n, m):
    if is_arm(name):
        if "_rr_" in name:
            return [f"{reg} == 15U" for reg in (d, n, m, "Rs") if reg and reg != "13U"]
        if d and (name in ("MOV_i_A2", "MOVT_A1") or name.split("_")[0].endswith("S")):
            return ["Rd == 15U"]
        return []
    if width == 16:
        if name == "CMP_r_T2":
            return ["((N == 0U) && (Rm < 8U)) || (N && (Rn == 7U)) || (Rm == 15U)"]
        if name == "ADD_r_T2":
            return [f"({d} == 15U) && ((Rm == 15U) || thumb_not_last(core))"]
        if name in ("MOV_r_T1", "ADD_SP_r_T1"):
            return [f"({d} == 15U) && thumb_not_last(core)"]
        if name == "MOV_r_T2":
            return ["(op == 0U) && (imm5 == 0U) && thumb_in_it(core)"]
        return []
    checks = [f"{x} == 15U" for x in (d, n, m) if x and x != "13U"]
    if "_SP_r_" in name:
        limited = "Rd == 13U" if name.endswith("RRX") else "(Rd == 13U) && ((stype != 0U) || (imm3 != 0U))"
        checks.append(limited)
    if name == "MOV_r_T3":
        checks.append("(Rd == 13U) && (Rm == 13U) && (stype == 0U) && (imm3 == 0U) && (imm2 == 0U)")
    return checks


def immediate(name, op, width, regs, checks, flags):
    values = {"setflags": flags}
    setup = []
    if is_arm(name):
        if name in ("MOV_i_A2", "MOVT_A1"):
            values["imm32"] = "(imm4 << 12U) | imm12"
        else:
            values["imm32"] = "ARMExpandImm_C(imm12, ApsrFlags(ArmAPSR(core)).carry, &in.carry)"
    elif width == 16:
        if name == "RSB_i_T1":
            values["imm32"] = "0U"
        elif "_SP_" in name:
            values["imm32"] = ("imm7" if name.endswith(("T2", "SUB_SP_i_T1")) else "imm8") + " << 2U"
        else:
            values["imm32"] = "imm3" if name.endswith("T1") and op in ("ADD", "SUB") else "imm8"
        if op == "MOV":
            values["carry"] = "ApsrFlags(ArmAPSR(core)).carry"
    elif name in ("MOV_i_T3", "MOVT_T1"):
        values["imm32"] = "(imm4 << 12U) | (i << 11U) | (imm3 << 8U) | imm8"
    elif name in ("ADD_i_T4", "ADD_SP_i_T4", "SUB_i_T4", "SUB_SP_i_T3"):
        values["imm32"] = "(i << 11U) | (imm3 << 8U) | imm8"
    else:
        setup = ["uint32 imm12 = (i << 11U) | (imm3 << 8U) | imm8;"]
        checks.append("ThumbExpandImmUnpredictable(imm12)")
        values["imm32"] = "ThumbExpandImm_C(imm12, ApsrFlags(ArmAPSR(core)).carry, &in.carry)"
    call = "movt" if name.startswith("MOVT") else op + "_imm"
    return pseudo("dp_imm", call, regs, values, checks, setup)


def data_processing(name, width, fields, exception_return=False):
    op, *form = name.split("_")
    sets = op.endswith("S")
    if sets:
        op = op[:-1]
    if op == "MOVT":
        op = "MOV"
    if "rr" in form and not is_arm(name):
        if width == 16:
            regs = {"Rd": "Rdm", "Rn": None, "Rm": "Rdm", "Rs": "Rs"}
            values = {"shift_t": "SRType_" + form[-1], "setflags": "!thumb_in_it(core)"}
            return pseudo("dp_rsr", "mov_rsr", regs, values)
        regs = {"Rd": "Rd", "Rn": None, "Rm": "Rm", "Rs": "Rs"}
        return pseudo("dp_rsr", "mov_rsr", regs, {"shift_t": "DecodeRegShift(stype)", "setflags": flag(sets)},
                      ["(Rd == 15U) || (Rm == 15U) || (Rs == 15U)"])
    d, n, m = dp_registers(name, op, fields)
    flags = flag(sets or op in TESTS)
    if width == 16 and op not in TESTS and "_SP_" not in name and name not in ("ADD_r_T2", "MOV_r_T1"):
        flags = "!thumb_in_it(core)"
    regs = {"Rd": d, "Rn": n}
    if "i" in form or name.startswith("MOVT"):
        checks = [] if exception_return else dp_checks(name, op, width, d, n, None)
        return immediate(name, op, width, regs, checks, flags)
    regs["Rm"] = m
    checks = [] if exception_return else dp_checks(name, op, width, d, n, m)
    setup = []
    if "rr" in form:
        setup.append("in.shift_t = DecodeRegShift(stype);")
        setup.append("in.shift_n = ArmReadReg(core, Rs) & 0xFFU;")
    elif name.endswith("_RRX"):
        setup.append("DecodeImmShift(3U, 0U, &in.shift_t, &in.shift_n);")
    elif name == "MOV_r_T2":
        setup.append("DecodeImmShift(op, imm5, &in.shift_t, &in.shift_n);")
    elif is_arm(name):
        setup.append("DecodeImmShift(stype, imm5, &in.shift_t, &in.shift_n);")
    elif width == 32:
        setup.append("DecodeImmShift(stype, (imm3 << 2U) | imm2, &in.shift_t, &in.shift_n);")
    else:
        setup.append("in.shift_t = SRType_LSL;")
    return pseudo("dp_reg", op + "_reg", regs, {"setflags": flags}, checks, setup)


def branch(name, op):
    arm = is_arm(name)
    if name in ("BL_i_A2", "BL_i_T2"):
        if arm:
            offset = "SignExtend((imm24 << 2U) | (H << 1U), 26U)"
            checks = []
        else:
            offset = "thumb_offset(S, J1, J2, imm10H, imm10L << 1U)"
            checks = ["H || thumb_not_last(core)"]
        return pseudo("b", "blx_imm", {}, {"imm32": offset}, checks)
    if arm and op in ("B", "BL"):
        return pseudo("b", op, {}, {"imm32": "SignExtend(imm24 << 2U, 26U)"})
    if op in ("CBZ", "CBNZ"):
        return pseudo("cb", "cb", {"Rn": "Rn"}, {"imm32": "(i << 6U) | (imm5 << 1U)",
                      "nonzero": flag(op == "CBNZ")}, ["thumb_in_it(core)"])
    if op in ("BX", "BXJ", "BLX"):
        checks = [] if arm else ["thumb_not_last(core)"]
        if op in ("BLX", "BXJ"):
            checks.append("Rm == 15U")
        return pseudo("blx_reg", "blx_reg" if op == "BLX" else "bx", {"Rm": "Rm"}, checks=checks)
    if op in ("TBB", "TBH"):
        return pseudo("tb", op, {"Rn": "Rn", "Rm": "Rm"}, checks=["(Rm == 15U) || thumb_not_last(core)"])
    checks = ["thumb_not_last(core)"]
    if name in ("B_T1", "B_T3"):
        checks = ["thumb_in_it(core)"]
    if name == "B_T1":
        offset = "SignExtend(imm8 << 1U, 9U)"
    elif name == "B_T2":
        offset = "SignExtend(imm11 << 1U, 12U)"
    elif name == "B_T3":
        offset = "SignExtend((S << 20U) | (J2 << 19U) | (J1 << 18U) | (imm6 << 12U) | (imm11 << 1U), 21U)"
    else:
        offset = "thumb_offset(S, J1, J2, imm10, imm11)"
    values = {"imm32": offset}
    if name in ("B_T1", "B_T3"):
        values["cond"] = "cond"
    return pseudo("b", op, {}, values, checks)


def arm_memory(name, op, fields):
    literal = "_l_" in name
    dual = op in ("LDRD", "STRD")
    unpriv = op.endswith("T")
    writeback = unpriv or name.endswith(("_pre", "_post"))
    regs = {"Rt": "Rt"}
    checks = []
    if dual:
        regs["Rt2"] = "Rt + 1U"
        checks.append("(Rt & 1U) || (Rt >= 14U)")
    elif op not in ("LDR", "STR"):
        checks.append("Rt == 15U")
    values = {"add": "U != 0U"}
    offset = "(imm4H << 4U) | imm4L" if "imm4H" in fields else "imm12"
    if literal:
        values["imm32"] = offset
        if dual:
            regs["Rn"] = None
            return pseudo("ls_dual", "ldrd_lit", regs, values, checks)
        return pseudo("ls_lit", op + "_lit", regs, values, checks)
    regs["Rn"] = "Rn"
    if writeback:
        checks.append("(Rn == 15U) || (Rn == Rt)")
        if dual:
            checks.append("Rn == Rt + 1U")
    values.update(index=flag(not unpriv and not name.endswith("_post")), wback=flag(writeback))
    setup = []
    if "Rm" in fields:
        checks.append("Rm == 15U")
        if op == "LDRD":
            checks.append("(Rm == Rt) || (Rm == Rt + 1U)")
        if not unpriv and not dual:
            regs["Rm"] = "Rm"
            if "stype" in fields:
                setup.append("DecodeImmShift(stype, imm5, &in.shift_t, &in.shift_n);")
            return pseudo("ls_reg", op + "_reg", regs, values, checks, setup)
        offset = "rm_value"
        setup = ["uint32 rm_value = ArmReadReg(core, Rm);"]
        if "stype" in fields:
            setup.extend(["SRType shift_t;", "uint32 shift_n;", "DecodeImmShift(stype, imm5, &shift_t, &shift_n);",
                          "rm_value = Shift(rm_value, shift_t, shift_n, ApsrFlags(ArmAPSR(core)).carry);"])
    values["imm32"] = offset
    return pseudo("ls_dual" if dual else "ls_imm", op if unpriv else op + "_imm", regs, values, checks, setup)


def memory(name, op, width, fields):
    if is_arm(name):
        return arm_memory(name, op, fields)
    literal = "_l_" in name
    dual = op in ("LDRD", "STRD")
    writeback = name.endswith(("_pre", "_post"))
    regs = {"Rt": "Rt"}
    if not literal:
        regs["Rn"] = "Rn" if "Rn" in fields else "13U"
    checks = []
    if width == 32:
        if op == "LDR":
            checks.append("(Rt == 15U) && thumb_not_last(core)")
        else:
            checks.append("Rt == 15U")
        if writeback:
            checks.append("Rn == Rt")
    if "_r_" in name:
        regs["Rm"] = "Rm"
        if width == 32:
            checks.append("Rm == 15U")
        values = {"index": "TRUE", "add": "TRUE", "shift_t": "SRType_LSL", "shift_n": "imm2" if width == 32 else "0U"}
        return pseudo("ls_reg", op + "_reg", regs, values, checks)
    if width == 16:
        shift = {"LDR": 2, "STR": 2, "LDRH": 1, "STRH": 1}.get(op, 0)
        offset = "imm8" if "imm8" in fields else "imm5"
        if shift:
            offset += f" << {shift}U"
    else:
        offset = "imm12" if "imm12" in fields else "imm8"
    values = {"imm32": offset, "add": "U != 0U" if "U" in fields else flag(not name.endswith(("_off", "_offn")))}
    if dual:
        regs["Rt2"] = "Rt2"
        values["imm32"] = "imm8 << 2U"
        checks.append("Rt2 == 15U")
        if op == "LDRD":
            checks.append("Rt == Rt2")
        if writeback:
            checks.append("Rn == Rt2")
        if literal:
            regs["Rn"] = None
            checks.append("W != 0U")
            return pseudo("ls_dual", "ldrd_lit", regs, values, checks)
    if literal:
        return pseudo("ls_lit", op + "_lit", regs, values, checks)
    values.update(index=flag(not name.endswith("_post")), wback=flag(writeback))
    call = op if op.endswith("T") else op + "_imm"
    return pseudo("ls_dual" if dual else "ls_imm", call, regs, values, checks)


def multiple(name, op, width):
    if is_arm(name):
        checks = ["(Rn == 15U) || !register_list"]
        if op.startswith("LDM"):
            checks.append("W && ARM_BIT(register_list, Rn)")
        else:
            checks.append("W && ARM_BIT(register_list, Rn) && (register_list & ((1U << Rn) - 1U))")
        return pseudo("ls_multiple", op, {"Rn": "Rn"}, {"registers": "register_list", "wback": "W != 0U"}, checks)
    push = op == "PUSH"
    pop = op == "POP"
    load = pop or op.startswith("LDM")
    regs = {"Rn": "13U" if push or pop else "Rn"}
    parts = ["register_list"]
    if push or width == 32:
        parts.append("(M << 14U)")
    if pop or (width == 32 and load):
        parts.append("(P << 15U)")
    setup = ["uint32 registers = " + " | ".join(parts) + ";"]
    checks = ["BitCount(registers) < " + ("2U" if width == 32 else "1U")]
    wback = "TRUE"
    if width == 32:
        setup[0] = setup[0].replace("register_list", "(register_list & 0x1FFFU)")
        wback = "W != 0U"
        checks.extend(["Rn == 15U", "W && ARM_BIT(registers, Rn)"])
        if load:
            checks.append("P && M")
    elif op == "LDM":
        wback = "!ARM_BIT(registers, Rn)"
    elif op == "STM":
        checks.append("ARM_BIT(registers, Rn) && (registers & ((1U << Rn) - 1U))")
    if load:
        checks.append("ARM_BIT(registers, 15U) && thumb_not_last(core)")
    call = "stmdb" if push else "ldm" if pop else op
    return pseudo("ls_multiple", call, regs, {"registers": "registers", "wback": wback}, checks, setup)


def exclusive(op, fields):
    store = op.startswith("ST")
    ordered = op.startswith(("LDA", "STL"))
    exclusive = "EX" in op
    checks = ["(Rt == 15U) || (Rn == 15U)"]
    if store and exclusive:
        checks.append("(Rd == 15U) || (Rd == Rt) || (Rd == Rn)")
    regs = {"Rn": "Rn", "Rt": "Rt", "Rd": "Rd" if store and exclusive else None}
    values = {"imm32": "imm8 << 2U" if "imm8" in fields else "0U"}
    size = {"B": 1, "H": 2, "D": 8}.get(op[-1], 4)
    if not exclusive:
        call = f"ArmOrderedTransfer(core, &in, {size}U, {flag(store)}, &out)"
    elif size == 8:
        rt2 = "Rt2" if "Rt2" in fields else "Rt + 1U"
        if rt2 == "Rt2":
            checks.append("(Rt2 == 15U) || (Rt2 == Rt)")
        else:
            checks.append("(Rt & 1U) || (Rt >= 14U)")
        if store:
            checks.append("Rd == " + rt2)
        call = f"ArmExclusivePair(core, &in, {rt2}, {flag(store)}, &out)"
    else:
        base = op.replace("LDAEX", "LDREX").replace("STLEX", "STREX")
        call = f"arm_pseudo_{base.lower()}(core, &in, &out)"
    body = pseudo("ls_exclusive", op, regs, values, checks)[:-1]
    if ordered and store and exclusive:
        body.append("__atomic_thread_fence(__ATOMIC_RELEASE);")
    if ordered and not store and exclusive:
        body.extend([f"Std_ReturnType err = {call};", "if (err == STD_E_OK) {",
                     "\t__atomic_thread_fence(__ATOMIC_ACQUIRE);", "}", "return err;"])
    else:
        body.append(f"return {call};")
    return body


def multiply(name, op, fields):
    sets = op.endswith("S") and op[:-1] in ("MUL", "MLA", "SMULL", "UMULL", "SMLAL", "UMLAL")
    if sets:
        op = op[:-1]
    if "RdLo" in fields:
        regs = {"RdLo": "RdLo", "RdHi": "RdHi", "Rn": "Rn", "Rm": "Rm"}
        checks = ["(RdLo == RdHi) || (RdLo == 15U) || (RdHi == 15U) || (Rn == 15U) || (Rm == 15U)"]
        if op in ("SMULL", "UMULL", "SMLAL", "UMLAL"):
            return pseudo("mul_long", op, regs, {"setflags": flag(sets)}, checks)
        return dsp(op, regs, checks, True)
    if name == "MUL_T1":
        regs = {"Rd": "Rdm", "Rn": "Rn", "Rm": "Rdm", "Ra": None}
        return pseudo("mul", op, regs, {"setflags": "!thumb_in_it(core)"})
    regs = {"Rd": "Rd", "Rn": "Rn", "Rm": "Rm", "Ra": "Ra" if "Ra" in fields else None}
    checks = ["(Rd == 15U) || (Rn == 15U) || (Rm == 15U)"]
    if "Ra" in fields:
        checks.append("Ra == 15U")
    if op in ("MUL", "MLA", "MLS", "SDIV", "UDIV"):
        return pseudo("mul", op, regs, {"setflags": flag(sets)}, checks)
    return dsp(op, regs, checks, False)


def dsp(op, regs, checks, long):
    values = {}
    call = op
    if re.fullmatch(r"SM(UL|LA|LAL)[BT]{2}", op):
        values.update(n_high=flag(op[-2] == "T"), m_high=flag(op[-1] == "T"))
        call = op[:-2] + "xy"
    elif re.fullmatch(r"SM(UL|LA)W[BT]", op):
        values["m_high"] = flag(op[-1] == "T")
        call = op[:-1] + "y"
    elif op.endswith("X") and op.startswith("SM"):
        values["m_swap"] = "TRUE"
        call = op[:-1]
    elif op.startswith("SMM") and op.endswith("R"):
        values["round"] = "TRUE"
        call = op[:-1]
    return pseudo("dsp_long" if long else "dsp", call, regs, values, checks)


def misc(name, op, width, fields):
    arm = is_arm(name)
    if op == "ADR":
        if arm:
            return pseudo("adr", op, {"Rd": "Rd"}, {"imm32": "ARMExpandImm(imm12)", "add": flag(name == "ADR_A1")})
        offset = "imm8 << 2U" if width == 16 else "(i << 11U) | (imm3 << 8U) | imm8"
        return pseudo("adr", op, {"Rd": "Rd"}, {"imm32": offset, "add": flag(name != "ADR_T2")},
                      ["Rd == 15U"] if width == 32 else [])
    if op in ("REV", "REV16", "REVSH", "RBIT", "CLZ"):
        checks = ["(Rn != Rm) || (Rm == 15U) || (Rd == 15U)"] if width == 32 else []
        if arm:
            checks = ["(Rm == 15U) || (Rd == 15U)"]
        return pseudo("unary", op, {"Rd": "Rd", "Rm": "Rm"}, checks=checks)
    if op.startswith(("SXT", "UXT")):
        regs = {"Rd": "Rd", "Rm": "Rm", "Rn": "Rn" if "Rn" in fields else None}
        checks = ["(Rd == 15U) || (Rm == 15U)"] if width == 32 else []
        return pseudo("extend", op, regs, {"rotation": "rotate << 3U" if width == 32 else "0U"}, checks)
    regs = {"Rd": "Rd", "Rn": "Rn" if "Rn" in fields else None}
    checks = ["(Rd == 15U) || (Rn == 15U)" if "Rn" in fields else "Rd == 15U"]
    shift = ("lsb" if "lsb" in fields else "imm5") if arm else "(imm3 << 2U) | imm2"
    if op in ("SBFX", "UBFX"):
        checks.append(f"({shift}) + widthm1 > 31U")
        return pseudo("bfx", op, regs, {"lsbit": shift, "widthminus1": "widthm1"}, checks)
    if op in ("BFI", "BFC"):
        checks.append(f"msb < ({shift})")
        return pseudo("bfi", op, regs, {"lsbit": shift, "msbit": "msb"}, checks)
    if op.startswith(("SSAT", "USAT")):
        values = {"saturate_to": "sat_imm + 1U" if op.startswith("S") else "sat_imm"}
        if arm and "imm5" in fields:
            kind = 2 if name.endswith("ASR") else 0
            return pseudo("sat", op, regs, values, checks,
                          [f"DecodeImmShift({kind}U, imm5, &in.shift_t, &in.shift_n);"])
        if "imm3" in fields:
            values.update(shift_t="SRType_ASR" if name.endswith("ASR") else "SRType_LSL", shift_n=shift)
        return pseudo("sat", op, regs, values, checks)
    if op in ("PKHBT", "PKHTB"):
        regs["Rm"] = "Rm"
        checks.append("Rm == 15U")
        kind = 2 if op == "PKHTB" else 0
        return pseudo("dp_reg", op, regs, checks=checks,
                      setup=[f"DecodeImmShift({kind}U, {shift}, &in.shift_t, &in.shift_n);"])
    sys.exit(f"Missing glue for {name}")


def handler(name, width, fields):
    op = name.split("_")[0]
    arm = is_arm(name)
    if op in HINTS:
        if op == "PLDW" and arm and "Rn" in fields:
            return [*check("Rn == 15U" + (" || Rm == 15U" if "Rm" in fields else "")), "return STD_E_OK;"]
        if "_r_" in name:
            return [*check("Rm == 15U"), "return STD_E_OK;"]
        return ["return STD_E_OK;"]
    if op in ("BX", "BXJ", "BLX", "B", "BL", "CBZ", "CBNZ", "TBB", "TBH"):
        return branch(name, op)
    if op in DP or op == "MOVT" or (op.endswith("S") and op[:-1] in DP):
        return data_processing(name, width, fields)
    if op.startswith(("STREX", "LDREX", "LDA", "STL")):
        return exclusive(op, fields)
    if op.startswith(("LDR", "STR")):
        return memory(name, op, width, fields)
    if op in ("PUSH", "POP") or op.startswith(("LDM", "STM")):
        return multiple(name, op, width)
    if op.startswith(("SM", "UM", "USAD")) or op in ("MUL", "MULS", "MLA", "MLAS", "MLS", "SDIV", "UDIV"):
        return multiply(name, op, fields)
    if op == "SEL" or re.fullmatch(r"(S|SH|Q|U|UQ|UH)(ADD8|ADD16|SUB8|SUB16|ASX|SAX)|Q(D)?(ADD|SUB)", op):
        return dsp(op, {"Rd": "Rd", "Rn": "Rn", "Rm": "Rm", "Ra": None},
                   ["(Rd == 15U) || (Rn == 15U) || (Rm == 15U)"], False)
    return misc(name, op, width, fields)


def generate(profile, decoder, names, narrow, fields, banner, neon):
    out = [banner, *(f'#include "{name}"' for name in profile.INCLUDES)]
    out.extend(f'#include "arm_common/arm_pseudo_{name}.h"' for name in profile.HEADERS)
    out.append("")
    table = []
    for name in names:
        if name in ("UNDEFINED", "WIDE"):
            continue
        members = fields[name]
        if name in neon:
            body = aarch32_neon.handler(name, members)
        elif profile.VFP and aarch32_vfp.is_vfp(name):
            body = aarch32_vfp.handler(name, members)
        else:
            body = profile.handler(name, 16 if name in narrow else 32, members)
        used = set(re.findall(r"\b\w+\b", "\n".join(body)))
        variables = []
        for key, (start, size) in members.items():
            if key in used and (key != "cond" or decoder == "Thumb"):
                variables.append(f"uint32 {key} = (insn >> {start}U) & 0x{(1 << size) - 1:X}U;")
        if not variables:
            variables.append("(void)insn;")
        if "core" not in used:
            variables.append("(void)core;")
        out.extend([f"static Std_ReturnType exec_{name}(TargetCoreType *core, uint32 insn)", "{"])
        out.extend("\t" + line for line in variables + body)
        out.extend(["}", ""])
        table.append(f"\t[{decoder.upper()}_{name}] = exec_{name},")
    out.extend([f"const AArch32Executor {decoder.lower()}_executors[{decoder.upper()}_ID_NUM] = {{", *table, "};", ""])
    return out
