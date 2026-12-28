#!/usr/bin/env python3
"""Generate instruction programs from the AArch32 decoder fields."""
from aarch32_glue import DP, is_arm

BASE = 0x40220040
FLAGS = 0x680a0000
# QEMU drops the trapped WFI slot and stops after ISB inside IT.
NO_IT = {"B_T1", "B_T3", "CBZ_T1", "CBNZ_T1", "IT_T1", "BKPT_T1", "ISB_T1"}
OUTSIDE_IT = ("WFI", "SETEND", "CPS", "HLT", "DCPS", "SRS", "RFE", "HVC", "SMC",
              "ERET", "SUBS_PC", "MSR_br", "MRS_br")


def encode(name, rule, **overrides):
    values = operands(name)
    values.update(overrides)
    word = rule.base
    for key, (start, size) in rule.fields.items():
        value = values.get(key, 0)
        if value >= 1 << size:
            raise ValueError(f"{name} {key}={value} does not fit")
        word |= value << start
    if word & rule.fixed != rule.base:
        raise ValueError(f"{name} changed a fixed or should-be bit")
    return word


def operands(name):
    op = name.split("_")[0]
    values = dict(Rd=0, Rn=2, Rm=3, Rs=3, Rdn=0, Rdm=0, Ra=4, Rt=0, Rt2=2,
                  RdLo=0, RdHi=2, imm2=1, imm3=0, imm4=7, imm5=1, imm7=1, imm8=1,
                  imm11=2, imm12=4, U=1, W=1, P=1, register_list=5, rotate=1, sat_imm=7,
                  msb=15, widthm1=7, mask=8, I=1, J1=1, J2=1)
    if name in ("REV_T2", "REV16_T2", "REVSH_T2", "RBIT_T1", "CLZ_T1"):
        values["Rn"] = values["Rm"]
    if name == "CMP_r_T2":
        values["N"] = 1
    if op.startswith(("LDM", "STM")) or op in ("PUSH", "POP"):
        values.update(Rn=1, P=0, M=0)
    if op.startswith(("LDR", "STR", "PL", "TB")):
        values.update(Rn=1, imm2=0, imm5=1, imm8=4)
    if op in ("CBZ", "CBNZ"):
        values.update(Rn=0, imm5=2)
    if name == "B_T3":
        values.update(J1=0, J2=0)
    if op == "MSR":
        values.update(Rn=0, mask=12)
    if name.startswith("MOV_rr_T1"):
        values["Rs"] = 1
    if op == "ADD" and name == "ADD_SP_r_T1":
        values["Rdm"] = 2
    values.update(imm4H=0, imm4L=4, lsb=2, E=1, mode=16)
    if op in ("DMB", "DSB", "ISB"):
        values["option"] = 15
    if op.startswith(("LDA", "STL", "LDREX", "STREX")):
        values.update(Rn=1, Rt2=2, Rd=4, imm8=0)
    if "_l_" in name:	# write-back to the PC is unpredictable
        values["W"] = 0
    if name == "BL_i_T2":
        values["imm10L"] = 4
    if name.startswith(("CPSID", "CPSIE")):
        values["mode"] = 16 if name.endswith("ASM") else 0
    if is_arm(name):
        values.update(cond=14, imm5=0, stype=0)
        if "_rr_" in name:
            values.update(Rn=0, Rm=2)
        if name == "MSR_i_A1_AS":
            values["imm12"] = 0x20a
        if op in ("LDRD", "STRD"):
            values["Rn"] = 4
        if name == "BL_i_A2":
            values["H"] = 1
    return values


def halves(insn):
    return [insn >> 16, insn & 0xffff] if insn > 0xffff else [insn]


def record(name, status, r0, r1, r2, r3, code):
    words = [code[i] | (code[i + 1] << 16) for i in range(0, len(code), 2)]
    if len(words) != 5:
        raise ValueError(f"Wrong length for {name}")
    values = [status, r0, r1, r2, r3, *words]
    return f"CASE({name}, " + ", ".join(f"0x{x:08x}" for x in values) + ")"


def thumb_case(name, word, it, enc, prelude=None):
    op = name.split("_")[0]
    r0, r1, r2, r3 = 0x7fffffff, BASE, 0x80000001, 4
    if op == "CBZ":
        r0 = 0
    if name == "CMP_r_T2":
        r0 = 0x80000000
    if op in ("BX", "BXJ", "BLX"):
        r3 = 16 if op == "BLX" else 15
    if op in ("TBB", "TBH"):
        r3 = 0
    if name.startswith("MOV_rr_T1"):
        r1 = 4
    if op == "MSR":
        r0 = 0x90050000
    if op in ("LDRD", "STRD"):
        r1 += 4
    if op.startswith(("STREX", "STLEX")) and prelude is None:
        prelude = enc[name.replace("STREX", "LDREX").replace("STLEX", "LDAEX")]
        prelude |= (6 if op.endswith("D") else 2) << 12
    if op == "CLREX":
        prelude = enc["LDREX_T1"] | (2 << 12)
    code = halves(prelude) if prelude else [0xbf00, 0xbf00]
    code.extend([it, *halves(word)])
    if op == "CLREX":
        code.extend(halves(enc["STREX_T1"]))
    else:
        code.append(0xdf00)
    code.extend([0xbf00] * (7 - len(code)))
    code.extend([0xdf01, 0x0001, 0xef00])
    return record(name, FLAGS | 0x30, r0, r1, r2, r3, code)


