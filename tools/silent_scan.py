#!/usr/bin/env python3
"""silent_scan.py -- where the live game could drop a value without a word (CLAUDE.md "Silent-default search", Milestone 112).

Two lists, both outside the VERIFIED functions (their unknown values are compared with the original by their harness):
  1 hooks   a virtual function of a verified module's host with a default body that the live implementation does not override:
            the module's call does nothing in the game.
  2 cases   a switch in a live GLUE / GUESS / ENHANCEMENT function whose default drops the value (break, or an empty answer), or
            that has no default at all.
Each entry needs a reason in FUNCTION_MAP.md's "Silent defaults" table (by its name there); --check exits 1 on one without.

usage: silent_scan.py [--check]
"""
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import parity_inventory as pi  # noqa: E402

ROOT = pi.ROOT
# Live implementations that are whole on purpose: recorders and tools, not the game's behaviour.
NOT_LIVE = re.compile(r"^(StateSink|StepDrawGfx|NoGfx|MarkerGfx|MirrorTrack|Names|Items|CallHost)$")


def strip(s):
    s = re.sub(r"//[^\n]*", "", s)
    return re.sub(r"/\*.*?\*/", "", s, flags=re.S)


def body(s, at):
    """The text from the '{' at or after `at` to its partner."""
    i = s.index("{", at)
    n, j = 0, i
    while j < len(s):
        n += {"{": 1, "}": -1}.get(s[j], 0)
        j += 1
        if n == 0:
            break
    return s[i:j]


def hooks():
    """(implementation, base, function) for every defaulted virtual a live implementation leaves as it is."""
    bases, derived, alias = {}, [], {}
    for path in sorted(glob.glob(os.path.join(ROOT, "src", "**", "*.*"), recursive=True)):
        if not path.endswith((".h", ".cpp")):
            continue
        s = strip(open(path, encoding="utf-8").read())
        rel = os.path.relpath(path, ROOT)
        spans = [(m.start(), m.group(1)) for m in re.finditer(r"\bnamespace\s+([\w:]+)\s*\{", s)]
        for m in re.finditer(r"\bnamespace\s+(\w+)\s*=\s*([\w:]+)\s*;", s):
            alias[(rel, m.group(1))] = m.group(2).split("::")[-1]
        for m in re.finditer(r"\b(?:class|struct)\s+((?:\w+::)*\w+)\s*(?:final\s*)?(?::\s*(?:public\s+)?([\w:]+)[^{;]*)?\{", s):
            name, base = m.group(1), m.group(2)
            b = body(s, m.end() - 1)
            ns = [n for at, n in spans if at < m.start()][-1:] or [""]
            ns = ns[0].split("::")[-1]
            virt = set()
            for v in re.finditer(r"\bvirtual\s+[\w:<>,&*\s]+?[\s*&](~?\w+)\s*\(", b):
                rest = b[v.end():]
                depth, k = 1, 0
                while depth and k < len(rest):
                    depth += {"(": 1, ")": -1}.get(rest[k], 0)
                    k += 1
                if "~" not in v.group(1) and re.match(r"\s*(const)?\s*\{", rest[k:]):
                    virt.add(v.group(1))
            over = set(re.findall(r"\b(\w+)\s*\((?:[^;{}()]|\([^()]*\))*\)\s*(?:const\s*)?(?:noexcept\s*)?override", b))
            short = name.split("::")[-1]
            if virt:
                bases[(ns, short)] = virt
            if base:
                q = base.split("::")
                bn = alias.get((rel, q[-2]), q[-2]) if len(q) > 1 else ns
                derived.append((short, (bn, q[-1]), ns, over, rel))
    parents = {d[1][1] for d in derived}
    info = {(d[2], d[0]): d for d in derived}
    out = []
    for name, base, ns, over, path in derived:
        if NOT_LIVE.match(name) or name in parents:
            continue
        b, have = base, set(over)
        while b in info and b not in bases:  # (an implementation between the two)
            have |= info[b][3]
            b = info[b][1]
        for v in sorted(bases.get(b, set()) - have):
            out.append(("%s::%s" % (name, v), "%s::%s" % b, path))
    return out


def cases():
    rows, _ = pi.scan()
    out = []
    for rel, line, name, n, status, *_ in rows:
        if status in ("VERIFIED", "PLATFORM"):
            continue
        src = open(os.path.join(ROOT, rel), encoding="utf-8").read().split("\n")
        b = strip("\n".join(src[line - 1:line - 1 + n]))
        for m in re.finditer(r"\bswitch\s*\(", b):
            try:
                sw = body(b, m.start())
            except ValueError:
                continue
            d = re.search(r"\bdefault:\s*(break;|return;|return (?:0|false|true|-1|\{\}|nullptr|std::string\(\));|\{?\s*\})", sw)
            if d:
                out.append(("%s (default: %s)" % (name, d.group(1).rstrip(";")), rel, line))
            elif "default:" not in sw:
                out.append(("%s (no default)" % name, rel, line))
    return out


def main():
    fm = open(os.path.join(ROOT, "FUNCTION_MAP.md"), encoding="utf-8").read()
    i = fm.find("### Silent defaults")
    table = fm[i:fm.find("\n### ", i + 5)] if i >= 0 else ""
    named = set(re.findall(r"`([^`]+)`", table))
    h, c, bad = hooks(), cases(), 0
    for what, rows in (("hooks", h), ("cases", c)):
        for r in rows:
            base = re.sub(r" \(.*", "", r[0])
            ok = r[0] in named or base in named
            bad += not ok
            if not ok or "--check" not in sys.argv:
                print("%s %s%s  (%s%s)" % (what, "" if ok else "NO REASON: ", r[0], r[1] if what == "hooks" else r[1], " %s" % (r[2],)))
    print("silent_scan: %d hooks, %d cases, %d without a reason" % (len(h), len(c), bad))
    return 1 if bad and "--check" in sys.argv else 0


if __name__ == "__main__":
    sys.exit(main())
