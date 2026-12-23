#!/usr/bin/env python3
"""Generate the system registers of an Athrill A64 target from Arm's
machine-readable architecture data (AARCHMRS, Registers.json).

The data gives, for every MRS, MSR (register), MSR (immediate) and SYS
encoding, what an access does at each exception level: undefined, trapped to
EL1 or EL2 by a control bit, or executed. Each of these rules becomes a C
function; registers with the same rule share it. What the access does when it
is executed is the pseudo-code's part (a64_pseudo_system.h).

The rules file (rules_<name>.py) gives the processor: its architecture
features, the number of the numbered registers, and its implementation
defined registers. The processor has EL0 to EL2 in one security state, no
EL3 and no virtualization host extension.

Usage:
  python generate_a64_sysreg.py <rules> <Registers.json> <package name> <output dir>
writes <output dir>/a64_sysreg.h and a64_sysreg.c.
"""
import hashlib
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from aarchmrs import NOTICE, load_rules, mask_match, strip  # noqa: E402

ENCODING_FIELDS = (("op0", 14, 2), ("op1", 11, 3), ("CRn", 7, 4), ("CRm", 3, 4), ("op2", 0, 3))
READ = "A64.MRS"
WRITES = ("A64.MSRregister", "A64.MSRimmediate", "A64.DC", "A64.IC", "A64.AT", "A64.TLBI")
MASK64 = (1 << 64) - 1

# Functions of the data's conditions that are constant for the processor.
CONSTANT_FUNCTIONS = {
    "ELIsInHost": False, "EffectivelyAtEL0InHost": False, "EL2Enabled": True, "ELUsingAArch32": False,
    "HaltingAllowed": False, "Halted": False, "HaveELUsingSecurityState": False,
    "IsHCRXEL2Enabled": False, "IsSCTLR2EL1Enabled": False,
    "ImpDefBool": True,		# "<ID register> trapped by HCR_EL2.TID3"
    "IsZero": True,		# of an ID register the processor does not define
    "AArch64_CanTrapDC": True, "AArch64_CanTrapIC": True,	# there are caches
    "AArch64_TreatDCAsNOP": False, "AArch64_TreatICAsNOP": False,
}
CONSTANT_VALUES = {"EffectiveHCR_EL2_NVx": "000", "EffectiveHCR_EL2_E2H": "0"}


def pattern_of(node):
    return strip(node["value"])


class Execution(Exception):
    """A condition on a register's value that belongs to the access itself"""


