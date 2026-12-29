#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Tests userspace/originals/iso9660.h and lha.h on the host, against bsdtar,
# with the user's own CD image and update archive, which are only read:
#
#   run_iso_lha.sh "AmigaOS XL.iso" AmithlonUpdate131.lha [MORE.lha ...]
#
# Files are unpacked under $SCRATCH (a new temporary directory if unset),
# which is removed at the end unless KEEP=1. FUZZ sets the number of damaged
# inputs per test (default 3000).
set -u
here=$(cd "$(dirname "$0")" && pwd)
headers=$here/../../userspace/originals
iso=${1:?usage: run_iso_lha.sh IMAGE UPDATE.lha [MORE.lha ...]}
update=${2:?usage: run_iso_lha.sh IMAGE UPDATE.lha [MORE.lha ...]}
shift 2
fuzz=${FUZZ:-3000}
scratch=${SCRATCH:-$(mktemp -d)}
mkdir -p "$scratch"
[ "${KEEP:-0}" = 1 ] || trap 'rm -rf "$scratch"' EXIT
failures=0
fail() { echo "FAIL: $*"; failures=$((failures + 1)); }
ok() { echo "ok: $*"; }

flags="-std=gnu11 -ffreestanding -fno-builtin -O2 -Wall -Wextra -Wconversion -Wshadow -Wstrict-prototypes -Werror"
for h in iso9660.h lha.h; do
    echo "#include \"$h\"" > "$scratch/only.c"
    if clang $flags -fsyntax-only -I"$headers" "$scratch/only.c"; then ok "$h compiles on its own"; else fail "$h does not compile on its own"; fi
done
for t in iso lha; do
    clang -std=gnu11 -O2 -g -Wall -Wextra -o "$scratch/test_$t" "$here/test_$t.c" || exit 1
    clang -std=gnu11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -o "$scratch/test_${t}_asan" "$here/test_$t.c" || exit 1
done
T=$scratch

# --- ISO 9660 ---
"$T/test_iso_asan" synthetic > "$T/synthetic.txt" && ok "synthetic Rock Ridge image" || { fail "synthetic image"; grep FAIL "$T/synthetic.txt"; }
"$T/test_iso" info "$iso"
for path in isolinux/bigird.gz "Contribution/AmigaOS 3.9/AHI5/User/L/AHI-Handler" \
    "Contribution/AmigaOS 3.9/AHI5/User/Devs/DOSDrivers/AUDIO" OS-Version3.9/OS3.9-Install.lha; do
    if cmp -s <("$T/test_iso" cat "$iso" "$path") <(bsdtar -xOf "$iso" "$path"); then ok "same as bsdtar: $path"; else fail "differs from bsdtar: $path"; fi
done
# Case does not matter, Rock Ridge names that are the same but for case aside.
if cmp -s <("$T/test_iso" cat "$iso" "contribution/amigaos 3.9/ahi5/user/l/ahi-handler") <(bsdtar -xOf "$iso" "Contribution/AmigaOS 3.9/AHI5/User/L/AHI-Handler"); then ok "lookup ignoring case"; else fail "lookup ignoring case"; fi
start=$(date +%s.%N 2>/dev/null || date +%s)
"$T/test_iso" walk "$iso" check > "$T/walk.txt" 2> "$T/walk.err" || fail "walk"
[ -s "$T/walk.err" ] && { fail "walk: lookups differ"; head "$T/walk.err"; }
python3 -I -c '
import sys
d=open(sys.argv[1],"rb").read()
sys.stdout.write("".join(chr(b) if b<128 else "\\%03o"%b for b in d))' "$T/walk.txt" | LC_ALL=C sort > "$T/walk.sorted"
LC_ALL=C bsdtar -tvf "$iso" | python3 -I -c '
import sys,re
for l in sys.stdin:
    t,size,name=re.match(r"(\S)\S*\s+\d+\s+\S+\s+\S+\s+(\d+)\s+\S+\s+\d+\s+\S+\s(.*)$",l.rstrip("\n")).groups()
    if name!=".": print("d" if t=="d" else "-",size,name)' | LC_ALL=C sort > "$T/bsdtar.sorted"
