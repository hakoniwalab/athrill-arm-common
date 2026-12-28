#!/usr/bin/env python3
"""Generate AArch32 decoders, executors and tests from AARCHMRS."""
import hashlib
from itertools import groupby
import json
import sys

import aarchmrs
import aarch32_glue
import aarch32_jit
import aarch32_neon
import aarch32_vfp
import generate_aarch32_insn_tests

PACKAGE = "AARCHMRS_OPENSOURCE_A_profile_FAT-2026-09"
SHA = "ef75f3ec02df1b9b9c0612f4ea259d6710ac3de686b097d8f9c83d1d97aa800a"
def bits(encoding, canonical=False):
    mask = value = 0
    for field in encoding["values"]:
        pattern = aarchmrs.strip(field["value"]["value"]) if canonical else aarchmrs.decode_pattern(field)
        m, v = aarchmrs.mask_match(pattern, field["range"]["start"])
        mask |= m
        value |= v
    return mask, value


def patterns(node, fields):
    """A conjunction of field matches, including slices of inherited fields."""
    if node["_type"] == "AST.BinaryOp" and node["op"] == "&&":
        yield from patterns(node["left"], fields)
        yield from patterns(node["right"], fields)
        return
    if node["op"] not in ("==", "IN"):
        raise ValueError(node)
    start, width = aarchmrs.ConditionToC(fields).operand(node["left"])
    values = node["right"].get("values", [node["right"]])
    if len(values) != 1:
        raise ValueError(node)
    pattern = aarchmrs.strip(values[0]["value"])
    assert len(pattern) == width
    yield aarchmrs.mask_match(pattern, start)


def conditions(node, fields, features):
    known = aarchmrs.known_condition(node, features)
    if known is True:
        return
    if node.get("op") == "&&":
        yield from conditions(node["left"], fields, features)
        yield from conditions(node["right"], fields, features)
        return
    if node["op"] == "!=":
        yield False, *next(patterns(dict(node, op="=="), fields))
        return
    if node["op"] == "IN" and len(node["right"]["values"]) > 1:
        start, width = aarchmrs.ConditionToC(fields).operand(node["left"])
        allowed = {int(aarchmrs.strip(v["value"]), 2) for v in node["right"]["values"]}
        for value in range(1 << width):
            if value not in allowed:
                yield False, ((1 << width) - 1) << start, value << start
        return
    if node["op"] == "!":
        expr = node["expr"]
        if expr.get("op") == "IN" and len(expr["right"]["values"]) > 1:
            for value in expr["right"]["values"]:
                yield False, *next(patterns(dict(expr, op="==", right=value), fields))
            return
        mask = value = 0
        for m, v in patterns(node["expr"], fields):
            mask |= m
            value |= v
        yield False, mask, value
        return
    for m, v in patterns(node, fields):
        yield True, m, v


class Rule:
    def __init__(self, node, tests, neon=False):
        self.neon = neon
        self.mask, self.value = bits(node["encoding"])
        self.fixed, self.base = bits(node["encoding"], True)
        self.fields = {v["name"]: (v["range"]["start"], v["range"]["width"])
                       for v in node["encoding"]["values"]
                       if "name" in v and "x" in v["value"]["value"]}
        self.exclusions = []
        if neon and "sz" in self.fields:
            # The half-precision members require FEAT_FP16.
            bit = 1 << self.fields["sz"][0]
            self.mask |= bit
        if neon and node["name"].startswith(("VMUL_i_", "VMULL_i_")):
            # Only the byte polynomial forms are available.
            op = 1 << self.fields["op"][0]
            for key in ("size", "U"):
                if key in self.fields:
                    start, width = self.fields[key]
                    for bit in range(start, start + width):
                        self.exclusions.append((op | (1 << bit), op | (1 << bit)))
        for positive, mask, value in tests:
            if (self.value ^ value) & mask & self.mask:
                if positive:
                    raise ValueError(node["name"])
                continue
            if positive:
                self.mask |= mask
                self.value |= value
            elif (mask, value) not in self.exclusions:
                self.exclusions.append((mask, value))

    @classmethod
    def manual(cls, mask, value, fields=None, exclusions=()):
        rule = cls.__new__(cls)
        rule.neon = False
        rule.mask = rule.fixed = mask
        rule.value = rule.base = value
        rule.fields = fields or {}
        rule.exclusions = list(exclusions)
        return rule

    def matches(self, word):
        return word & self.mask == self.value and all(word & m != v for m, v in self.exclusions)


