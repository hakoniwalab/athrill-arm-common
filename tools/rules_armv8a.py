"""Decoder rules for Armv8.0-A in AArch64 state, as the Cortex-A72 of the
Raspberry Pi 4 (BCM2711) implements it.

FEATURES are the architecture features this processor has. The BCM2711 has
no Cryptographic Extension (FEAT_AES, FEAT_SHA1, FEAT_SHA256 are left out).
"""

PROFILE = "Armv8.0-A (Cortex-A72)"

FEATURES = {
    "FEAT_FP", "FEAT_AdvSIMD", "FEAT_CRC32",
}

# All processors share the decoder. The executor makes these instructions
# undefined on processors other than the Cortex-A76.
CORTEX_A76_FEATURES = {"FEAT_LRCPC", "FEAT_LSE"}

# Groups with nothing in them for this processor; left out as a whole.
NOT_IN_GROUPS = {"sve", "sme"}

# Prefetch hints of a newer feature lie in PRFM's own encodings: a processor
# without the feature executes them as PRFM of an unallocated operation,
# which does nothing.
EXECUTED_AS = {"RPRFM_R_ldst_regoff": "PRFM_P_ldst_regoff"}

# ---------------------------------------------------------------------------
# System registers (generate_a64_sysreg.py)
# ---------------------------------------------------------------------------

# Features only the system registers' conditions name.
SYSTEM_FEATURES = {
    "FEAT_AA64", "FEAT_AA64EL0", "FEAT_AA64EL1", "FEAT_AA64EL2", "FEAT_AA32", "FEAT_AA32EL0", "FEAT_AA32EL1", "FEAT_AA32EL2",
    "FEAT_EL0", "FEAT_EL1", "FEAT_EL2", "FEAT_PMUv3", "FEAT_Debugv8", "FEAT_DoubleLock", "FEAT_ASID16",
}

# Names the data gives without a feature condition, of newer architectures.
NOT_REGISTERS = set()

# How many of the numbered registers there are.
NUMBERED = {
    "DBGBCR<n>_EL1": 6, "DBGBVR<n>_EL1": 6, "DBGWCR<n>_EL1": 4, "DBGWVR<n>_EL1": 4,
    "PMEVCNTR<n>_EL0": 6, "PMEVTYPER<n>_EL0": 6,
}
CONSTANTS = {"NUM_BREAKPOINTS": 6, "NUM_WATCHPOINTS": 4}

# An ID register whose access rule the unallocated ID encodings share.
ID_LIKE = [3, 0, 0, 6, 0]	# ID_AA64ISAR0_EL1

# Name: ([op0, op1, CRn, CRm, op2], writable), from the Cortex-A72 Technical
# Reference Manual's register summary.
IMPLEMENTATION_DEFINED = {
    "L2CTLR_EL1": ([3, 1, 11, 0, 2], True),
    "L2ECTLR_EL1": ([3, 1, 11, 0, 3], True),
    "L2ACTLR_EL1": ([3, 1, 15, 0, 0], True),
    "CPUACTLR_EL1": ([3, 1, 15, 2, 0], True),
    "CPUECTLR_EL1": ([3, 1, 15, 2, 1], True),
    "CPUMERRSR_EL1": ([3, 1, 15, 2, 2], True),
    "L2MERRSR_EL1": ([3, 1, 15, 2, 3], True),
    "CBAR_EL1": ([3, 1, 15, 3, 0], False),
}

# Registers whose bits differ from what the data gives, which describes the
# current architecture: the bits Armv8.0 defines, and none for the registers
# the Cortex-A72 reserves; and HCR_EL2.RW is fixed with AArch64-only EL1,
DEFINED_BITS = {
    "ACTLR_EL1": 0,
    "ACTLR_EL2": 0,
    "AFSR0_EL1": 0,
    "AFSR1_EL1": 0,
    "AFSR0_EL2": 0,
    "AFSR1_EL2": 0,
    "AMAIR_EL1": 0,
    "AMAIR_EL2": 0,
    "HACR_EL2": 0,
    "HCR_EL2": 0x37FFFFFFF,
    "ESR_EL1": 0xFFFFFFFF,
    "ESR_EL2": 0xFFFFFFFF,
    "TCR_EL1": 0x77FFFFFFBF,
    "FPCR": 0x07F70000,         # no trapped floating-point exceptions
}
# and the ones it reserves as one, some of which have a meaning by now.
ONES = {
    "SCTLR_EL1": 0x30D00800,
    "SCTLR_EL2": 0x30C50830,
    "CPTR_EL2": 0x33FF,
    "HCR_EL2": 0x80000000,
}
