"""Decoder rules for Armv8.0-A in AArch64 state, as the Cortex-A72 of the
Raspberry Pi 4 (BCM2711) implements it.

FEATURES are the architecture features this processor has: an instruction
whose decode condition asks for another feature is undefined. The BCM2711 has
no Cryptographic Extension (FEAT_AES, FEAT_SHA1, FEAT_SHA256 are left out).
"""

PROFILE = "Armv8.0-A (Cortex-A72)"

FEATURES = {
    "FEAT_FP", "FEAT_AdvSIMD", "FEAT_CRC32",
}

# Groups with nothing in them for this processor; left out as a whole.
NOT_IN_GROUPS = {"sve", "sme"}

# Prefetch hints of a newer feature lie in PRFM's own encodings: a processor
# without the feature executes them as PRFM of an unallocated operation,
# which does nothing.
EXECUTED_AS = {"RPRFM_R_ldst_regoff": "PRFM_P_ldst_regoff"}
