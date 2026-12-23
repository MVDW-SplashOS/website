#!/bin/bash
# resources.sh <folder>: collects what goes into the app, with its .gresource.xml
# App icons become pictures here: they use effects that the SVG loader does not have.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:?which folder}
actions=icons/scalable/actions apps=icons/256x256/apps
mkdir -p "$out/$actions" "$out/$apps"
files=(window.ui site.ini)
cp "$root/app/window.ui" "$root/content/site.ini" "$out/"
for f in "$root"/app/icons/*.svg; do
  cp "$f" "$out/$actions/"
  files+=("$actions/$(basename "$f")")
done
for f in "$root"/app/apps/*.svg; do
  png=$apps/$(basename "$f" .svg).png
  rsvg-convert -w 256 -h 256 "$f" -o "$out/$png"
  files+=("$png")
done
{
  echo '<gresources><gresource prefix="/com/splashos/Website">'
  printf '<file>%s</file>\n' "${files[@]}"
  echo '</gresource></gresources>'
} > "$out/site.gresource.xml"
