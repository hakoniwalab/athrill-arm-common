#!/usr/bin/env python3
"""Cross-check a generated A64 decoder (generate_a64_decoder.py) against GNU
objdump and llvm-objdump.

The words are random operands in every instruction of the decoder (SAMPLES
each) and RANDOM words of any kind, from a fixed seed. The decoder's own C
code names them. llvm-objdump is told the processor, so it also says which
words are undefined on it; GNU objdump knows every extension and is compared
on the words the decoder accepts.

LLVM accepts MRS and MSR with op0 = 0, which no system register has (Arm's
data and the processor: undefined): "ONLY LLVM KNOWS IT" is these.

A word the decoder takes for an instruction with an operand combination that
is reserved (the instruction's own decode pseudo-code makes it undefined, for
example UBFM with N != sf) is not a decoder difference: the executor checks
it. These are counted by instruction, for the caller to look at.

Usage:
  python crosscheck_a64_decoder.py make <decoder dir> <work dir>
  (then in the toolchain image, in <work dir>: python3 disassemble.py)
  python crosscheck_a64_decoder.py check <decoder dir> <work dir> [--list]
"""
import collections
import os
import random
import re
import subprocess
import sys

SEED = 20261223
SAMPLES = 60
RANDOM = 200000

DUMP_C = """
#include "a64_decode.h"
#include <stdio.h>
int main(void)
{
	uint32_t insn;
	while (fread(&insn, sizeof(insn), 1, stdin) == 1) {
		puts(a64_decode_names[a64_decode(insn)]);
	}
	return 0;
}
"""

# Runs in the toolchain image. GNU objdump 2.42 aborts (an assertion in
# aarch64-dis.c) on some reserved words, so the words go to it in pieces and
# a piece that fails is halved until the word is found; that word is written
# as "(objdump aborts)".
# llvm-objdump is told the Raspberry Pi 4's processor: a Cortex-A72 without
# the Cryptographic Extension.
SCRIPT = r"""
import concurrent.futures, os, re, subprocess, tempfile
PIECE = 4000
words = open("words.bin", "rb").read()
LINE = re.compile(r"^\s*(?:[0-9a-f]+:)?\s*([0-9a-f]{8})\s+(.*)$")

def run(command, start, stop):
    with tempfile.TemporaryDirectory() as d:
        open(d + "/w.bin", "wb").write(words[4 * start:4 * stop])
        subprocess.run(["aarch64-linux-gnu-objcopy", "-I", "binary", "-O", "elf64-littleaarch64", "-B", "aarch64",
                        "--rename-section", ".data=.text,alloc,load,readonly,contents,code",
                        d + "/w.bin", d + "/w.elf"], check=True)
        r = subprocess.run(command + [d + "/w.elf"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    lines = [m.group(1) + " " + m.group(2).strip() for m in map(LINE.match, r.stdout.split("\n")) if m]
    if r.returncode == 0 and len(lines) == stop - start:
        return lines
    if stop - start == 1:
        return [words[4 * start:4 * stop][::-1].hex() + " (objdump aborts)"]
    middle = (start + stop) // 2
    return run(command, start, middle) + run(command, middle, stop)

TOOLS = {
    "llvm.txt": ["llvm-objdump", "-d", "-z", "--mcpu=cortex-a72", "--mattr=-aes,-sha2,-crypto", "-M", "no-aliases",
                 "--no-leading-addr"],
    "gnu.txt": ["aarch64-linux-gnu-objdump", "-D", "-z", "-M", "no-aliases"],
}
count = len(words) // 4
with concurrent.futures.ThreadPoolExecutor(4) as pool:
    jobs = {name: [pool.submit(run, command, i, min(i + PIECE, count)) for i in range(0, count, PIECE)]
            for name, command in TOOLS.items()}
    for name, parts in jobs.items():
        with open(name, "w") as f:
            for part in parts:
                f.write("\n".join(part.result()) + "\n")
"""


def instruction_bits(source):
    """{instruction: (mask, match)} from the decoder's own tests."""
    leaves = {}
    for mask, match, name in re.findall(
            r"if \(\(\(?insn & 0x([0-9A-F]{8})U\) == 0x([0-9A-F]{8})U\)[^\n]*\{\n\t\treturn A64_(\w+);", source):
        leaves[name] = (int(mask, 16), int(match, 16))
    return leaves


def make(decoder, work):
    leaves = instruction_bits(open(os.path.join(decoder, "a64_decode.c")).read())
    rng = random.Random(SEED)
    words = []
    for mask, match in leaves.values():
        for _ in range(SAMPLES):
            words.append((rng.getrandbits(32) & ~mask & 0xFFFFFFFF) | match)
    words += [rng.getrandbits(32) for _ in range(RANDOM)]
    os.makedirs(work, exist_ok=True)
    with open(os.path.join(work, "words.bin"), "wb") as f:
        f.write(b"".join(w.to_bytes(4, "little") for w in words))
    with open(os.path.join(work, "disassemble.py"), "w") as f:
        f.write(SCRIPT)
    print("%d words, %d instructions" % (len(words), len(leaves)))