def leaves(profile, node, inherited=None, tests=(), parent=(0, 0), neon=False):
    neon = neon or node["name"] in profile.NEON
    if node["name"] in profile.SKIP or aarchmrs.known_condition(node["condition"], profile.FEATURES) is False:
        return
    fields = dict(inherited or {})
    fields.update(aarchmrs.encoding_fields(node["encoding"]))
    tests = (*tests, *conditions(node["condition"], fields, profile.FEATURES))
    mask, value = bits(node["encoding"])
    if (mask & parent[0], value & parent[0]) != parent:
        raise ValueError(f"Missing parent bits in {node['name']}")
    if node["_type"] == "Instruction.Instruction":
        if not profile.accept(node["name"]):
            return
        yield node["name"], Rule(node, tests, neon)
        return
    for child in node["children"]:
        yield from leaves(profile, child, fields, tests, (mask, value), neon)
    if profile.THUMB and node["name"] == "hints":
        # Unallocated hints use the same executor as the explicit NOP.
        yield "NOP_T2", Rule(node, tests)


def decode(word, rules):
    return next((name for name, rule in rules if rule.matches(word)), "UNDEFINED")


def narrow(rules):
    table = ["UNDEFINED"] * 65536
    for name, rule in reversed(rules):
        # Enumerate all subsets of the bits the encoding leaves free.
        free = 0xffff & ~rule.mask
        bits = free
        while True:
            word = rule.value | bits
            if rule.matches(word):
                table[word] = name
            if bits == 0:
                break
            bits = (bits - 1) & free
    for word in range(0xe800, 65536):
        table[word] = "WIDE"
    for word in range(0xbf00, 0xc000, 16):
        if table[word] == "UNDEFINED":
            table[word] = "NOP_T1"
    return table


def emit_narrow(table, ids):
    blocks = []
    level = []
    for start in range(0, len(table), 256):
        block = tuple(ids[name] for name in table[start:start + 256])
        if block not in blocks:
            blocks.append(block)
        level.append(blocks.index(block))

    def lines(values, indent):
        for start in range(0, len(values), 16):
            yield indent + " ".join(f"{n}," for n in values[start:start + 16])

    out = ["static const uint8_t level[256] = {", *lines(level, "\t"), "};", "",
           "static const uint8_t blocks[][256] = {"]
    for block in blocks:
        out.extend(["\t{", *lines(block, "\t\t"), "\t},"])
    out.extend(["};", "", "ThumbId thumb_decode16(uint16_t insn)", "{",
                "\treturn (ThumbId)blocks[level[insn >> 8]][insn & 0xFFU];", "}", ""])
    return out


def emit_wide(rules, decoder):
    out = [f"{decoder}Id {decoder.lower()}_decode32(uint32_t insn)", "{"]
    if decoder == "Arm":
        out.extend(["\tuint32_t group = (insn >> 24U) & 15U;", "",
                    "\tif ((insn >> 28U) == 15U) {", "\t\tgroup += 16U;", "\t}",
                    "\tswitch (group) {"])
        # The condition field selects the unconditional space or one of the
        # predicated encodings. Keep the full condition test in each leaf.
        prefixes = [0xe0 + i for i in range(32)]
    else:
        out.append("\tswitch (insn >> 24U) {")
        prefixes = range(256)
    for index, high in enumerate(prefixes):
        group = [(name, rule) for name, rule in rules
                 if (high << 24) & rule.mask == rule.value & 0xff000000
                 and not any(mask == 0xf0000000 and value == (high << 24) & mask
                             for mask, value in rule.exclusions)]
        if not group:
            continue
        out.append(f"\tcase 0x{index:02X}U:")
        for name, rule in group:
            checks = [f"((insn & 0x{mask:08X}U) {'==' if i == 0 else '!='} 0x{value:08X}U)"
                      for i, (mask, value) in enumerate([(rule.mask, rule.value), *rule.exclusions])]
            out.extend(["\t\tif (" + " &&\n\t\t\t".join(checks) + ") {",
                        f"\t\t\treturn {decoder.upper()}_{name};", "\t\t}"])
        out.append("\t\tbreak;")
    out.extend(["\tdefault:", "\t\tbreak;", "\t}", f"\treturn {decoder.upper()}_UNDEFINED;", "}", ""])
    return out


