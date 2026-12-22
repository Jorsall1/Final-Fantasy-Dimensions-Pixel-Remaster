#!/usr/bin/env python3
"""parity_inventory.py -- the parity status of every function in the port.

Every function definition in the game-facing sources carries a status, either
its own tag on the comment line(s) directly above the definition:

    // PARITY: <STATUS> <what it is / its original @ address>

or the file's default, on a line of its own near the top of the file:

    // PARITY-FILE: <STATUS> <note>

STATUS is one of:
  VERIFIED           an automated check proves it equal to the original
                     (unicorn parity under tools/parity/, --verify-obb
                     byte-exact parsing); the note names the check.
  PORTED-UNVERIFIED  translated from the ARM64 code, original address cited,
                     no automated check yet.
  GUESS              invented, approximated, tuned or hand-mapped. The tag
                     must name the original that will replace it:
                     PARITY-TODO(<Class::Function> @ 0x......).
  GLUE               the port's own plumbing that nobody has judged yet: a file's default, so that a new function needs a tag
                     of its own (Milestone 116).
  GLUE-ADAPTER       thin adapters that decide no game behaviour (byte readers,
                     host callbacks, address spaces, image accessors): they do
                     not count against the zero-GLUE goal (CLAUDE.md Scope).
  PLATFORM           replaced on purpose by the SDL / OpenGL / file layer
                     (the Android side was Java, JNI, GLES or a library).
  ENHANCEMENT        port-only features kept different on purpose (gamepad
                     UI, i-mode art, 60+ FPS, test tooling).

usage:
  parity_inventory.py                 counts per area (functions and lines)
  parity_inventory.py --check         exit 1 if a function has no valid status, a lock is stale, a row of FUNCTION_MAP.md's
                                      function table disagrees with the source (fmap_status.py), or (Milestone 116) a function is
                                      GUESS / PORTED-UNVERIFIED / plain GLUE or a live host class has no verdict
  parity_inventory.py --list STATUS   every function with that status
"""
import os
import hashlib
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = ["src/game", "src/fs", "src/render", "src/audio"]
SKIP = {"src/render/stb_impl.cpp", "src/audio/stb_vorbis_impl.cpp"}
STATUSES = ["VERIFIED", "PORTED-UNVERIFIED", "GUESS", "GLUE", "GLUE-ADAPTER", "PLATFORM", "ENHANCEMENT"]

DEF_RE = re.compile(
    r"^(?!\s)(?!static_assert|return|if|for|while|switch|namespace|struct|class|enum|typedef|using|#)"
    r"[A-Za-z_][^;=]*?\b((?:[A-Za-z_]\w*::)*~?[A-Za-z_]\w*)\s*\(")
TAG_RE = re.compile(r"^\s*// PARITY: (\S+)(.*)$")
FILE_RE = re.compile(r"^// PARITY-FILE: (\S+)(.*)$")


def source_files():
    out = []
    for d in SOURCES:
        for name in sorted(os.listdir(os.path.join(ROOT, d))):
            rel = d + "/" + name
            if name.endswith(".cpp") and rel not in SKIP:
                out.append(rel)
    return out


def functions(lines):
    """(def line index, name, body line count) of each top-level definition."""
    i = 0
    while i < len(lines):
        m = DEF_RE.match(lines[i])
        if m:
            j, body = i, False
            while j < len(lines) and j < i + 8:
                if "{" in lines[j]:
                    body = True
                    break
                if lines[j].rstrip().endswith(";"):
                    break
                j += 1
            if body:
                depth, e = 0, j
                for e in range(j, len(lines)):
                    depth += lines[e].count("{") - lines[e].count("}")
                    if depth <= 0:
                        break
                yield i, m.group(1), e - i + 1
                i = e
        i += 1


def comment_block(lines, i):
    k, out = i - 1, []
    while k >= 0 and (lines[k].startswith("//") or lines[k].startswith("template")):
        out.insert(0, lines[k])
        k -= 1
    return out


LOCK = os.path.join(ROOT, "tools", "parity", "verified.lock")
HARNESS_RE = re.compile(r"\b(emu_[a-z0-9_]+|check_[a-z0-9_]+)")


