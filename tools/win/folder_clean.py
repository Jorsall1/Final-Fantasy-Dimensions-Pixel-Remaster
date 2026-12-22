#!/usr/bin/env python3
"""folder_clean.py -- T19 (M148): the PC build folder holds what the game uses, and nothing else (PHASE2.md T19).

The list (tools/win/pc_files.txt, committed): every file under the folder's assets/ the game can open, as the folder names it. It is
the union of
  (1) every file a run opened (FFD_FILE_LOG=<log>: fs::ReadWholeFile and main.obb; logs of a whole run_tests.sh run and of
      `ffd --dump-art-sources`, which asks every loader for every picture of main.obb),
  (2) every file a loader or table can name: its file name appears in src/ (the loaders, the .inc tables), the chip table lists
      it (tools/imode_art/chip_table.py --files), or it is approved art the install puts there (INSTALL_LIST.txt) or a label beside it,
  (3) the data root (main.obb, res/raw/*), the English title logo and assets/override/README.txt.
A file stays when any of them names it; the rest is "unneeded" only together with the removal test (tools/win/folder_check.sh: the
same runs with only the listed files give the same pictures and logs).

  folder_clean.py --write-list LOG...       write tools/win/pc_files.txt from the opened-file logs (+ (2) and (3))
  folder_clean.py --merge DUMP...           (T91, M176) add to the list every file a `ffd --dump-art-sources` dump names as a source
      (the loaders' and tables' pick for every main.obb picture: every hero x job x colour set's sheet, every pose, effect, monster ...)
      and every file an FFD_FILE_LOG names; prints what was added
  folder_clean.py --dump-files DUMP         the dump's source files as the folder names them (block pc_folder compares them with the list)
  folder_clean.py --install DEST [--dry-run]
      copy every listed file into DEST (when its size or time differs) and MOVE every other file under DEST/assets/ and beside
      ffd.exe into DEST/../FFD-pixel-remaster-removed-<date>/ (paths kept, README.txt: each file, its size, why, how to put it back).
      Never touched: DEST/save/ (the player's saves, config.ini, the file*.dat.old backups: listed only), DEST/ffd.log,
      DEST/assets/override/ (the player's own pictures), ffd.exe, SDL2.dll. --dry-run prints what would be copied / moved.
  folder_clean.py --tree OUT [--drop PATH]...  OUT/assets/ as symlinks to the listed files (the removal test; each --drop leaves one out: canary)
"""
import datetime, glob, os, re, shutil, subprocess, sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
LIST = os.path.join(ROOT, "tools/win/pc_files.txt")
KEEP_TOP = {"ffd.exe", "SDL2.dll", "ffd.log"}  # beside ffd.exe: the game, its library, its log (written each start)
NEVER = ("save/", "assets/override/")          # the player's own


def source(rel):
    """The repo file a folder path comes from (build_windows.sh's mapping)."""
    if rel == "assets/main.obb": return os.path.join(ROOT, "orig/android/assets/main.obb")
    if rel.startswith("assets/res/raw/"): return os.path.join(ROOT, "orig/android/res/raw", rel[len("assets/res/raw/"):])
    if rel.startswith("assets/licenses/"): return os.path.join(ROOT, "tools/lang/licenses", rel[len("assets/licenses/"):])  # (the fonts', M221)
    return os.path.join(ROOT, rel)


def folder_name(path):
    """An opened path as the folder names it, or None (save files, test output)."""
    p = path.replace("\\", "/")
    m = re.search(r"(?:^|/)orig/android/(assets/main\.obb|res/raw/[^/]+)$", p)
    if m: return m.group(1) if m.group(1).startswith("assets/") else "assets/" + m.group(1)
    m = re.search(r"(?:^|/)(assets/.+)$", p)
    return m.group(1) if m else None


def candidates():
    """Every file the folder could get from the repo (what build_windows.sh copied before M148, and more)."""
    out = ["assets/main.obb"] + ["assets/res/raw/" + f for f in sorted(os.listdir(os.path.join(ROOT, "orig/android/res/raw")))]
    for top in ("assets/imode", "assets/imode_chips", "assets/imode_extract", "assets/imode_effects", "assets/imode_battle", "assets/en"):
        for d, _, fs in os.walk(os.path.join(ROOT, top)):
            out += [os.path.relpath(os.path.join(d, f), ROOT).replace(os.sep, "/") for f in fs]
    out += ["assets/licenses/" + os.path.relpath(f, os.path.join(ROOT, "tools/lang/licenses")).replace(os.sep, "/")
            for f in sorted(glob.glob(os.path.join(ROOT, "tools/lang/licenses/*/*.txt")))]
    return out


