#!/bin/bash
# mkpatch.sh <package>: writes the changes made in _work/src/<package> to port/patches/<package>/web.patch
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd); work=${WORK:-$root/_work}
url=$(awk -v n="$1" '$1==n{print $3}' "$root/versions"); t=$(mktemp -d "$work/patch.XXXX"); trap 'rm -rf "$t"' EXIT
mkdir -p "$t/a" "$root/port/patches/$1"; tar xf "$work/dl/${url##*/}" -C "$t/a" --strip-components=1
ln -s "$work/src/$1" "$t/b"
(cd "$t"; diff -ruN -x .stamp -x __pycache__ -x web -x webgpu -x io-svg.c a b || true) | grep -v '^Only in\|^diff ' > "$root/port/patches/$1/web.patch.new" || true
# files that are only missing (docs taken out to save space) are no change
python3 - "$root/port/patches/$1/web.patch.new" <<'P'
import re,sys
p=sys.argv[1]; s=open(p,errors='surrogateescape').read()
parts=re.split(r'(?m)^(?=--- a/)',s)
open(p,'w',errors='surrogateescape').write(''.join(re.sub(r'(?m)^((?:---|\+\+\+) \S+)\t.*$',r'\1',x) for x in parts if x.startswith('--- ') and '\n+++ b/' in x and not re.search(r'(?m)^@@ -\S+ \+0,0 @@',x)))
P
mv "$root/port/patches/$1/web.patch.new" "$root/port/patches/$1/web.patch"
{ cat "$root/port/patches/$1/"*.patch; awk -v n="$1" '$1==n{print $2}' "$root/versions"; } | sha256sum | cut -c1-16 > "$work/src/$1/.stamp"
