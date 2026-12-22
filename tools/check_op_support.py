#!/usr/bin/env python3
"""check_op_support.py -- keep EventSystem::Support()'s tables in sync with the verified MoveScript switch.

Reads the `case 0x..` labels of fieldscript::MoveScriptMain (src/game/field_script.cpp; the labels that return false
belong to the other verified modules), plus COMMENT 0x56, IF_END 0x65 and LABEL 0x6a (no effect in the original's
default branch), and compares them with kHandled + kStub of EventSystem::Support() (src/game/field_event.cpp). Every
other opcode must be Missing: the original only logs "invalid param" for them.

usage: tools/check_op_support.py     Exit status 1 when they differ.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    src = (ROOT / "src/game/field_script.cpp").read_text()
    body = src[src.index("bool MoveScriptMain"):]
    want = {int(x, 16) for x in re.findall(r"case (0x[0-9a-f]{2}):", body)} | {0x56, 0x65, 0x6A}
    ev = (ROOT / "src/game/field_event.cpp").read_text()
    tables = [re.search(r"%s\[\] = \{([^}]*)\}" % n, ev).group(1) for n in ("kHandled", "kStub")]
    have = {int(x, 16) for t in tables for x in t.split(",")}
    if want != have:
        print("check_op_support: only in MoveScriptMain %s, only in Support() %s" % (
            sorted(map(hex, want - have)), sorted(map(hex, have - want))))
        return 1
    print("check_op_support: %d opcodes" % len(have))
    return 0


if __name__ == "__main__":
    sys.exit(main())