def arm_case(name, word, enc, r2=0x80000001, r3=4, flags=FLAGS, prelude=None):
    op = name.split("_")[0]
    r0, r1 = 0x7fffffff, BASE
    if op in ("BX", "BXJ", "BLX"):
        r3 = 15 if op == "BX" else 16
    if op == "MSR":
        r0 = 0x90050000
    if op.startswith(("STREX", "STLEX")) and prelude is None:
        prelude = enc[name.replace("STREX", "LDREX").replace("STLEX", "LDAEX")] | (6 << 12)
    if op == "CLREX":
        prelude = enc["LDREX_A1"] | (6 << 12)
    words = [prelude or 0xe1a00000, word, 0xef000000, 0xef000001, 0xef000002]
    if op == "CLREX":
        words[2] = enc["STREX_A1"]
    if name == "BL_i_A2" or op == "BX":
        words[3] = 0xdf01bf00
        words[4] = 0xef000001
    code = [half for value in words for half in (value & 0xffff, value >> 16)]
    return record(name, flags | 0x10, r0, r1, r2, r3, code)


def arm_cases(rules):
    enc = {name: encode(name, rule) for name, rule in rules}
    for name, rule in rules:
        word = enc[name]
        yield arm_case(name, word, enc)
        if "cond" in rule.fields and name != "BKPT_A1":
            for cond in (0, 1):
                yield arm_case(name, (word & 0x0fffffff) | (cond << 28), enc)
        if name.startswith(("STREX", "STLEX")):
            yield arm_case(name, word, enc, prelude=0)
        op = name.split("_")[0]
        if op.rstrip("S") in DP or op in ("MULS", "MLAS", "UMULLS", "SMULLS", "SMLALS", "UMLALS"):
            yield arm_case(name, word, enc, 0x7fffffff, 1, FLAGS & ~0x20000000)
            yield arm_case(name, word, enc, 0xffffffff, 0, FLAGS)
        if "_rr_" in name:
            for amount in (0, 32, 33, 255):
                yield arm_case(name, word, enc, 0x80000001, amount)


def generate(narrow, wide, arm):
    yield from arm_cases(arm)
    enc = {name: encode(name, rule) for name, rule in narrow + wide}
    for name, word in enc.items():
        yield thumb_case(name, word, 0xbf00, enc)
        if name not in NO_IT and not name.startswith(OUTSIDE_IT):
            yield thumb_case(name, word, 0xbf08, enc)
            yield thumb_case(name, word, 0xbf18, enc)
        if name.startswith(("STREX", "STLEX")):
            yield thumb_case(name, word, 0xbf00, enc, prelude=0)
    for value in (0, 31, 32, 255):
        for name in ("MOV_rr_T1_LSL", "MOV_rr_T1_LSR", "MOV_rr_T1_ASR", "MOV_rr_T1_ROR"):
            code = [0xbf00, 0xbf00, 0xbf00, enc[name], 0xdf00, 0xbf00, 0xbf00, 0xdf01, 1, 0xef00]
            yield record(name, FLAGS | 0x30, 0x80000001, value, 0, 0, code)




# ARM926 test harness. The slot is at 0x11000 and its branch target at
# +12. All data accesses stay within the 128-byte scratch area.
SCRATCH = 0x20040
INPUTS = (0, 1, 0x7fffffff, 0x80000000, 0xffffffff, 0x87654321)
SHIFTS = (0, 1, 31, 32, 33, 255)


def arm926_case(name, word, flags=0, r0=0x7fffffff, r1=SCRATCH, r2=0x80000001,
                r3=4, r4=0x12345678):
    store = name.startswith(("ST", "SWP"))
    values = (word, flags, r0, r1, r2, r3, r4, int(store))
    return f"CASE({name}, " + ", ".join(f"0x{x:08x}" for x in values) + ")"