class Registers:
    def __init__(self, data, rules):
        self.rules = rules
        self.n = 0		# the number of the numbered register in hand
        self.by_name = {r["name"]: r for r in data if r.get("state") == "AArch64"}

    # -- conditions ---------------------------------------------------------

    def known(self, node):
        """TRUE or FALSE when the condition is constant, None otherwise."""
        if node is None:
            return True
        try:
            return {"1": True, "0": False}.get(self.c(node))
        except Execution:
            return None

    def field_place(self, value):
        """(register, start, width) of a field such as HCR_EL2.TVM; the register
        is None for a field the processor does not have, which reads as zero"""
        if value["state"] != "AArch64":
            raise Execution
        name = value["field"].split(".")[-1]
        for fieldset in self.by_name[value["name"]]["fieldsets"]:
            if self.known(fieldset["condition"]) is False:
                continue
            for field in fieldset["values"]:
                for f in self.variants(field):
                    if f.get("name") == name:
                        r = field["rangeset"]
                        assert len(r) == 1
                        return value["name"], r[0]["start"], r[0]["width"]
        for fieldset in self.by_name[value["name"]]["fieldsets"]:
            for field in fieldset["values"]:
                if name in [v["field"].get("name") for v in field.get("fields", [])]:
                    return None, 0, field["rangeset"][0]["width"]
        raise ValueError("no field " + json.dumps(value))

    def variants(self, field):
        if field["_type"] != "Fields.ConditionalField":
            return [field]
        return [v["field"] for v in field["fields"] if self.known(v["condition"]) is not False]

    def operand(self, node):
        """[(C expression of a register, start, width)], most significant first"""
        if node["_type"] == "Types.Field":
            register, start, width = self.field_place(node["value"])
            return [("A64SysReg(core, A64_SYSREG_%s)" % register if register else None, start, width)]
        if node["_type"] == "AST.Concat":
            return [o for v in node["values"] for o in self.operand(v)]
        raise ValueError("unsupported operand: " + json.dumps(node)[:300])

    def compare(self, node, pattern):
        """C test that the operand matches the pattern ('1x0')"""
        tests = []
        for register, start, width in self.operand(node):
            mask, match = mask_match(pattern[:width], start)
            pattern = pattern[width:]
            if register is None:
                if match != 0:
                    return "0"
            elif mask != 0:
                tests.append("((%s & 0x%XU) == 0x%XU)" % (register, mask, match))
        return self.join("&&", tests, "1")

    @staticmethod
    def join(op, tests, empty):
        if not tests:
            return empty
        return tests[0] if len(tests) == 1 else "(" + (" %s " % op).join(tests) + ")"

    def number(self, node):
        """C expression of a number"""
        if node["_type"] == "AST.Integer":
            return "%dU" % node["value"]
        if node["_type"] == "AST.Identifier":
            if node["value"] == "m":
                return "%dU" % self.n
            return "%dU" % self.rules.CONSTANTS[node["value"]]
        if node["_type"] == "AST.Function" and node["name"] == "UInt":
            (register, start, width), = self.operand(node["arguments"][0])
            return "(uint32)((%s >> %dU) & 0x%XU)" % (register, start, (1 << width) - 1)
        if node["_type"] == "AST.Function" and node["name"] == "GetNumEventCountersSelfHosted":
            return "%dU" % self.rules.NUMBERED["PMEVCNTR<n>_EL0"]
        if node["_type"] == "AST.Function" and node["name"] == "GetNumEventCountersAccessible":
            return "a64_event_counters_accessible(core, el, %dU)" % self.rules.NUMBERED["PMEVCNTR<n>_EL0"]
        raise ValueError("unsupported number: " + json.dumps(node)[:300])

    def c(self, node):
        """The condition as C, with the processor's constants folded"""
        kind = node["_type"]
        if kind == "AST.Bool":
            return "1" if node["value"] else "0"
        if kind == "AST.UnaryOp" and node["op"] == "!":
            c = self.c(node["expr"])
            return {"1": "0", "0": "1"}.get(c, "!" + c)
        if kind == "AST.Function":
            name = node["name"]
            argument = node["arguments"][0].get("value") if node["arguments"] else None
            if name == "IsFeatureImplemented":
                return "1" if argument in self.rules.FEATURES | self.rules.SYSTEM_FEATURES else "0"
            if name == "HaveEL":
                return "0" if argument == "EL3" else "1"
            if name == "IsHighestEL":
                return "(el == 2U)" if argument != "EL1" and argument != "EL2" else "01"[argument == "EL2"]
            if name == "EffectivelyAtEL0NotInHost":
                return "(el == 0U)"
            if name == "Text":		# a condition in words, of a fieldset
                raise Execution
            return "01"[CONSTANT_FUNCTIONS[name]]
        if kind == "AST.BinaryOp":
            return self.binary(node)
        raise ValueError("unsupported condition: " + json.dumps(node)[:300])

    def binary(self, node):
        op, left, right = node["op"], node["left"], node["right"]
        if op in ("&&", "||"):
            decisive = "0" if op == "&&" else "1"
            tests = []
            for side in (left, right):
                c = self.c(side)
                if c == decisive:
                    return decisive
                if c not in "01":
                    tests.append(c)
            return self.join(op, tests, "10"[decisive == "1"])
        if left["_type"] == "AST.DotAtom":
            name = ".".join(v.get("value", "?") for v in left["values"])
            if name == "PSTATE.EL" and op == "==":
                return "0" if right["value"] == "EL3" else "(el == %sU)" % right["value"][2]
            if name == "PSTATE.SP" and op == "==":
                return "(A64PSTATE(core).sp == %sU)" % strip(right["value"])
            if "?" in name:
                raise Execution
        if left["_type"] == "AST.Function" and not left["name"].startswith("GetNum") and left["name"] != "UInt":
            if left["name"] == "EffectiveTGEforEL0Traps":
                return "((A64SysReg(core, A64_SYSREG_HCR_EL2) & 0x%XU) == 0x%XU)" % (1 << 27, int(pattern_of(right)) << 27)
            if left["name"] not in CONSTANT_VALUES:
                return "?"		# of a fieldset: which form a register has
            value = CONSTANT_VALUES[left["name"]]
            patterns = [right] if op != "IN" else right["values"]
            same = any(all(p in ("x", v) for p, v in zip(pattern_of(q), value)) for q in patterns)
            return "01"[same != (op == "!=")]
        if op in ("==", "!=", "IN") and right["_type"] in ("Values.Value", "AST.Set", "Types.String", "AST.Value"):
            patterns = [right] if op != "IN" else right["values"]
            test = self.join("||", [self.compare(left, pattern_of(p)) for p in patterns], "0")
            return "!" + test if op == "!=" else test
        numbers = (self.number(left), self.number(right))
        if all(re.fullmatch(r"\d+U", n) for n in numbers):
            assert op == ">="
            return "01"[int(numbers[0][:-1]) >= int(numbers[1][:-1])]
        return "(%s %s %s)" % (numbers[0], op, numbers[1])

    # -- access rules -------------------------------------------------------

    def action(self, node, name):
        """What an access that reaches this does, as an A64_ACCESS_ value"""
        if node is None:
            return "A64_ACCESS_UNDEFINED"
        if node["_type"] == "AST.Function":
            if node["name"] in ("Undefined", "ConstrainUnpredictableProcedure"):
                return "A64_ACCESS_UNDEFINED"
            if node["name"] == "AArch64_SystemAccessTrap":
                return "A64_ACCESS_TRAP(%sU, 0x%02XU)" % (node["arguments"][0]["value"][2], node["arguments"][1]["value"])
            if node["name"] == "AArch64_SystemAccessTraptoEL1orEL2":
                return "a64_trap_to_el1_or_el2(core, el, 0x%02XU)" % node["arguments"][0]["value"]
        # X[t, 64] = OTHER_REGISTER[]: an EL1 access that reads the EL2 register
        for other in ("VPIDR_EL2", "VMPIDR_EL2"):
            if name != other and '"%s"' % other in json.dumps(node):
                return "A64_ACCESS_REGISTER(A64_SYSREG_%s)" % other
        return "A64_ACCESS_SELF"

    def rule(self, access, name):
        """[(condition, value or list)] without what the processor never does"""
        body = access["access"]
        if not isinstance(body, list):
            return self.action(body, name)
        steps = []
        for step in body:
            if step is None:
                continue
            try:
                condition = self.c(step["condition"]) if step.get("condition") else "1"
            except Execution:
                steps.append(("1", "A64_ACCESS_SELF"))
                break
            if condition == "0":
                continue
            inner = self.rule(step, name)
            if condition == "1" and isinstance(inner, list) and inner and inner[-1][0] == "1":
                steps += inner
            else:
                steps.append((condition, inner))
            if steps[-1][0] == "1":
                break
        # The exception levels come in order: the last is what is left.
        if steps and steps[-1][0] == "(el == 2U)":
            inner = steps.pop()[1]
            steps += inner if isinstance(inner, list) else [("1", inner)]
        return self.simplify(steps)

    @staticmethod
    def simplify(steps):
        """Drops the steps in front of the last one that give the same as it"""
        while len(steps) > 1 and steps[-1][0] == "1" and steps[-2][1] == steps[-1][1]:
            del steps[-2]
        return steps[0][1] if len(steps) == 1 and steps[0][0] == "1" else steps

    def emit(self, rule, depth=1):
        tab = "\t" * depth
        if not isinstance(rule, list):
            return [tab + "return %s;" % rule]
        lines = []
        for condition, inner in rule:
            if condition == "1":
                lines += self.emit(inner, depth)
            else:
                test = condition if condition.startswith("(") else "(" + condition + ")"
                lines += [tab + "if %s {" % test] + self.emit(inner, depth + 1) + [tab + "}"]
        return lines

    # -- fields -------------------------------------------------------------

    def masks(self, register):
        """(the bits the architecture defines, the bits that read as one)"""
        defined = ones = 0
        for fieldset in register["fieldsets"]:
            if self.known(fieldset["condition"]) is False:
                continue
            for field in fieldset["values"]:
                bits = 0
                for r in field["rangeset"]:
                    bits |= ((1 << r["width"]) - 1) << r["start"]
                for variant in self.variants(field)[:1]:
                    if variant["_type"] != "Fields.Reserved":
                        defined |= bits
                    elif variant["value"] in ("RES1", "RAO"):
                        ones |= bits
        return defined & MASK64, ones & ~defined & MASK64


