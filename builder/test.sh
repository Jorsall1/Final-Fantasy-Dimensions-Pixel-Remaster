#!/usr/bin/env bash
# test.sh [good bad errors keys]: the builder on Windows (its --cli way, no window) with good and bad inputs. Works in its own temp folder only, with a
# key folder of its own there (never the profile's). good, bad: the PC builder's own test, the box not ticked, compared with the game folder and with
# the PC builder of today. errors, keys: the APK, checked with apksigner / zipalign / against android/build.sh's APK. All four side by side, each its log.
set -u; cd "$(dirname "$0")"; R=$PWD/..
T="/mnt/c/Users/you/AppData/Local/Temp/ffdb_android_test"; A=$R/orig/android; G=/mnt/c/Users/you/Desktop/FFD-pixel-remaster
B=$R/build/builder/FFD-PC-Builder; PCB=~/projects/ffd-builder/dist/FFD-PC-Builder
SDK=${ANDROID_HOME:-$HOME/Android/sdk}; export JAVA_HOME=${JAVA_HOME:-$HOME/.local/opt/jdk21}; KEY=~/projects/ffd-android-keys/loop.pem
W(){ wslpath -w "$1"; }
run(){ # name expected-code out in... (AND: more switches, no spaces in one)
  local n=$1 want=$2 out=$3 a=(); shift 3; for i in "$@"; do a+=(--in "$(W "$T/in")\\$(echo "$i" | sed 's#/#\\#g')"); done
  (cd "$T/b" && timeout 300 "${EXE:-./FFD-PC-Builder.exe}" --cli "${a[@]}" --out "$(W "$T")\\$out" --log "$(W "$T")\\$n.log" ${PACK:+--pack "$PACK"} --key-dir "$(W "$T")\\${KEYS:-keys}" ${AND-}); local c=$?
  local o=ok; [ $c = "$want" ] || o=FAIL; ls -d "$T/$out".partial "$T/$out".old "$T/$out".apk.partial >/dev/null 2>&1 && o="FAIL(left over)"
  case $want in 0|5) [ -f "$T/$out/ffd.exe" ] || [ -n "${INSIDE-}" ] || o="FAIL(no game)";; *) [ -e "$T/$out" ] && o="FAIL(half-built)";; esac
  echo "$o  $n: exit $c | $(tail -n +2 "$T/$n.log" 2>/dev/null | tr '\r\n' '  ' | cut -c1-230)"; }
same(){ local r; if r=$(cd "$T/b" && ./samedir.exe "$(W "${2:-$G}")" "$(W "$T/$1")" save ffd.log 2>&1); then echo "ok    $1 = ${3:-the game folder}, byte for byte ($(echo $r))"; else echo "FAIL  $1 differs:"; echo "$r" | tail -5; fi; }
is(){ local n=$1; shift; "$@" >/dev/null 2>&1 && echo "ok    $n" || echo "FAIL  $n"; }
no(){ local n=$1; shift; "$@" >/dev/null 2>&1 && echo "FAIL  $n" || echo "ok    $n"; }
file(){ local n=$1 a b; a=$(W "$2") b=$(W "$3"); (cd "$T/b" && ./samedir.exe "$a" "$b") && echo "ok    $n" || echo "FAIL  $n"; }  # (big files: natively)
none(){ local n=$1 f; shift; for f in "$@"; do [ ! -e "$f" ] || { echo "FAIL  $n: $f"; return; }; done; echo "ok    $n"; }
prepare(){
# (the inputs stay for the next run: they are copies made here, and take the longest)
case "$T" in */Temp/ffdb_android_test) mkdir -p "$T"; [ ! -f "$T/b/samedir.exe" ] || (cd "$T/b" && ./samedir.exe --empty "$(W "$T")"); find "$T" -mindepth 1 -maxdepth 1 ! -name in -exec rm -rf {} +;; esac
mkdir -p "$T/b" "$T/in/two" "$T/in/Alle Dateien é ü" ; cp "$B"/* "$T/b/"
x86_64-w64-mingw32-g++ -std=c++17 -O2 -municode -static test/samedir.cpp -o "$T/b/samedir.exe" || exit 1
for f in two "Alle Dateien é ü"; do for a in $A/*.apk; do cmp -s "$a" "$T/in/$f/${a##*/}" || cp "$a" "$T/in/$f/"; done; done; chmod -R u+w "$T/in"
[ -f "$T/in/made" ] || { inputs && touch "$T/in/made"; }
python3 - "$T" <<'P'
import sys; T=sys.argv[1]
for n,o,at in (('game-files.pack','bad.pack',9_000_000),('android-files.pack','bad_app.pack',3_000_000)):
    d=bytearray(open(T+'/b/'+n,'rb').read()); d[at]^=255; open(T+'/b/'+o,'wb').write(d)
