#!/bin/bash
# Downloads and unpacks everything in `versions`, in parallel.
# A package with patches in port/patches/<name>/ gets them applied.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
work=${WORK:-$root/_work}; export root work
mkdir -p "$work/dl" "$work/src"
one() {
  set -euo pipefail
  name=$1 ver=$2 url=$3 sum=$4 file=$work/dl/${3##*/} dir=$work/src/$1
  stamp=$({ cat "$root/port/patches/$name/"*.patch 2>/dev/null || true; echo "$ver"; } | sha256sum | cut -c1-16)
  [ "$(cat "$dir/.stamp" 2>/dev/null || true)" = "$stamp" ] && exit 0
  if [ ! -s "$file" ]; then
    get() { curl -fsSL --connect-timeout 15 --retry "$1" -o "$file.part" "$2"; }
    if [ -n "${5:-}" ]; then get 1 "$url" || get 4 "$5"; else get 4 "$url"; fi
    mv "$file.part" "$file"
  fi
  got=$(sha256sum "$file" | cut -d' ' -f1)
  if [ "$sum" = - ]; then echo "$name: no checksum in versions, got $got" >&2
  elif [ "$sum" != "$got" ]; then echo "$name: wrong checksum $got" >&2; rm "$file"; exit 1; fi
  rm -rf "$dir"; mkdir -p "$dir"; tar xf "$file" -C "$dir" --strip-components=1
  for p in "$root/port/patches/$name/"*.patch; do [ -e "$p" ] && patch -s -d "$dir" -p1 < "$p"; done
  echo "$stamp" > "$dir/.stamp"; echo "$name $ver"
}
export -f one
grep -v '^#' "$root/versions" | xargs -P 8 -L 1 bash -c 'one "$@"' _