def field_numbers(encoding, n):
    """The encoding's op0, op1, CRn, CRm, op2 for the register number n (m in
    the data); None where it does not name one encoding."""
    numbers = []
    for name, _, width in ENCODING_FIELDS:
        node = encoding["encodings"].get(name)
        if node is None:
            assert name == "CRm"	# MSR (immediate): the immediate
            numbers.append(0)
            continue
        text = str(node["value"])
        if text == "m":
            r, = node["slice"]
            bits = format((n >> r["start"]) & ((1 << r["width"]) - 1), "0%db" % r["width"])
        else:
            bits = ""
            for part in text.split(":") if "[" not in text or text.startswith("'") else [text]:
                m = re.fullmatch(r"m\[(\d+)", part) or re.fullmatch(r"m\[(\d+)\]", part)
                if part.startswith("'"):
                    bits += part.strip("'")
                elif re.fullmatch(r"\d+\]", part):	# the end of m[high:low]
                    high, low = pending, int(part[:-1])
                    bits += format((n >> low) & ((1 << (high - low + 1)) - 1), "0%db" % (high - low + 1))
                elif m and part.endswith("]"):
                    bits += str((n >> int(m.group(1))) & 1)
                elif m:
                    pending = int(m.group(1))
                else:
                    return None
        if len(bits) != width or not set(bits) <= set("01"):
            return None
        numbers.append(int(bits, 2))
    return numbers


