"""A32 on the ARM926EJ-S. Only the listed operations exist in this profile."""
import re

import aarch32_glue as glue
from generate_aarch32 import Rule
from generate_aarch32_insn_tests import arm926_programs as programs

TARGET = "ARM926"
THUMB = VFP = JIT = DECODER_TESTS = False
TEST = "test/insn"
INCLUDES = ["arm_exec.h"]
HEADERS = ("arith logic move branch load store multiple swap bitfield multiply "
           "dsp_multiply").split()
FEATURES = NEON = SKIP = set()

OPERATIONS = set(("B BL BX BLX BXJ CLZ ADR SVC BKPT UDF PLD MRS MSR "
                  "QADD QSUB QDADD QDSUB "
                  "LDR STR LDRB STRB LDRH STRH LDRSB LDRSH LDRD STRD "
                  "LDRT STRT LDRBT STRBT LDM STM LDMDA STMDA LDMDB STMDB LDMIB STMIB").split())
DATA_PROCESSING = set(glue.DP) - {"ORN"}
MULTIPLY = {"MUL", "MLA", "UMULL", "UMLAL", "SMULL", "SMLAL"}
OPERATIONS.update(DATA_PROCESSING | MULTIPLY)
OPERATIONS.update(op + "S" for op in (DATA_PROCESSING - glue.TESTS) | MULTIPLY)


def accept(name):
    op = name.split("_")[0]
    if name in ("MOV_i_A2", "MRS_br_A1_AS", "MSR_br_A1_AS"):
        return False
    return op in OPERATIONS or re.fullmatch(r"SM(UL|LA|LAL)[BT]{2}|SM(UL|LA)W[BT]", op) is not None


def legacy_rules():
    predicated = [(0xF0000000, 0xF0000000)]
    registers = {"cond": (28, 4), "Rn": (16, 4), "Rt": (12, 4), "Rm": (0, 4)}
    for name, value in (("SWP_A1", 0x01000090), ("SWPB_A1", 0x01400090)):
        yield name, Rule.manual(0x0FF00FF0, value, registers, predicated)

    # CP10 and CP11 are reserved for floating point. The unconditional
    # space has the v5 coprocessor forms but not the v6 MCRR2/MRRC2.
    exclusions = predicated + [(0xE00, 0xA00)]
    for name, mask, value in (
        ("MCRR", 0x0FF00000, 0x0C400000), ("MRRC", 0x0FF00000, 0x0C500000),
        ("LDC", 0x0E100000, 0x0C100000), ("STC", 0x0E100000, 0x0C000000),
        ("CDP", 0x0F000010, 0x0E000000), ("MCR", 0x0F100010, 0x0E000010),
        ("MRC", 0x0F100010, 0x0E100010),
    ):
        yield name, Rule.manual(mask, value, exclusions=exclusions)
        if name not in ("MCRR", "MRRC"):
            excluded = [(0xE00, 0xA00)]
            if name in ("LDC", "STC"):
                excluded.append((0x0FE00000, 0x0C400000))
            yield name + "2", Rule.manual(mask | 0xF0000000, value | 0xF0000000, exclusions=excluded)


def arm_rules(rules):
    selected = list(legacy_rules())
    for name, rule in rules:
        # Keep the reserved fields fixed. In particular a banked MSR
        # must not fall through to an ordinary status register write.
        rule.mask |= rule.fixed
        rule.value |= rule.base
        if name == "MSR_i_A1_AS":
            # The later hint space is an MSR with no fields selected.
            rule.exclusions = [(0xF0000000, 0xF0000000)]
        if name == "BKPT_A1":
            rule.mask |= 0xF0000000
            rule.value |= 0xE0000000
        if name.startswith("LDR") and "_l_" in name:
            rule.mask |= 0x01200000
            rule.value |= 0x01000000
        selected.append((name, rule))
    return selected


def handler(name, width, fields):
    op = name.split("_")[0]
    if op in ("SWP", "SWPB"):
        return glue.pseudo("ls_swap", op, {"Rn": "Rn", "Rt": "Rt", "Rm": "Rm"},
                           checks=["Rn == 15U || Rt == 15U || Rm == 15U || Rn == Rt || Rn == Rm"])
    if op.rstrip("2") in ("MCR", "MRC", "MCRR", "MRRC", "CDP", "LDC", "STC"):
        return ["return arm926_coprocessor(core, insn);"]
    if op in ("SVC", "BKPT", "UDF"):
        return [f"return arm926_{op.lower()}(core, insn);"]
    if op == "MRS":
        return [*glue.check("Rd == 15U"), "return arm926_mrs(core, Rd, R);"]
    if op == "MSR":
        if "imm12" in fields:
            return ["return arm926_msr(core, R, mask, ARMExpandImm(imm12));"]
        return [*glue.check("Rn == 15U || !mask"), "return arm926_msr(core, R, mask, ArmR(core, Rn));"]
    if name.startswith(("LDM_u_", "STM_u_", "LDM_e_")):
        return ["return arm926_multiple(core, insn);"]
    if op.rstrip("S") in ("MUL", "MLA"):
        return [*glue.check("Rd == Rn"), *glue.handler(name, width, fields)]
    if op.rstrip("S") in MULTIPLY:
        return [*glue.check("RdLo == Rn || RdHi == Rn"), *glue.handler(name, width, fields)]
    if op.endswith("S") and op[:-1] in glue.DP and "_rr_" not in name:
        return glue.data_processing(name, width, fields, exception_return=True)
    return glue.handler(name, width, fields)
