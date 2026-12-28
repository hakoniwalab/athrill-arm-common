"""AArch32 on the Cortex-A53."""
import aarch32_glue
from aarch32_glue import check, flag, is_arm
from generate_aarch32_insn_tests import generate as programs

TARGET = "ARMV8A"
THUMB = VFP = JIT = DECODER_TESTS = True
TEST = "test/aarch32"
INCLUDES = ["thumb_exec.h", "arm_common/a64_pseudo_system.h", "aarch32_neon.h"]
HEADERS = ("arith logic move branch load store multiple exclusive extend bitfield multiply "
           "parallel saturate dsp_multiply it apsr").split()


FEATURES = {"FEAT_CRC32"}
NEON = {"vldst", "advsimddp", "advsimdls", "simddp", "movsimdgp", "simd_dup_el"}
SKIP = {"movfpgp16", "fp_mov16", "simd_3sameext", "simd3reg_sameext", "fp_extins",
        "fpextins", "tfloatdpmac", "floatdpmac", "tsimd_dotprod", "simd_dotprod"}


def accept(name):
    return not name.startswith(("MCR", "MRC", "MRRC", "LDC", "STC", "CDP"))


def arm_rules(rules):
    return list(rules)


def handler(name, width, fields):
    op = name.split("_")[0]
    arm = is_arm(name)
    if op in ("HLT", "HVC", "SMC", "ERET", "UDF", "DCPS1", "DCPS2", "DCPS3"):
        return ["return STD_E_DECODE;"]
    if name.startswith(("SRS", "RFE", "SUBS_PC_", "LDM_u_", "STM_u_", "LDM_e_", "MRS_br_", "MSR_br_")):
        return ["return STD_E_DECODE;"]
    if op == "SETEND":
        return ["return aarch32_setend(core, E);"]
    if op.startswith("CRC32"):
        size = {"B": 1, "H": 2, "W": 4}[op[-1]]
        poly = "0x82F63B78U" if op.startswith("CRC32C") else "0xEDB88320U"
        return [*check("(Rd == 15U) || (Rn == 15U) || (Rm == 15U)"),
                f"ArmRWrite(core, Rd, A64Crc32(ArmR(core, Rn), ArmR(core, Rm), {size}U, {poly}));",
                "return STD_E_OK;"]
    if op in ("CPS", "CPSID", "CPSIE"):
        checks = [] if arm else ["thumb_in_it(core)"]
        if op != "CPS":
            checks.append("!(A | I | F)")
        if "mode" in fields and name.endswith("_AS") and op != "CPS":
            checks.append("mode != 0U")
        return [*(line for condition in checks for line in check(condition)), "return STD_E_OK;"]
    if op in ("WFI", "WFE"):
        return [f"return aarch32_wait(core, {flag(op == 'WFE')});"]
    if op in ("SEV", "SEVL"):
        return [f"return a64_pseudo_{op.lower()}(core);"]
    if op == "BKPT":
        imm = "(imm12 << 4U) | imm4" if arm else "imm8"
        return [f"return a64_breakpoint(core, A64_EC_BKPT32, {imm});"]
    if op == "SVC":
        imm = "imm24 & 0xFFFFU" if arm else "imm8"
        return [f"return aarch32_svc(core, {imm});"]
    if op == "IT":
        return ["return thumb_it(core, firstcond, mask);"]
    if op == "MRS":
        return [*check("R || (Rd == 15U)"), "ArmRWrite(core, Rd, ArmAPSR(core) | core->reg.pstate.mode);",
                "return STD_E_OK;"]
    if op == "MSR":
        value = "ARMExpandImm(imm12)" if "imm12" in fields else "ArmR(core, Rn)"
        invalid = "R || !mask" if "imm12" in fields else "R || (Rn == 15U) || !mask"
        return [*check(invalid), f"ArmWriteAPSRFields(core, {value}, mask >> 2U);", "return STD_E_OK;"]
    if op in ("DMB", "DSB", "ISB", "SSBB", "PSSBB"):
        return ["__atomic_thread_fence(__ATOMIC_SEQ_CST);", "return STD_E_OK;"]
    if op == "CLREX":
        return ["return arm_pseudo_clrex(core, ARM_COND_AL);"]
    return aarch32_glue.handler(name, width, fields)
