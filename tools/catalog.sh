#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Puts a plug-in's published version in plugins/catalog.json and signs it: catalog.sh plugin.json https://…/download/v1.0.0/
# Each file is downloaded and compared first, as the launcher will refuse any that isn't the one listed.
set -euo pipefail
[ $# = 2 ] && [[ $2 == https://*/ ]] || { sed -n '2,3s/^# //p' "$0"; exit 1; }
ABOUT=$(realpath "$1")
cd "$(dirname "$0")/.."
KEY="${XTREME360_KEY:-$HOME/.config/xtreme360/update-key.pem}"
[ -f "$KEY" ] || { echo "No key at $KEY: only the project's owner can sign the catalog."; exit 1; }
mkdir -p plugins
NEXT=$(mktemp -d plugins/.next.XXXXXX)
trap 'rm -rf "$NEXT"' EXIT
python3 -I - "$ABOUT" "$2" plugins/catalog.json "$NEXT/catalog.json" <<'PY'
import hashlib, json, pathlib, sys, urllib.request
about, url, old, new = json.loads(pathlib.Path(sys.argv[1]).read_text()), sys.argv[2], pathlib.Path(sys.argv[3]), pathlib.Path(sys.argv[4])
for file in about["files"]:
    with urllib.request.urlopen(url + file["name"], timeout=60) as answer:
        data = answer.read(file["size"] + 1)
    if len(data) != file["size"] or hashlib.sha256(data).hexdigest() != file["sha256"]:
        sys.exit(f"{url}{file['name']} isn't the file in plugin.json")
catalog = json.loads(old.read_text()) if old.exists() else {"app": "xtreme360-plugins", "number": 0, "plugins": []}
catalog["number"] += 1
catalog["plugins"] = sorted([p for p in catalog["plugins"] if p["id"] != about["id"]] + [{**about, "url": url}], key=lambda p: p["id"])
new.write_text(json.dumps(catalog, ensure_ascii=False, indent="\t") + "\n")
print(f"{about['id']} {about['version']}, catalog number {catalog['number']}")
PY
openssl dgst -sha256 -sign "$KEY" -out "$NEXT/catalog.json.sig" "$NEXT/catalog.json"
openssl dgst -sha256 -verify keys/update.pub.pem -signature "$NEXT/catalog.json.sig" "$NEXT/catalog.json"
mv "$NEXT"/catalog.json* plugins/