def named_in_source():
    text = []
    for d, _, fs in os.walk(os.path.join(ROOT, "src")):
        for f in fs:
            if f.endswith((".cpp", ".h", ".inc")):
                text.append(open(os.path.join(d, f), encoding="utf8", errors="replace").read())
    return "\n".join(text)


def approved():
    """Every picture tools/imode_art/install_all.sh installs (INSTALL_LIST.txt's GO lines, at install_all's places; a chip's mask too) and
    the labels beside them (STAND-INS.txt / RECREATIONS.txt: CLAUDE.md, ART RULES): the art rules keep them in the export."""
    out = set()
    for p in re.findall(r"^GO [0-9a-f]{40} (\S+)$", open(os.path.join(ROOT, "tools/imode_art/INSTALL_LIST.txt")).read(), re.M):
        b = os.path.basename(p)
        if re.fullmatch(r"\d{3}_\d\d\.png", b): out.add("assets/imode_extract/sprites/characters/Postgame/" + b)
        elif re.fullmatch(r"(mon|btlbg)\d+_\d+\.png", b): out.add("assets/imode_battle/" + b)
        elif re.fullmatch(r"mc\d+_\d+\.png", b): out |= {"assets/imode_chips/" + b, "assets/imode_chips/" + b[:-3] + "txt"}
        elif re.fullmatch(r"efcimg2_\d+_\d+(__g\d_\d{3})?\.png", b): out.add("assets/imode_effects/" + b)
        else: sys.exit("folder_clean: no place for " + p)
    return out


def write_list(logs):
    opened = set()
    for log in logs:
        for line in open(log, errors="replace"):
            n = folder_name(line.strip())
            if n: opened.add(n)
    chips = set("assets/" + f.strip() for f in subprocess.run([sys.executable, os.path.join(ROOT, "tools/imode_art/chip_table.py"),
                                                              "--files"], capture_output=True, text=True, check=True).stdout.split())
    # (a name with a folder names that file only; a bare file name every file of that name -- in doubt it stays)
    tokens = set(re.findall(r"[\w./\-]+\.(?:png|txt|bmp|json|gif|jpg|obb)\b", named_in_source()))
    names = {t for t in tokens if "/" not in t}
    paths = {t.lstrip("./") for t in tokens if "/" in t}
    art = approved()
    keep, why = [], {"opened": 0, "named": 0, "chips": 0, "art": 0, "root": 0}
    for rel in candidates():
        base = os.path.basename(rel)
        if rel == "assets/main.obb" or rel.startswith("assets/res/raw/") or rel.startswith("assets/licenses/") or rel == "assets/en/TitleLogo.png": why["root"] += 1
        elif rel in opened: why["opened"] += 1
        elif rel in chips: why["chips"] += 1
        elif rel in art or base in ("STAND-INS.txt", "RECREATIONS.txt"): why["art"] += 1
        elif base in names or any(rel.endswith("/" + q) for q in paths if q.endswith("/" + base)): why["named"] += 1
        else: continue
        keep.append(rel)
    missing = sorted(n for n in opened if n not in set(keep) and not n.startswith("assets/override/") and os.path.exists(source(n)))
    if missing: sys.exit("folder_clean: opened but not a candidate: %s" % missing[:5])
    keep = sorted(set(keep)) + ["assets/override/README.txt"]
    with open(LIST, "w") as f:
        f.write("# pc_files.txt -- written by tools/win/folder_clean.py --write-list: every file of the PC folder's assets/ the game can open\n"
                "# (opened in a run_tests.sh run or by --dump-art-sources, named in src/ or by the chip table, or the data root). build_windows.sh\n"
                "# installs exactly these; every other file under assets/ and beside ffd.exe is moved to a dated backup folder.\n")
        f.write("".join(k + "\n" for k in keep))
    print("folder_clean: %d files listed (%d opened, %d by the chip table, %d approved art / labels, %d named in src/, %d data root / logo) "
          "of %d candidates" % (len(keep), why["opened"], why["chips"], why["art"], why["named"], why["root"], len(candidates())))


def dump_files(dump):
    """The source files of a --dump-art-sources dump (column 3) or the lines of an FFD_FILE_LOG, as the folder names them."""
    out = set()
    for line in open(dump, errors="replace"):
        cols = line.rstrip("\n").split("\t")
        n = folder_name(cols[2] if len(cols) >= 3 else cols[0].strip())
        if n and not n.startswith("assets/override/"): out.add(n)
    return out


def merge(dumps):
    have = read_list()
    head = [l for l in open(LIST) if l.startswith("#")]
    add = set()
    for d in dumps: add |= {n for n in dump_files(d) if n not in have and os.path.exists(source(n))}
    keep = sorted(set(have) - {"assets/override/README.txt"} | add) + ["assets/override/README.txt"]
    with open(LIST, "w") as f:
        f.write("".join(head) + "".join(k + "\n" for k in keep))
    for n in sorted(add): print("added", n)
    print("folder_clean: %d files listed (%d added from %d dump(s) / logs)" % (len(keep), len(add), len(dumps)))