if diff "$T/walk.sorted" "$T/bsdtar.sorted" > "$T/walk.diff"; then ok "walk: $(wc -l < "$T/walk.sorted") paths and sizes as bsdtar -tv lists them"; else fail "walk differs from bsdtar"; head -20 "$T/walk.diff"; fi
# The Joliet tree, for an image without Rock Ridge: the same names, but
# for the sizes of directories.
"$T/test_iso" walk "$iso" joliet > "$T/joliet.txt" || fail "joliet walk"
strip() { LC_ALL=C sed 's/^d [0-9]* /d /' "$1" | LC_ALL=C sort; }
if cmp -s <(strip "$T/walk.txt") <(strip "$T/joliet.txt"); then ok "Joliet names are the Rock Ridge names"; else fail "Joliet names differ"; diff <(strip "$T/walk.txt") <(strip "$T/joliet.txt") | head; fi
"$T/test_iso" walk "$iso" plain > "$T/plain.txt" && [ "$(wc -l < "$T/plain.txt")" = "$(wc -l < "$T/walk.txt")" ] && ok "plain ISO 9660 names: as many" || fail "plain walk"

# Images made by hdiutil: Joliet without Rock Ridge, and plain ISO 9660.
src=$T/hdisrc
mkdir -p "$src/Mixed Case Dir/with spaces/a/b/c/d/e/f/g/h/i" "$src/many"
printf 'hello\n' > "$src/Mixed Case Dir/with spaces/ReadMe.TXT"
head -c 300000 /dev/urandom > "$src/Mixed Case Dir/with spaces/a/b/c/d/e/f/g/h/i/Deep File.bin"
: > "$src/empty"
for i in $(seq 1 300); do printf 'file %d\n' "$i" > "$src/many/a rather long file name number $i.txt"; done
printf 'x' > "$src/many/$(printf 'caf\xc3\xa9 au lait')"
if command -v hdiutil > /dev/null && hdiutil makehybrid -quiet -iso -joliet -o "$T/joliet.iso" "$src" && hdiutil makehybrid -quiet -iso -o "$T/plain.iso" "$src"; then
    "$T/test_iso" info "$T/joliet.iso"
    "$T/test_iso" walk "$T/joliet.iso" > "$T/hj.txt" || fail "walk joliet.iso"
    (cd "$src" && find . -mindepth 1 | sed 's|^\./||' | LC_ALL=C sort) > "$T/src.txt"
    LC_ALL=C cut -d' ' -f3- "$T/hj.txt" | iconv -f ISO-8859-1 -t UTF-8 | LC_ALL=C sort > "$T/hj.names"
    if cmp -s "$T/src.txt" "$T/hj.names"; then ok "joliet.iso: all $(wc -l < "$T/src.txt") names"; else fail "joliet.iso names"; diff "$T/src.txt" "$T/hj.names" | head; fi
    bad=0
    while IFS= read -r f; do
        [ -f "$src/$f" ] || continue
        name=$(printf '%s' "$f" | iconv -f UTF-8 -t ISO-8859-1)
        cmp -s "$src/$f" <("$T/test_iso" cat "$T/joliet.iso" "$name") || { bad=1; echo "differs: $f"; }
        cmp -s "$src/$f" <("$T/test_iso" cat "$T/joliet.iso" "$(printf '%s' "$name" | LC_ALL=C tr 'a-z' 'A-Z')") || { bad=1; echo "differs (upper case): $f"; }
    done < "$T/src.txt"
    [ $bad = 0 ] && ok "joliet.iso: every file, by its name and in upper case" || fail "joliet.iso contents"
    "$T/test_iso" info "$T/plain.iso"
    "$T/test_iso" walk "$T/plain.iso" check > "$T/hp.txt" 2> "$T/hp.err" || fail "walk plain.iso"
    [ -s "$T/hp.err" ] && fail "plain.iso: lookups differ"
    [ "$(wc -l < "$T/hp.txt")" = "$(wc -l < "$T/src.txt")" ] && ok "plain.iso: $(wc -l < "$T/hp.txt") entries" || fail "plain.iso: $(wc -l < "$T/hp.txt") entries, not $(wc -l < "$T/src.txt")"
    p=$(grep -i 'readme' "$T/hp.txt" | cut -d' ' -f3-)
    cmp -s "$src/Mixed Case Dir/with spaces/ReadMe.TXT" <("$T/test_iso" cat "$T/plain.iso" "$(printf '%s' "$p" | LC_ALL=C tr 'A-Z' 'a-z')") && ok "plain.iso: $p, in lower case" || fail "plain.iso: $p"
