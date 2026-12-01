#!/usr/bin/env bash
# Sign SecureLink Talk for macOS with our Developer ID, notarize it at Apple and staple the ticket, so a Mac opens the
# app downloaded from the invitation page without "unidentified developer" and keeps the Keychain item of the file
# encryption key across updates (same team signature). Runs on the Mac that holds the identity (login Keychain).
#
#   securelink/sign-notarize-mac.sh <unsigned .dmg from the build> [output .dmg]
#
# Environment (defaults for Petr's Mac):
#   SL_SIGN_ID       "Developer ID Application: Securelink s.r.o. (L8CYEF82P3)"
#   SL_NOTARY_KEY    App Store Connect API key (.p8), SL_NOTARY_KEY_ID, SL_NOTARY_ISSUER
set -euo pipefail
in=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
out=${2:-${in%.dmg}-signed.dmg}
here=$(cd "$(dirname "$0")" && pwd)
ID=${SL_SIGN_ID:-"Developer ID Application: Securelink s.r.o. (L8CYEF82P3)"}
apple="$HOME/Desktop/CLAUDE+WOZI/AKTIVNI/SECURELINK-TALK/apple/api"
KEY_ID=${SL_NOTARY_KEY_ID:-$(sed -n 's/^Key ID: *//p' "$apple/KEY-INFO.txt")}
ISSUER=${SL_NOTARY_ISSUER:-$(sed -n 's/^Issuer ID: *//p' "$apple/KEY-INFO.txt")}
KEY=${SL_NOTARY_KEY:-$apple/AuthKey_$KEY_ID.p8}
export DEVELOPER_DIR=${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}
notary=(--key "$KEY" --key-id "$KEY_ID" --issuer "$ISSUER")

work=$(mktemp -d); trap 'hdiutil detach -quiet "$work/in" 2>/dev/null || true; rm -rf "$work"' EXIT
{ yes || true; } | PAGER=cat hdiutil attach -nobrowse -readonly -mountpoint "$work/in" "$in" >/dev/null
mkdir "$work/root"
ditto "$work/in/"*.app "$work/root/SecureLink Talk.app"
# keep the window layout and background of the build's DMG (Finder finds them by the volume name)
volname=$(diskutil info "$work/in" | sed -n 's/^ *Volume Name: *//p')
for f in .background .DS_Store; do [ -e "$work/in/$f" ] && ditto "$work/in/$f" "$work/root/$f"; done
hdiutil detach -quiet "$work/in"
app="$work/root/SecureLink Talk.app"

# 1. everything inside first (dylibs, plugins, helper executables), deepest first, then the frameworks, then the app
echo "== signing ($ID)"
find "$app/Contents" -type f ! -path "*/MacOS/securelink-talk" -print0 |
	while IFS= read -r -d "" f; do if file -b "$f" | grep -q "Mach-O"; then echo "$f"; fi; done |
	awk -F/ '{ print NF "\t" $0 }' | sort -rn | cut -f2- |
	while IFS= read -r f; do codesign --force --timestamp --options runtime --sign "$ID" "$f"; done
find "$app/Contents/Frameworks" -maxdepth 1 -name "*.framework" -print0 |
	while IFS= read -r -d '' fw; do codesign --force --timestamp --options runtime --sign "$ID" "$fw"; done
codesign --force --timestamp --options runtime --entitlements "$here/macos.entitlements" --sign "$ID" "$app"
codesign --verify --deep --strict "$app"
codesign -dv "$app" 2>&1 | grep -E "Authority=Developer ID|TeamIdentifier|flags"

# 2. notarize the app and staple it (the copy in /Applications then carries its own ticket)
echo "== notarizing the app"
ditto -c -k --keepParent "$app" "$work/app.zip"
xcrun notarytool submit "$work/app.zip" "${notary[@]}" --wait --output-format json > "$work/n1.json" || true
python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(d.get("status"), d.get("id")); sys.exit(0 if d.get("status")=="Accepted" else 1)' "$work/n1.json" ||
	{ xcrun notarytool log "$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["id"])' "$work/n1.json")" "${notary[@]}"; exit 1; }
xcrun stapler staple "$app"

# 3. the DMG: app + link to Applications, signed, notarized, stapled
echo "== DMG"
ln -s /Applications "$work/root/Applications"
rm -f "$out"
hdiutil create -quiet -volname "${volname:-SecureLink Talk}" -srcfolder "$work/root" -fs HFS+ -format UDZO "$out"
codesign --force --timestamp --sign "$ID" "$out"
xcrun notarytool submit "$out" "${notary[@]}" --wait --output-format json > "$work/n2.json" || true
python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(d.get("status"), d.get("id")); sys.exit(0 if d.get("status")=="Accepted" else 1)' "$work/n2.json" ||
	{ xcrun notarytool log "$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["id"])' "$work/n2.json")" "${notary[@]}"; exit 1; }
xcrun stapler staple "$out"
spctl -a -t open --context context:primary-signature -vv "$out"
shasum -a 256 "$out"