def arithmetic_cases(name, rule):
    # Keep the first source distinct from the destination on ARMv5.
    if name.startswith(("Q", "SMLA")):
        for value in (0x7fffffff, 0x80000000):
            yield arm926_case(name, encode(name, rule, RdHi=1), r2=value, r3=value, r4=value)
    for carry in (0, 0x20000000):
        for a, b in zip(INPUTS, reversed(INPUTS)):
            for shift in range(4) if "stype" in rule.fields else (0,):
                word = encode(name, rule, stype=shift, imm5=1, RdHi=1, Rn=2, Rm=3, Rs=1)
                yield arm926_case(name, word, carry, r0=a, r1=1, r2=a, r3=b, r4=a)
        if "Rs" in rule.fields:
            for shift in range(4):
                word = encode(name, rule, stype=shift, Rn=2, Rm=3, Rs=1)
                for amount in SHIFTS:
                    yield arm926_case(name, word, carry, r1=amount, r3=0x80000001)
        if "imm5" in rule.fields:
            for shift in range(4):
                for amount in (0, 31):
                    word = encode(name, rule, stype=shift, imm5=amount)
                    if rule.matches(word):
                        yield arm926_case(name, word, carry, r3=0x80000001)
        if "imm12" in rule.fields:
            for immediate in (0, 1, 0xff, 0x102, 0x480, 0xf01):
                yield arm926_case(name, encode(name, rule, imm12=immediate), carry)


def transfer_cases(name, rule):
    op = name.split("_")[0]
    if op.startswith(("LDM", "STM")):
        for count in (1, 2, 5, 15):
            if "_u_" in name and count == 15:
                continue
            # R14 is the base in the full list, with no write-back.
            registers = {1: 1, 2: 5, 5: 0x3d, 15: 0x7fff}[count]
            for writeback in range(1 if count == 15 or "_u_" in name else 2):
                for before in (0, 1) if "P" in rule.fields else (0,):
                    for up in (0, 1) if "U" in rule.fields else (0,):
                        word = encode(name, rule, Rn=14 if count == 15 else 1,
                                      register_list=registers, W=writeback, P=before, U=up)
                        yield arm926_case(name, word)
            if count == 15 and op.startswith("STM"):
                # A base in the list can be written back when it comes first.
                word = encode(name, rule, Rn=0, register_list=registers, W=1)
                yield arm926_case(name, word, r0=SCRATCH)
        return
    if "_l_" in name:
        # The literal at slot + 8 is aligned for both words of LDRD.
        yield arm926_case(name, encode(name, rule, P=1, W=0, imm12=0, imm4L=0))
        return
    for up in (0, 1):
        offset = 8 if op in ("LDRD", "STRD") else 4
        for shift in range(4) if "stype" in rule.fields else (0,):
            word = encode(name, rule, Rn=4 if offset == 8 else 1, U=up, stype=shift,
                          imm5=1, imm12=offset, imm4L=offset)
            index = (2, 8, 8, 8)[shift] if "stype" in rule.fields else offset
            yield arm926_case(name, word, r3=index, r4=SCRATCH)
        if "stype" in rule.fields:
            yield arm926_case(name, encode(name, rule, U=up, stype=3, imm5=0), r3=8)


def status_cases(name, rule):
    for saved in (0, 1):
        if name.startswith("MRS"):
            yield arm926_case(name, encode(name, rule, R=saved), 0xb8000000)
            continue
        for mask in range(16):
            if not mask and "Rn" in rule.fields:
                continue
            word = encode(name, rule, R=saved, mask=mask, imm12=0xd3)
            yield arm926_case(name, word, r0=0xa80000d3)
            if "imm12" in rule.fields and mask == 8:
                yield arm926_case(name, encode(name, rule, R=saved, mask=mask, imm12=0x4a8))


def arm926_programs(narrow, wide, arm):
    for name, rule in arm:
        op = name.split("_")[0]
        # The harness stays in ARM state and never takes an exception.
        if op.rstrip("2") in ("SVC", "UDF", "BKPT", "MCR", "MRC", "MCRR", "MRRC", "LDC", "STC", "CDP"):
            continue
        if name == "BL_i_A2":
            continue
        if "_e_" in name:
            # The exception return loads PC from the scratch area and
            # restores the SVC status prepared by the harness.
            for before in (0, 1):
                for up in (0, 1):
                    for writeback in (0, 1):
                        word = encode(name, rule, Rn=1, register_list=5, W=writeback, P=before, U=up)
                        yield arm926_case(name, word)
        elif op.startswith(("LDR", "STR", "LDM", "STM")):
            yield from transfer_cases(name, rule)
        elif op in ("MRS", "MSR"):
            yield from status_cases(name, rule)
        elif op in ("BX", "BXJ", "BLX", "B", "BL"):
            yield arm926_case(name, encode(name, rule, imm24=1), r3=0x1100c)
        elif op in ("SWP", "SWPB"):
            yield arm926_case(name, encode(name, rule, cond=14, Rn=1))
        elif op in ("PLD", "ADR"):
            yield arm926_case(name, encode(name, rule))
        else:
            yield from arithmetic_cases(name, rule)
    for cond in range(16):
        for flags in (0, 0xf0000000, 0xa0000000, 0x50000000, 0x90000000, 0x60000000):
            word = (cond << 28) | 0x02800001 if cond != 15 else 0xf5d1f000
            yield arm926_case("conditions", word, flags)
