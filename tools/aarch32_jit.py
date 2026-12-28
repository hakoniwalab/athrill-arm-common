"""What the JIT does with the A32 and T32 instructions: the inputs of aarch32_glue.py with register numbers, not values."""
import re
import aarch32_glue
import aarch32_vfp

OPERATIONS = {"cmp": "SUB", "cmn": "ADD", "tst": "AND", "teq": "EOR",
              **{op: op.upper() for op in "add sub rsb and orr eor bic orn mov mvn".split()}}
SIZES = {"": (4, False), "b": (1, False), "h": (2, False), "sb": (1, True), "sh": (2, True)}
MULTIPLE = {"ldm": "TRUE, TRUE, FALSE", "ldmib": "TRUE, TRUE, TRUE", "ldmda": "TRUE, FALSE, FALSE", "ldmdb": "TRUE, FALSE, TRUE",
            "stm": "FALSE, TRUE, FALSE", "stmib": "FALSE, TRUE, TRUE", "stmda": "FALSE, FALSE, FALSE", "stmdb": "FALSE, FALSE, TRUE"}
NOT_IN_BLOCK = {"WFI", "WFE", "ISB", "SETEND", "BKPT"}
flag = aarch32_glue.flag


def function(call):
    """The function of aarch32_jit.h for a pseudo-code function, with what follows (e, &in; None: the executor is called."""
    if m := re.fullmatch(r"(\w+)_(imm|reg)", call):
        if m[1] in OPERATIONS:
            return f"dp_{m[2]}", f"A32Jit_{OPERATIONS[m[1]]}"
    if m := re.fullmatch(r"(ldr|str)(sb|sh|b|h|)(?:t|_(imm|reg|lit))", call):
        size, signed = SIZES[m[2]]
        return f"{m[1]}_{m[3] or 'imm'}", f"{size}U" + (f", {flag(signed)}" if m[1] == "ldr" else "")
    if m := re.fullmatch(r"([su])xta?([bh])", call):
        return "extend", f"{8 if m[2] == 'b' else 16}U, {flag(m[1] == 's')}"
    if m := re.fullmatch(r"([su])(bfx|div|mull|mlal)", call):
        accumulate = f", {flag(m[2] == 'mlal')}" if m[2].startswith("m") else ""
        return "mul_long" if accumulate else m[2], flag(m[1] == "s") + accumulate
    if call in MULTIPLE:
        return "multiple", MULTIPLE[call]
    simple = {"bfc": ("bfi", ""), "mul": ("mul", "FALSE"), "mla": ("mul", "FALSE"), "mls": ("mul", "TRUE"),
              "blx_reg": ("bx", "TRUE"), "bx": ("bx", "FALSE"), "tbb": ("tb", "FALSE"), "tbh": ("tb", "TRUE"),
              "ldrd_imm": ("ldrd", ""), "ldrd_lit": ("ldrd", ""), "strd_imm": ("strd", "")}
    if call in simple:
        return simple[call]
    return (call, "") if call in ("mov_rsr", "movt", "adr", "bfi", "b", "bl", "blx_imm", "cb") else None


def translator(profile, name, width, fields):
    """The body of the instruction's translator, or the name of a common one; None: the instruction ends a block before it."""
    op = name.split("_")[0]
    if op in ("MOV", "MOVS") and "_rr_" in name and aarch32_glue.is_arm(name):
        body = aarch32_glue.pseudo("dp_rsr", "mov_rsr", {"Rd": "Rd", "Rn": None, "Rm": "Rm", "Rs": "Rs"},
                                   {"shift_t": "DecodeRegShift(stype)", "setflags": flag(op == "MOVS")},
                                   ["(Rd == 15U) || (Rm == 15U) || (Rs == 15U)"])
    else:
        body = profile.handler(name, width, fields)
    if op in NOT_IN_BLOCK or body == ["return STD_E_DECODE;"]:
        return None
    if op in ("DMB", "DSB"):
        return "a64_jit_memory_barrier"
    if body == ["return STD_E_OK;"]:
        return "a64_jit_no_operation"
    text = "\n".join(body)
    text = text.replace("ApsrFlags(ArmAPSR(core)).carry", "FALSE")  # immediate_has_carry() knows when it stays
    text = text.replace("return STD_E_DECODE;", "return A64_JIT_CALL;").replace("return STD_E_OK;", "return A64_JIT_DONE;")
    text = text.replace("return thumb_it(core, ", "return a32_jit_it(e, ")
    text = re.sub(r"ARM_SET_REG\(core, &in, (\w+), (.*)\);", r"in.\1.regId = \2;", text)
    text = re.sub(r"ARM_NO_REG\(&in, (\w+)\);", r"in.\1.regId = AARCH32_JIT_NO_REG;", text)
    text = re.sub(r"\bthumb_(in_it|not_last)\(core\)", r"a32_jit_\1(e)", text)
    text = re.sub(r"\narm_\w+_output_type out;", "", text)
    if m := re.search(r"return arm_pseudo_(\w+)\(core, &in, &out\);", text):
        target = function(m[1])
        if target:
            literal = "in.Rn.regId = ARM_REG_PC;\nin.index = TRUE;\n" if m[1] == "ldrd_lit" else ""
            arguments = ", ".join(filter(None, ["e", "&in", target[1]]))
            text = text.replace(m[0], f"{literal}return a32_jit_{target[0]}({arguments});")
    return "a64_jit_call" if re.search(r"\bcore\b", text) else text.split("\n")


def generate(profile, decoder, names, narrow, fields, banner, neon):
    out = [banner, '#include "aarch32_jit.h"', ""]
    prefix = decoder.upper()
    table = [f"\t[{prefix}_UNDEFINED] = a32_jit_coprocessor,"]
    for name in names:
        if name in ("UNDEFINED", "WIDE"):
            continue
        body = "a64_jit_call"
        if name not in neon and not aarch32_vfp.is_vfp(name):
            body = translator(profile, name, 16 if name in narrow else 32, fields[name])
        if body is None:
            continue
        if isinstance(body, str):
            table.append(f"\t[{prefix}_{name}] = {body},")
            continue
        used = set(re.findall(r"\b\w+\b", "\n".join(body)))
        out.extend([f"static A64JitResult translate_{name}(A64JitEmitter *e, uint32 insn)", "{"])
        lines = [f"uint32 {key} = (insn >> {start}U) & 0x{(1 << size) - 1:X}U;" for key, (start, size) in fields[name].items()
                 if key in used and (key != "cond" or decoder == "Thumb")]
        lines = lines or ["(void)insn;"]
        if "e" not in used:
            lines.append("(void)e;")
        out.extend("\t" + line for line in lines + body)
        out.extend(["}", ""])
        table.append(f"\t[{prefix}_{name}] = translate_{name},")
    out.extend([f"const A64JitTranslator {decoder.lower()}_jit_translators[{prefix}_ID_NUM] = {{", *table, "};", ""])
    return out