def normalize(body_lines):
    """Guard G1: the source a VERIFIED lock covers -- the body with // comments dropped and whitespace collapsed."""
    out = []
    for ln in body_lines:
        ln = re.sub(r"//.*$", "", ln)
        ln = " ".join(ln.split())
        if ln:
            out.append(ln)
    return "\n".join(out)


def body_hash(lines, i, n):
    return hashlib.sha256(normalize(lines[i:i + n]).encode()).hexdigest()[:16]


def read_lock():
    """key -> (hash, harness). Key: '<file>::<name>#<k>' (k-th definition of that name in the file)."""
    out = {}
    if os.path.exists(LOCK):
        for ln in open(LOCK, encoding="utf-8"):
            ln = ln.strip()
            if ln and not ln.startswith("#"):
                key, h, harness = ln.split()
                out[key] = (h, harness)
    return out


def write_lock(entries):
    with open(LOCK, "w", encoding="utf-8") as f:
        f.write("# Guard G1 (Milestone 99): the normalized source hash of every VERIFIED function and the harness that\n"
                "# verifies it. tools/parity_inventory.py --check fails when a VERIFIED function's source no longer\n"
                "# matches; rerun its harness at full size, then tools/relock.py <function>. Do not edit by hand.\n")
        for key in sorted(entries):
            f.write("%s %s %s\n" % (key, entries[key][0], entries[key][1]))


def scan():
    rows, problems = [], []
    for rel in source_files():
        lines = open(os.path.join(ROOT, rel), encoding="utf-8").read().split("\n")
        default = None
        for ln in lines[:40]:
            m = FILE_RE.match(ln)
            if m:
                default = (m.group(1), m.group(2).strip())
                break
        seen = {}
        for i, name, n in functions(lines):
            tag = None
            block = comment_block(lines, i)
            for c in block:
                m = TAG_RE.match(c)
                if m:
                    tag = (m.group(1), m.group(2).strip())
            k = seen.get(name, 0)
            seen[name] = k + 1
            hm = HARNESS_RE.search(" ".join(block))
            if not hm and not tag and default:  # a helper under the file's PARITY-FILE tag: that tag's harness
                hm = HARNESS_RE.search(default[1])
            tag = tag or default
            where = "%s:%d %s" % (rel, i + 1, name)
            if not tag:
                problems.append(where + ": no PARITY status")
                continue
            if tag[0] not in STATUSES:
                problems.append(where + ": unknown status " + tag[0])
            elif tag[0] == "GUESS" and "PARITY-TODO(" not in tag[1]:
                problems.append(where + ": GUESS without PARITY-TODO(<function @ address>)")
            elif tag[0] in ("PORTED-UNVERIFIED", "VERIFIED") and not re.search(r"0x[0-9a-f]{5,}|emu_|verify|check_", tag[1]):
                problems.append(where + ": %s without an address or a check" % tag[0])
            rows.append((rel, i + 1, name, n, tag[0], tag[1], "%s::%s#%d" % (rel, name, k), body_hash(lines, i, n),
                         hm.group(1) if hm else "unknown"))
    return rows, problems


HOST_RE = re.compile(r"^\s*(?:struct|class)\s+((?:\w+::)*\w+)(?:\s+final)?\s*:(?!:)\s*(?:public\s+)?[\w:]+[^;]*\{")


def hosts(rows):
    """The classes a .cpp derives from an interface (the hosts behind the verified code): (file, line, name, verdict). The verdict
    is the tag above the class, the one of the function it is local to, or the enclosing class's."""
    out = []
    for rel in source_files():
        lines = open(os.path.join(ROOT, rel), encoding="utf-8").read().split("\n")
        fns = [(r[1] - 1, r[1] - 1 + r[3], r[4]) for r in rows if r[0] == rel]
        open_classes = []  # (end line, verdict)
        for i, ln in enumerate(lines):
            m = HOST_RE.match(ln)
            if not m:
                continue
            k, tag = i - 1, None
            while k >= 0 and lines[k].strip().startswith("//"):
                t = TAG_RE.match(lines[k])
                tag = tag or (t and t.group(1))
                k -= 1
            tag = tag or next((f[2] for f in fns if f[0] <= i < f[1]), None)
            tag = tag or next((c[1] for c in reversed(open_classes) if i < c[0]), None)
            depth = 0
            for e in range(i, len(lines)):
                depth += lines[e].count("{") - lines[e].count("}")
                if depth <= 0:
                    break
            open_classes.append((e, tag))
            out.append((rel, i + 1, m.group(1), tag))
    return out


