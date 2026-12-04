#!/bin/sh
set -e
cd "$(dirname "$0")"
VERSION=$(sed -n 's/^version=//p' module/module.prop | head -1)
OUT="SceneNS-${VERSION}.zip"
rm -f "$OUT"
if command -v zip >/dev/null 2>&1; then
  ( cd module && zip -r "../$OUT" . )
else
  SRC="$(pwd)/module"
  OUTABS="$(pwd)/$OUT"
  python3 - "$OUTABS" "$SRC" <<'PY'
import sys, os, zipfile
out, src = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    for root, dirs, files in os.walk(src):
        for f in files:
            p = os.path.join(root, f)
            z.write(p, os.path.relpath(p, src))
PY
fi
echo "built $OUT"