def key_of(numbers):
    return sum(v << shift for v, (_, shift, _) in zip(numbers, ENCODING_FIELDS))


class Entry:
    def __init__(self, name, numbers, is_register):
        self.name = name
        self.numbers = numbers
        self.is_register = is_register
        self.rules = ["A64_ACCESS_UNDEFINED", "A64_ACCESS_UNDEFINED"]
        self.defined, self.ones = MASK64, 0


def collect(registers, rules):
    entries = {}
    for register in registers.by_name.values():
        if registers.known(register["condition"]) is False or register["name"] in rules.NOT_REGISTERS:
            continue
        for accessor in register["accessors"]:
            if accessor["name"] not in (READ,) + WRITES:
                continue
            access = accessor["access"]
            if accessor["name"] == "A64.MSRimmediate":
                # Not in the data: the rule of the same register's MSR (register).
                access, = [a["access"] for a in register["accessors"] if a["name"] == "A64.MSRregister"]
            if access is None:
                continue
            if accessor.get("condition") and registers.known(accessor["condition"]) is False:
                continue
            encoding, = accessor["encoding"]
            base = encoding["asmvalue"].replace("<m>", "<n>")
            is_register = accessor["name"] in (READ, "A64.MSRregister")
            if is_register and base != register["name"]:
                continue	# another register's encoding (_EL12, _EL02, or E2H's)
            count = rules.NUMBERED[register["name"]] if "<n>" in base else 1
            for n in range(count):
                registers.n = n
                rule = registers.rule(access, register["name"])
                if rule == "A64_ACCESS_UNDEFINED":
                    continue
                numbers = field_numbers(encoding, n)
                if numbers is None:
                    continue
                name = base.replace("<n>", str(n)) if is_register else \
                    accessor["name"].split(".")[1].replace("MSRimmediate", "PSTATE") + "_" + base
                entry = entries.setdefault(key_of(numbers), Entry(name, numbers, is_register))
                if entry.name != name:	# one register to read, another to write
                    print("%s: writes go to %s" % (entry.name, name))
                entry.rules[accessor["name"] != READ] = rule
                if is_register:
                    entry.defined, entry.ones = registers.masks(register)
    # Unallocated encodings among the ID registers read as zero, under the
    # rules of the others. The implementation defined registers have the
    # rule the data gives for all of them, and none is for EL0.
    id_rule = entries[key_of(rules.ID_LIKE)].rules[0]
    for crm in range(1, 8):
        for op2 in range(8):
            numbers = [3, 0, 0, crm, op2]
            if key_of(numbers) not in entries:
                entry = Entry("ID_RESERVED_%d_%d" % (crm, op2), numbers, True)
                entry.rules[0] = id_rule
                entry.defined = 0
                entries[key_of(numbers)] = entry
    imp_def = registers.by_name["S3_<op1>_<Cn>_<Cm>_<op2>"]
    imp_rules = {}
    for accessor in imp_def["accessors"]:
        rule = registers.rule(accessor["access"], imp_def["name"])
        assert rule[0][0] == "(el == 0U)"
        imp_rules[accessor["name"]] = [("(el == 0U)", "A64_ACCESS_UNDEFINED")] + rule[1:]
    for name, (numbers, writable) in rules.IMPLEMENTATION_DEFINED.items():
        entry = Entry(name, numbers, True)
        entry.rules[0] = imp_rules[READ]
        if writable:
            entry.rules[1] = imp_rules["A64.MSRregister"]
        assert key_of(numbers) not in entries
        entries[key_of(numbers)] = entry
    for entry in entries.values():
        if entry.name in rules.DEFINED_BITS:
            entry.defined = rules.DEFINED_BITS[entry.name]
        entry.ones = rules.ONES.get(entry.name, entry.ones) & ~entry.defined
    return [entries[k] for k in sorted(entries)]


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    rules = load_rules(sys.argv[1])
    path, package, out_dir = sys.argv[2], sys.argv[3], sys.argv[4]
    with open(path, "rb") as f:
        raw = f.read()
    registers = Registers(json.loads(raw), rules)
    entries = collect(registers, rules)
    stored = [e for e in entries if e.is_register]
    operations = [e for e in entries if not e.is_register]

    functions = {}	# text of the body -> (function name, [register names])
    for entry in entries:
        for i, direction in enumerate(("read", "write")):
            if entry.rules[i] == "A64_ACCESS_UNDEFINED":
                entry.rules[i] = "NULL"
                continue
            body = "\n".join(registers.emit(entry.rules[i]))
            key = body
            if key not in functions:
                unused = ["\t(void)%s;" % p for p in ("core", "el") if not re.search(r"\b%s\b" % p, body)]
                functions[key] = ("%s_%s" % (direction, entry.name), [], "\n".join(unused + [body]))
            if entry.name not in functions[key][1]:
                functions[key][1].append(entry.name)
            entry.rules[i] = functions[key][0]

    head = ["/*", " * Generated by athrill-arm-common tools/generate_a64_sysreg.py (rules: %s). Do not edit." % sys.argv[1], " *"]
    notice = NOTICE.format(package=package, sha256=hashlib.sha256(raw).hexdigest()).replace("Instructions.json", "Registers.json")
    header = head + [" * The system registers and system instructions of %s:" % rules.PROFILE,
                     " * a64_find_system() gives the entry of an encoding, whose rules say what an", " * access does.",
                     " *", notice, " */",
                     "#ifndef A64_SYSREG_H", "#define A64_SYSREG_H", "", "#include \"arm_common/a64_types.h\"", "",
                     "/* Registers first; then the PSTATE fields of MSR (immediate) and the SYS instructions */", "typedef enum {"]
    header += ["\tA64_SYSREG_%s = %d," % (e.name, i) for i, e in enumerate(stored)]
    header += ["\tA64_SYSREG_NUM = %d," % len(stored)]
    header += ["\tA64_SYSOP_%s = %d," % (e.name, i + len(stored)) for i, e in enumerate(operations)]
    header += ["} A64SystemId;", "", "#endif", ""]
    source = head + [notice, " */", "#include \"arm_common/a64_profile.h\"", "#include \"arm_common/a64_system.h\"", ""]
    for name, users, body in functions.values():
        listed = ", ".join(users)
        comment = []
        while len(listed) > 110:
            cut = listed.rfind(" ", 0, 110)
            comment.append(listed[:cut])
            listed = listed[cut + 1:]
        comment.append(listed)
        source += ["/* " + "\n * ".join(comment) + " */", "static uint32 %s(const TargetCoreType *core, uint32 el)" % name, "{", body, "}", ""]
    source += ["/* In the order of the encodings */", "static const A64SystemEntryType a64_system_entries[] = {"]
    for e in entries:
        source.append("\t{ 0x%04XU, A64_SYS%s_%s, \"%s\", %s, %s, 0x%016XU, 0x%XU },"
                      % (key_of(e.numbers), "REG" if e.is_register else "OP", e.name, e.name, e.rules[0], e.rules[1], e.defined, e.ones))
    source += ["};", "",
               "const A64SystemEntryType *a64_find_system(uint32 encoding)", "{",
               "\tuint32 low = 0U;", "\tuint32 high = (uint32)(sizeof(a64_system_entries) / sizeof(a64_system_entries[0]));", "",
               "\twhile (low < high) {", "\t\tuint32 middle = (low + high) / 2U;", "",
               "\t\tif (a64_system_entries[middle].encoding == encoding) {", "\t\t\treturn &a64_system_entries[middle];", "\t\t}",
               "\t\tif (a64_system_entries[middle].encoding < encoding) {", "\t\t\tlow = middle + 1U;", "\t\t}",
               "\t\telse {", "\t\t\thigh = middle;", "\t\t}", "\t}", "\treturn NULL;", "}", "",
               "const A64SystemEntryType *a64_system_entry(uint32 id)", "{",
               "\t/* The operations' encodings are in front of the registers'. */",
               "\treturn &a64_system_entries[(id < A64_SYSREG_NUM) ? (id + %dU) : (id - A64_SYSREG_NUM)];" % len(operations),
               "}", ""]
    assert [e.is_register for e in entries] == [False] * len(operations) + [True] * len(stored)
    with open(os.path.join(out_dir, "a64_sysreg.h"), "w") as f:
        f.write("\n".join(header))
    with open(os.path.join(out_dir, "a64_sysreg.c"), "w") as f:
        f.write("\n".join(source))
    print("%d registers, %d operations, %d access rules" % (len(stored), len(operations), len(functions)))


if __name__ == "__main__":
    main()