def generate_decoder(root, profile, decoder, rules, table, banner, narrow_rules=()):
    thumb = decoder == "Thumb"
    prefix = decoder.upper()
    stem = decoder.lower()
    names = list(dict.fromkeys(["UNDEFINED", *(["WIDE"] if thumb else []), *table,
                                *(name for name, _ in rules)]))
    ids = {name: i for i, name in enumerate(names)}
    guard = f"ATHRILL_{profile.TARGET}_{prefix}_DECODE_H"
    header = [banner, f"#ifndef {guard}", f"#define {guard}", "", "#include <stdint.h>", "", "typedef enum {"]
    header.extend(f"\t{prefix}_{name}," for name in names)
    header.extend([f"\t{prefix}_ID_NUM", f"}} {decoder}Id;", ""])
    source = [banner, f'#include "{stem}_decode.h"', ""]
    tests = [banner]
    if thumb:
        assert max(ids[name] for name in table) < 256
        header.append("ThumbId thumb_decode16(uint16_t insn);")
        source.extend(emit_narrow(table, ids))
        tests.append("static const struct { uint16 first, last; ThumbId id; } narrow_cases[] = {")
        for name, run in groupby(enumerate(table), key=lambda item: item[1]):
            words = list(run)
            tests.append(f"\t{{ 0x{words[0][0]:04X}U, 0x{words[-1][0]:04X}U, THUMB_{name} }},")
        tests.extend(["};", ""])
    header.extend([f"{decoder}Id {stem}_decode32(uint32_t insn);", "", "#endif", ""])
    source.extend(emit_wide(rules, decoder))
    if profile.DECODER_TESTS:
        tests.append(f"static const struct {{ uint32 word; {decoder}Id id; }} {stem}_cases[] = {{")
        for name, rule in rules:
            if rule.neon:
                word = next(aarch32_neon.words(name, rule))[0]
            elif aarch32_vfp.is_vfp(name):
                word = aarch32_vfp.encode(name, rule)
            else:
                word = generate_aarch32_insn_tests.encode(name, rule)
            if name == "NOP_T2" and rule.fields:
                word |= 0x60
            actual = decode(word, rules)
            if actual != name:
                sys.exit(f"{name} gave {word:08x} ({actual})")
            tests.append(f"\t{{ 0x{word:08X}U, {prefix}_{name} }},")
            for mask, value in rule.exclusions:
                other = (word & ~mask) | value
                tests.append(f"\t{{ 0x{other:08X}U, {prefix}_{decode(other, rules)} }},")
        tests.extend(["};", ""])
    yield root / "src/cpu/decoder" / f"{stem}_decode.h", header
    yield root / "src/cpu/decoder" / f"{stem}_decode.c", source
    if profile.DECODER_TESTS:
        yield root / profile.TEST / f"{stem}_cases.inc", tests
    fields = {name: rule.fields for name, rule in [*narrow_rules, *rules]}
    neon = {name for name, rule in rules if rule.neon}
    yield root / f"src/cpu/exec/{stem}_gen.c", aarch32_glue.generate(
        profile, decoder, names, set(table), fields, banner, neon)
    if profile.JIT:
        yield root / f"src/cpu/jit/{stem}_jit_gen.c", aarch32_jit.generate(
            profile, decoder, names, set(table), fields, banner, neon)


def generate(root, profile, path):
    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != SHA:
        sys.exit("Expected the Instructions.json used for the A64 decoder")
    trees = {tree["name"]: tree for tree in json.loads(raw)["instructions"]}
    banner = ("/* Generated by tools/generate_aarch32.py. Do not edit.\n"
              + aarchmrs.NOTICE.format(package=PACKAGE, sha256=SHA) + "\n */")
    narrow_rules = []
    wide = []
    if profile.THUMB:
        for group in trees["T32"]["children"]:
            rules = narrow_rules if group["encoding"]["width"] == 16 else wide
            rules.extend(leaves(profile, group))
        yield from generate_decoder(root, profile, "Thumb", wide, narrow(narrow_rules), banner, narrow_rules)
    arm = profile.arm_rules(leaves(profile, trees["A32"]))
    yield from generate_decoder(root, profile, "Arm", arm, [], banner)
    if not profile.TEST:
        return
    test = root / profile.TEST

    def integer(rules):
        return [(name, rule) for name, rule in rules
                if not rule.neon and not (profile.VFP and aarch32_vfp.is_vfp(name))]

    programs = profile.programs(narrow_rules, integer(wide), integer(arm))
    yield test / "insn_cases.inc", [banner, *programs, ""]
    if profile.VFP:
        yield test / "vfp_cases.inc", [banner, *aarch32_vfp.programs(arm, wide), ""]
    if profile.NEON:
        yield test / "neon_cases.inc", [banner, *aarch32_neon.programs(arm, wide), ""]


def generate_files(root, profile, args):
    for path, lines in generate(root, profile, args.instructions):
        data = "\n".join(lines).encode()
        if args.check:
            if not path.exists() or path.read_bytes() != data:
                sys.exit(f"Out of date: {path}")
        else:
            path.write_bytes(data)
