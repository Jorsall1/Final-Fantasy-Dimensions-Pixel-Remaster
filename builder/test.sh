#!/usr/bin/env bash
# test.sh: the builder on Windows (its --cli way, no window) with good and bad inputs. Works in its own temp folder only.
set -u; cd "$(dirname "$0")"
T="/mnt/c/Users/you/AppData/Local/Temp/ffdb_test"; A=~/projects/ffd-decomp/orig/android; G=/mnt/c/Users/you/Desktop/FFD-pixel-remaster
case "$T" in */Temp/ffdb_test) rm -rf "$T";; esac
mkdir -p "$T/b" "$T/in/two" "$T/in/Alle Dateien é ü" ; cp dist/FFD-PC-Builder/* "$T/b/"
cp $A/base.apk $A/split_asset_pack.apk "$T/in/two/"; cp $A/*.apk "$T/in/Alle Dateien é ü/"; chmod -R u+w "$T/in"
python3 - "$T" "$A" <<'P'
import sys,zipfile,os
T,A=sys.argv[1:]; b=open(A+'/base.apk','rb').read(); s=open(A+'/split_asset_pack.apk','rb').read(); I=T+'/in/'
def w(n,d): open(I+n,'wb').write(d)
def z(n,files,m):
    with zipfile.ZipFile(I+n,'w',m,compresslevel=1) as f:
        for k,d in files: f.writestr(k,d)
z('game.apks',[('base.apk',b),('split_asset_pack.apk',s)],zipfile.ZIP_STORED)
z('game.xapk',[('manifest.json','{}'),('com.square_enix.apk',b),('split_asset_pack.apk',s)],zipfile.ZIP_DEFLATED)
w('cut_split.apk',s[:120_000_000]); w('cut_base.apk',b[:2_000_000])
f=bytearray(s); f[150_000_000]^=1; w('flipped_split.apk',bytes(f))
def rewrite(n,src,fn):
    zi=zipfile.ZipFile(src)
    with zipfile.ZipFile(I+n,'w') as o:
        for i in zi.infolist(): o.writestr(i.filename,fn(i.filename,zi.read(i)),compress_type=i.compress_type)
def old(k,d):
    if k!='AndroidManifest.xml': return d
    r=d.replace('1.2.0'.encode('utf-16le'),'1.1.4'.encode('utf-16le')).replace(b'1.2.0',b'1.1.4'); assert r!=d; return r
rewrite('old_base.apk',A+'/base.apk',old)
rewrite('changed_base.apk',A+'/base.apk',lambda k,d:d+b'x' if k=='res/raw/ok.ogg' else d)
z('other.apk',[('AndroidManifest.xml',b'\x03\x00com.example.other'),('classes.dex',b'x')],zipfile.ZIP_DEFLATED)
w('notes.txt',b'hello')
P
W(){ wslpath -w "$1"; }
run(){ # name expected-code out in...
  local n=$1 want=$2 out=$3 a=(); shift 3; for i in "$@"; do a+=(--in "$(W "$T/in")\\$(echo "$i" | sed 's#/#\\#g')"); done
  (cd "$T/b" && timeout 300 "${EXE:-./FFD-PC-Builder.exe}" --cli "${a[@]}" --out "$(W "$T")\\$out" --log "$(W "$T")\\$n.log" ${PACK:+--pack "$PACK"}); local c=$?
  local o=ok; [ $c = "$want" ] || o=FAIL; ls -d "$T/$out".partial "$T/$out".old >/dev/null 2>&1 && o="FAIL(left over)"
  [ "$want" = 0 ] || { [ -e "$T/$out" ] && o="FAIL(half-built)"; }
  echo "$o  $n: exit $c | $(tail -n +2 "$T/$n.log" 2>/dev/null | tr '\r\n' '  ' | cut -c1-190)"; }
same(){ local r; r=$(diff -rq "$G" "$T/$1" 2>&1 | grep -vE 'Only in .*FFD-pixel-remaster: (save|ffd.log)$'); [ -z "$r" ] && echo "ok    $1 = the game folder, byte for byte" || { echo "FAIL  $1 differs:"; echo "$r" | head -5; }; }
run two_files 0 "Out one" two/base.apk two/split_asset_pack.apk; same "Out one"
run folder 0 "Öut zwei" "Alle Dateien é ü"; same "Öut zwei"
run apks 0 out_apks game.apks & run xapk 0 out_xapk game.xapk & wait; same out_apks; same out_xapk
run missing_split 3 x1 two/base.apk & run missing_base 3 x2 two/split_asset_pack.apk & run cut_split 3 x3 two/base.apk cut_split.apk & run cut_base 3 x4 cut_base.apk two/split_asset_pack.apk &
run flipped 3 x5 two/base.apk flipped_split.apk & run old_version 3 x6 old_base.apk & run changed_base 3 x7 changed_base.apk two/split_asset_pack.apk & run other_app 3 x8 other.apk & run nothing 3 x9 notes.txt & wait
# an update keeps saves, own pictures and own files
mkdir -p "$T/out_apks/save"; echo mysave >"$T/out_apks/save/save.bin"; echo pic >"$T/out_apks/assets/override/mine.png"; echo n >"$T/out_apks/my notes.txt"; echo broken >"$T/out_apks/assets/imode_battle/RECREATIONS.txt"
run update 0 out_apks two
[ "$(cat "$T/out_apks/save/save.bin" "$T/out_apks/assets/override/mine.png" "$T/out_apks/my notes.txt" | tr '\n' ' ')" = "mysave pic n " ] && cmp -s "$T/out_apks/assets/imode_battle/RECREATIONS.txt" "$G/assets/imode_battle/RECREATIONS.txt" && echo "ok    update kept the player's files and repaired the game's" || echo "FAIL  update"
# a folder with other things in it: never touched, the game goes into a folder of its own
mkdir -p "$T/mine"; echo keep >"$T/mine/a.txt"; run full_folder 0 mine two; [ "$(cat "$T/mine/a.txt")" = keep ] && [ -f "$T/mine/FFD-pixel-remaster/ffd.exe" ] && echo "ok    own folder inside" || echo "FAIL  own folder"
python3 - "$T" <<'P'
import sys; T=sys.argv[1]; d=bytearray(open(T+'/b/game-files.pack','rb').read()); d[9_000_000]^=255; open(T+'/b/bad.pack','wb').write(d)
P
PACK=bad.pack run damaged_pack 4 x10 two; PACK=none.pack run no_pack 2 x11 two
for f in base split_asset_pack; do cmp -s $A/$f.apk "$T/in/two/$f.apk" || echo "FAIL  the player's $f.apk changed"; done; echo "ok    the player's files are unchanged"