def read_list():
    return [l.strip() for l in open(LIST) if l.strip() and not l.startswith("#")]


def install(dest, dry):
    keep = read_list()
    kset = set(keep)
    copied = 0
    for rel in keep:
        if rel == "assets/override/README.txt":
            continue  # (build_windows.sh writes it; the player's folder)
        src, dst = source(rel), os.path.join(dest, rel)
        if not os.path.exists(src): sys.exit("folder_clean: listed but missing in the repo: " + rel)
        s = os.stat(src)
        if os.path.exists(dst):
            d = os.stat(dst)
            if d.st_size == s.st_size and int(d.st_mtime) >= int(s.st_mtime): continue
        copied += 1
        if dry:
            print("copy", rel)
            continue
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        if os.path.exists(dst) and not os.access(dst, os.W_OK): os.chmod(dst, 0o666)
        shutil.copy2(src, dst)
    extra = []
    for d, _, fs in os.walk(dest):
        for f in fs:
            rel = os.path.relpath(os.path.join(d, f), dest).replace(os.sep, "/")
            if rel.startswith(NEVER): continue
            if "/" not in rel:
                if rel in KEEP_TOP: continue
                extra.append((rel, "beside ffd.exe, not installed by build_windows.sh"))
            elif rel.startswith("assets/") and rel not in kset:
                extra.append((rel, "under assets/, not in tools/win/pc_files.txt: no run opened it, no loader or table names it"))
            elif not rel.startswith("assets/"):
                extra.append((rel, "a folder build_windows.sh does not install"))
    saves = sorted(f for f in os.listdir(os.path.join(dest, "save"))) if os.path.isdir(os.path.join(dest, "save")) else []
    size = sum(os.path.getsize(os.path.join(dest, r)) for r, _ in extra)
    print("folder_clean: %d copied, %d to move (%.1f MB)%s; save/ kept as it is (%s)" % (copied, len(extra), size / 1e6,
          " [dry run]" if dry else "", ", ".join(saves) or "empty"))
    if dry:
        for r, w in extra[:40]: print("move", r, "--", w)
        if len(extra) > 40: print("move ... %d more" % (len(extra) - 40))
        return
    if not extra: return
    day = datetime.date.today().isoformat()
    backup = os.path.join(os.path.dirname(os.path.normpath(dest)), "FFD-pixel-remaster-removed-" + day)
    lines = []
    for r, w in sorted(extra):
        src, dst = os.path.join(dest, r), os.path.join(backup, r)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        n = os.path.getsize(src)
        if os.path.exists(dst): os.remove(dst)
        shutil.move(src, dst)
        lines.append("%s\t%d bytes\t%s" % (r, n, w))
    for d, ds, fs in sorted(os.walk(os.path.join(dest, "assets")), key=lambda t: -len(t[0])):
        if not os.listdir(d) and not os.path.relpath(d, dest).replace(os.sep, "/").startswith(NEVER): os.rmdir(d)
    with open(os.path.join(backup, "README.txt"), "a", newline="\r\n") as f:
        f.write("Files moved out of the game folder %s on %s by tools/win/folder_clean.py (build_windows.sh, PHASE2.md T19).\n"
                "The game does not use them. To put them back: copy this folder's contents over the game folder.\n\n" % (dest, day))
        f.write("".join(l + "\n" for l in lines) + "\n")
    print("folder_clean: moved %d files to %s (README.txt lists them)" % (len(extra), backup))


def tree(out, drop):
    if os.path.isdir(out): shutil.rmtree(out)
    n = 0
    for rel in read_list():
        if rel in drop or rel == "assets/override/README.txt": continue
        dst = os.path.join(out, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        os.symlink(source(rel), dst)
        n += 1
    os.makedirs(os.path.join(out, "assets/override"), exist_ok=True)
    print("folder_clean: tree %s, %d files%s" % (out, n, ", without " + " ".join(drop) if drop else ""))


def main():
    a = sys.argv[1:]
    if a[:1] == ["--write-list"]: write_list(a[1:])
    elif a[:1] == ["--merge"]: merge(a[1:])
    elif a[:1] == ["--dump-files"]: print("\n".join(sorted(dump_files(a[1]))))
    elif a[:1] == ["--install"]: install(a[1], "--dry-run" in a)
    elif a[:1] == ["--tree"]: tree(a[1], [a[i + 1] for i, x in enumerate(a) if x == "--drop"])
    else: sys.exit(__doc__)


if __name__ == "__main__":
    main()