else
    echo "skipped: hdiutil images"
fi

"$T/test_iso_asan" fuzz "$iso" "$fuzz" 1 || fail "iso fuzz"

# --- LHA ---
compare() { # ARCHIVE [MEMBER]: unpack with lha.h and with bsdtar, then compare
    local archive=$1 member=${2:-} name=$1 ours theirs
    ours=$T/ours.$RANDOM theirs=$T/theirs.$RANDOM
    mkdir -p "$ours" "$theirs"
    if [ -n "$member" ]; then
        bsdtar -xOf "$archive" "$member" > "$T/inner.lha"
        name="$archive : $member"
        archive=$T/inner.lha
        "$T/test_lha" extract "$1" "$ours" "$member" || fail "lha.h: $name"
    else
        "$T/test_lha" extract "$archive" "$ours" || fail "lha.h: $name"
    fi
    # bsdtar does not know some archives (level 1 headers with attributes
    # other than 0x20, say): 7-Zip, if there is one, then.
    tool=bsdtar ascii=
    if ! bsdtar --options hdrcharset=ISO-8859-1 -xf "$archive" -C "$theirs" < /dev/null > "$T/bsdtar.err" 2>&1; then
        rm -rf "$theirs"; mkdir -p "$theirs"
        if command -v 7zz > /dev/null && 7zz x -y -o"$theirs" "$archive" < /dev/null > "$T/7zz.log" 2>&1; then
            tool=7zz ascii=--ascii
        else
            fail "neither bsdtar nor 7zz can unpack $name: $(head -c 200 "$T/bsdtar.err")"
            rm -rf "$ours" "$theirs"
            return
        fi
    fi
    chmod -R u+rwX "$theirs"
    if python3 -I "$here/compare_trees.py" $ascii "$ours" "$theirs" > "$T/lha.diff"; then ok "same as $tool: $name ($(find "$theirs" -type f | wc -l | tr -d ' ') files)"; else fail "differs from $tool: $name"; head -10 "$T/lha.diff"; fi
    rm -rf "$ours" "$theirs"
}
compare "$update"
compare "$update" AmithlonUpdate/InstallData.lha
"$T/test_iso" cat "$iso" OS-Version3.9/OS3.9-Install.lha > "$T/OS3.9-Install.lha"
compare "$T/OS3.9-Install.lha"
for more in "$@"; do compare "$more"; done
"$T/test_lha" levels "$update" AmithlonUpdate/InstallData.lha || fail "levels 1 and 2"
"$T/test_lha_asan" fuzz "$update" "$fuzz" 1 || fail "lha fuzz"
"$T/test_lha_asan" fuzz "$update" "$fuzz" 2 AmithlonUpdate/InstallData.lha || fail "lha fuzz (InstallData)"
# -lh6- and -lh7-, if one of the other archives has them.
for more in "$@"; do
    if "$T/test_lha" list "$more" | grep -q -- '-lh[67]-'; then
        "$T/test_lha_asan" fuzz "$more" $((fuzz / 10)) 3 || fail "lha fuzz ($more)"
        break
    fi
done

echo "$failures failures"
[ $failures = 0 ]