def area(rel):
    return rel.split("/")[1]


def main(argv):
    rows, problems = scan()
    if "--list" in argv:
        want = argv[argv.index("--list") + 1]
        for r in rows:
            if r[4] == want:
                print("%s:%d\t%s\t%d lines\t%s" % (r[0], r[1], r[2], r[3], r[5]))
        return 0
    areas = sorted({area(r[0]) for r in rows})
    head = "%-8s" % "area" + "".join("%20s" % s for s in STATUSES) + "%14s" % "total"
    print("parity inventory: functions (lines of code)")
    print(head)
    for a in areas + ["all"]:
        sel = [r for r in rows if a == "all" or area(r[0]) == a]
        cells = []
        for s in STATUSES:
            f = [r for r in sel if r[4] == s]
            cells.append("%20s" % ("%d (%d)" % (len(f), sum(r[3] for r in f))))
        print("%-8s" % a + "".join(cells) + "%14s" % ("%d (%d)" % (len(sel), sum(r[3] for r in sel))))
    game = [r for r in rows if r[4] not in ("PLATFORM", "ENHANCEMENT", "GLUE", "GLUE-ADAPTER")]
    if game:
        g = sum(r[3] for r in game)
        v = sum(r[3] for r in game if r[4] == "VERIFIED")
        p = sum(r[3] for r in game if r[4] == "PORTED-UNVERIFIED")
        print("game logic lines: %d -- verified %.1f%%, ported-unverified %.1f%%, guess %.1f%%" %
              (g, 100.0 * v / g, 100.0 * p / g, 100.0 * (g - v - p) / g))
    # Guard G1: every VERIFIED function's source matches its lock entry.
    lock = read_lock()
    verified = {r[6]: r for r in rows if r[4] == "VERIFIED"}
    for key, r in sorted(verified.items()):
        if key not in lock:
            problems.append("%s:%d %s: VERIFIED but not locked -- run %s at full size, then tools/relock.py %s" %
                            (r[0], r[1], r[2], r[8], r[2]))
        elif lock[key][0] != r[7]:
            problems.append("%s:%d %s: VERIFIED source changed since its lock -- rerun %s at full size, then "
                            "tools/relock.py %s" % (r[0], r[1], r[2], lock[key][1], r[2]))
    for key in sorted(set(lock) - set(verified)):
        problems.append("%s: locked but no longer a VERIFIED definition -- tools/relock.py --prune" % key)
    hs = hosts(rows)
    print("live hosts: %d classes, %d without a verdict" % (len(hs), sum(1 for h in hs if not h[3] or h[3] == "GLUE")))
    if "--check" in argv:  # the GLUE sweep (Milestone 116): nothing unjudged
        for r in rows:
            if r[4] in ("GUESS", "PORTED-UNVERIFIED", "GLUE"):
                problems.append("%s:%d %s: %s -- port and verify it, or tag it GLUE-ADAPTER / ENHANCEMENT / PLATFORM with the reason" %
                                (r[0], r[1], r[2], r[4]))
        for h in hs:
            if not h[3] or h[3] == "GLUE":
                problems.append("%s:%d class %s: a host behind verified code without a PARITY verdict" % h[:3])
    if "--check" in argv:  # FUNCTION_MAP.md's function table equals the source (Milestone 111)
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (run_tests.sh runs python3 -I)
        import fmap_status
        problems += fmap_status.problems()
    print("verified lock: %d VERIFIED functions, %d locked" % (len(verified), len(set(lock) & set(verified))))
    for p in problems[:40]:
        print("parity_inventory: " + p)
    if "--check" in argv and problems:
        print("parity_inventory: %d problem(s)" % len(problems))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