def decoder_names(decoder, work):
    source = os.path.join(work, "decode_dump.c")
    program = os.path.join(work, "decode_dump")
    with open(source, "w") as f:
        f.write(DUMP_C)
    subprocess.run(["cc", "-O1", "-I", decoder, "-o", program, source, os.path.join(decoder, "a64_decode.c")], check=True)
    with open(os.path.join(work, "words.bin"), "rb") as f:
        return subprocess.run([program], stdin=f, stdout=subprocess.PIPE, check=True).stdout.decode().split()


def disassembly(path):
    return [(int(line[:8], 16), line[9:].strip()) for line in open(path)]


def mnemonic(text):
    word = text.split()[0] if text else ""
    return re.sub(r"\..*", "", word).upper()


# Names the disassemblers print, even without aliases, for another
# instruction's encodings.
PRINTED_AS = {
    "MOVN": {"MOV"}, "MOVZ": {"MOV"}, "ORR": {"MOV"}, "DUP": {"MOV"}, "INS": {"MOV"}, "UMOV": {"MOV"},
    "SBFM": {"SBFX", "SBFIZ", "SXTB", "SXTH", "SXTW", "ASR"},
    "UBFM": {"UBFX", "UBFIZ", "UXTB", "UXTH", "LSL", "LSR"},
    "BFM": {"BFI", "BFXIL"},
    "LSLV": {"LSL"}, "LSRV": {"LSR"}, "ASRV": {"ASR"}, "RORV": {"ROR"},
    "NOP": {"HINT"}, "YIELD": {"HINT"}, "WFE": {"HINT"}, "WFI": {"HINT"}, "SEV": {"HINT"}, "SEVL": {"HINT"},
    "CSDB": {"HINT"},
}


def same_name(ours, printed):
    """printed is the instruction, one of its aliases, or its upper-half
    form (SADDL2 of SADDL)."""
    return printed in (ours, ours + "2") or printed in PRINTED_AS.get(ours, ())


def is_undefined(text):
    return text.startswith(("<unknown>", ".inst", "udf", ".word")) or "undefined" in text


def check(decoder, work, listing):
    names = decoder_names(decoder, work)
    raw = open(os.path.join(work, "words.bin"), "rb").read()
    words = [int.from_bytes(raw[i:i + 4], "little") for i in range(0, len(raw), 4)]
    llvm = disassembly(os.path.join(work, "llvm.txt"))
    gnu = disassembly(os.path.join(work, "gnu.txt"))
    for name, lines in (("llvm-objdump", llvm), ("GNU objdump", gnu)):
        if [w for w, _ in lines] != words:
            sys.exit("%s: %d lines for %d words" % (name, len(lines), len(words)))
    classes = collections.defaultdict(collections.Counter)
    examples = {}
    for word, name, (_, l), (_, g) in zip(words, names, llvm, gnu):
        ours = name.split("_")[0]
        if name == "UNDEFINED":
            kind = "both undefined" if is_undefined(l) else "ONLY LLVM KNOWS IT"
            key = mnemonic(l)
        elif is_undefined(l):
            kind = "reserved operands (LLVM: undefined)" if is_undefined(g) else "ONLY LLVM UNDEFINED"
            key = name
        elif is_undefined(g) and same_name(ours, mnemonic(l)):
            kind, key = "GNU undefined, LLVM the same (should-be bits)", name
        elif not same_name(ours, mnemonic(l)) or not (same_name(ours, mnemonic(g)) or "aborts" in g):
            kind = "OTHER NAME"
            key = "%s / LLVM %s / GNU %s" % (name, mnemonic(l), mnemonic(g))
        else:
            kind, key = "same", name
        classes[kind][key] += 1
        examples.setdefault((kind, key), "%08x  %s | %s" % (word, l, g))
    for kind, counter in sorted(classes.items()):
        print("%-40s %7d words, %4d instructions" % (kind, sum(counter.values()), len(counter)))
        if listing and kind not in ("same", "both undefined"):
            for key, n in counter.most_common():
                print("    %6d %-60s %s" % (n, key, examples[(kind, key)]))


if __name__ == "__main__":
    if len(sys.argv) >= 4 and sys.argv[1] == "make":
        make(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 4 and sys.argv[1] == "check":
        check(sys.argv[2], sys.argv[3], "--list" in sys.argv)
    else:
        sys.exit(__doc__)