P
}
inputs(){ python3 - "$T" "$A" <<'P'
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
}
good(){ export KEYS=keys_pc
run two_files 0 "Out one" two/base.apk two/split_asset_pack.apk & run folder 0 "Öut zwei" "Alle Dateien é ü" & run apks 0 out_apks game.apks & run xapk 0 out_xapk game.xapk &
(mkdir -p "$T/pcb"; cp "$PCB"/* "$T/pcb/"; EXE="$T/pcb/FFD-PC-Builder.exe" run todays_builder 0 out_today two) & wait
same "Out one" & same "Öut zwei" & same out_apks & same out_xapk &
same "Out one" "$T/out_today" "the folder of the PC builder of today" & wait
none "not ticked: no APK and no key" "$T"/[oOÖ]ut*.apk "$T/keys_pc"
# an update keeps saves, own pictures and own files; a folder with other things in it is never touched, the game goes into a folder of its own
mkdir -p "$T/out_apks/save"; echo mysave >"$T/out_apks/save/save.bin"; echo pic >"$T/out_apks/assets/override/mine.png"; echo n >"$T/out_apks/my notes.txt"; echo broken >"$T/out_apks/assets/imode_battle/RECREATIONS.txt"
mkdir -p "$T/mine"; echo keep >"$T/mine/a.txt"; run update 0 out_apks two & INSIDE=1 run full_folder 0 mine two & wait
[ "$(cat "$T/out_apks/save/save.bin" "$T/out_apks/assets/override/mine.png" "$T/out_apks/my notes.txt" | tr '\n' ' ')" = "mysave pic n " ] && cmp -s "$T/out_apks/assets/imode_battle/RECREATIONS.txt" "$G/assets/imode_battle/RECREATIONS.txt" && echo "ok    update kept the player's files and repaired the game's" || echo "FAIL  update"
[ "$(cat "$T/mine/a.txt")" = keep ] && [ -f "$T/mine/FFD-pixel-remaster/ffd.exe" ] && echo "ok    own folder inside" || echo "FAIL  own folder"
}
bad(){
run missing_split 3 x1 two/base.apk & run missing_base 3 x2 two/split_asset_pack.apk & run cut_split 3 x3 two/base.apk cut_split.apk & run cut_base 3 x4 cut_base.apk two/split_asset_pack.apk &
run flipped 3 x5 two/base.apk flipped_split.apk & run old_version 3 x6 old_base.apk & run changed_base 3 x7 changed_base.apk two/split_asset_pack.apk & run other_app 3 x8 other.apk & run nothing 3 x9 notes.txt &
PACK=bad.pack run damaged_pack 4 x10 two & PACK=none.pack run no_pack 2 x11 two & wait
}
cert(){ "$SDK/build-tools/35.0.0/apksigner" verify --min-sdk-version 26 --print-certs "$1" 2>/dev/null | grep -m1 'certificate SHA-256'; }
apk(){ # the APK: signature (v2 and v3; Android 8 reads v2 alone), alignment, the same files as android/build.sh's
  # (a copy on this side: through /mnt/c java's reads fail with "Cannot allocate memory" on a busy PC; the builder's folder is compared natively)
  local f=$R/build/builder/t/$1 v="$SDK/build-tools/35.0.0/apksigner verify --min-sdk-version 26"; mkdir -p "${f%/*}"; cp "$T/$1" "$f"
  file "$1: copied whole" "$T/$1" "$(realpath "$f")"
  $v -v "$f" >"$f.txt" 2>&1 && grep -q 'v2 scheme.*true' "$f.txt" && grep -q 'v3 scheme.*true' "$f.txt" && ! grep -q WARNING "$f.txt" && echo "ok    $1: apksigner verify, v2 and v3" || { echo "FAIL  $1: apksigner"; head -5 "$f.txt"; }
  is "$1: valid for Android 8 alone (v2)" $v --max-sdk-version 27 "$f"
  is "$1: aligned (zipalign, 16 KB pages)" "$SDK/build-tools/35.0.0/zipalign" -c -P 16 4 "$f"
  python3 - "$f" "$R/build/android/ffd-release.apk" <<'P'
import sys,zipfile
a,b=[{i.filename:(i.compress_type,z.read(i)) for i in z.infolist() if not i.filename.startswith('META-INF/')} for z in map(zipfile.ZipFile,sys.argv[1:])]
print("ok    its %d files = android/build.sh's, in content and method"%len(a) if a==b else "FAIL  the files differ: %s"%[k for k in a.keys()|b.keys() if a.get(k)!=b.get(k)][:5])
P
}
errors(){
printf 'x' >"$T/notadir"; mkdir -p "$T/keys_bad"; echo "no key" >"$T/keys_bad/android-signing-key.pem"; echo mine >"$T/a_taken.apk"; 
KEYS=keys_bad AND="--android" run a_bad_key 5 a_bad_key two & KEYS='notadir\k' AND="--android" run a_no_key_place 5 a_no_key_place two &
KEYS=keys2 AND="--android --android-pack bad_app.pack" run a_bad_pack 5 a_bad_pack two & KEYS=keys2 AND="--android --android-pack none.pack" run a_no_pack 5 a_no_pack two &
KEYS=keys3 AND="--android" run a_taken 5 a_taken two & wait
[ "$(cat "$T/a_taken.apk")" = mine ] && echo "ok    another file of that name stays" || echo "FAIL  overwritten"
is "a damaged key file stays as it is" grep -qx "no key" "$T/keys_bad/android-signing-key.pem"
none "after an error there is no APK" "$T"/a_bad_key.apk "$T"/a_no_key_place.apk "$T"/a_bad_pack.apk "$T"/a_no_pack.apk
for d in a_bad_key a_no_key_place a_bad_pack a_no_pack a_taken; do same $d & done; wait
}
keys(){
local w; w=$(W "$T"); echo mine >"$T/taken.pem"; cp "$KEY" "$T/loop.pem"
AND="--android --key-backup $w\\backup.pem" run a_first 0 a_first two & KEYS=keys_loop AND="--android --key $w\\loop.pem" run a_loop 0 a_loop two & wait
same a_first & same a_loop & apk a_first.apk & apk a_loop.apk & wait
is "the backup is the key" cmp "$T/backup.pem" "$T/keys/android-signing-key.pem"
is "openssl reads the key and the certificate" sh -c "openssl pkey -in '$T/backup.pem' -check -noout && openssl x509 -in '$T/backup.pem' -noout && openssl verify -CAfile '$T/backup.pem' '$T/backup.pem'"
[ "$(cert "$R/build/builder/t/a_loop.apk")" = "$(cert "$R/build/android/delivered/3.apk")" ] && echo "ok    the loop's key gives the delivered APKs' certificate" || echo "FAIL  certificate"
# again: the same key, the same APK (over the old one); on "another PC" with the backup too; a foreign key only when asked for, and the old one is kept
cp "$T/keys/android-signing-key.pem" "$T/key1"; mv "$T/a_first.apk" "$T/first.apk"
AND="--android --key-backup $w\\taken.pem" run a_taken_backup 6 none1 two >/dev/null
AND="--android" run a_again 0 a_first two & KEYS=keys_new AND="--android --key $w\\backup.pem" run a_other_pc 0 a_other_pc two &
KEYS=keys_loop AND="--android --key $w\\backup.pem" run a_other_key 6 x20 two & wait
is "built again: the same key" cmp "$T/key1" "$T/keys/android-signing-key.pem"; file "... and the same APK" "$T/first.apk" "$T/a_first.apk"
file "another PC with the backup: the same APK" "$T/first.apk" "$T/a_other_pc.apk"
is "a backup never replaces another file" grep -qx mine "$T/taken.pem"
is "a refused other key: the present one stays" cmp "$KEY" "$T/keys_loop/android-signing-key.pem"
KEYS=keys_loop AND="--android --key-replace --key $w\\backup.pem" run a_replace 0 a_loop two
is "a wanted other key: used, the old one kept" cmp "$KEY" "$T"/keys_loop/android-signing-key.before-*.pem; file "... and the APK is that key's" "$T/first.apk" "$T/a_loop.apk"
local f=$R/build/builder/t; printf '\x5a' | cat <(head -c 100000000 "$f/a_first.apk") - <(tail -c +100000002 "$f/a_first.apk") >"$f/canary.apk"
no "canary: one changed byte fails apksigner" "$SDK/build-tools/35.0.0/apksigner" verify --min-sdk-version 26 "$f/canary.apk"; rm -f "$f/canary.apk"
no "no path or name of this PC in the APK" grep -qaF -e "$HOME" -e 'Users\' -e "$(whoami)" "$f/a_first.apk"
}
[ $# -gt 0 ] || set -- good bad errors keys
[ -n "${NO_PREPARE-}" ] || prepare
for g in "$@"; do $g >"$T/$g.txt" 2>&1 & done; wait
for g in "$@"; do echo "== $g"; cat "$T/$g.txt"; done
for f in base split_asset_pack; do cmp -s $A/$f.apk "$T/in/two/$f.apk" && echo "ok    the player's $f.apk is unchanged" || { echo "FAIL  the player's $f.apk changed"; exit 1; }; done
for g in "$@"; do ! grep -q FAIL "$T/$g.txt" || exit 1; done
