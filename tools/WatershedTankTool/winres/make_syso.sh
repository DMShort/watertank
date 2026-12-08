#!/usr/bin/env bash
# Builds the Windows resources (icon, version details, manifest) into a .syso
# that "go build" links into the exe. Usage: make_syso.sh <version> <out.syso>
# An exe with a name, publisher and version looks far less like malware to
# Microsoft Defender than a bare one.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
ver="${1:-0.0.0}"; out="${2:-rsrc_windows_amd64.syso}"
IFS=. read -r a b c <<<"${ver%%-*}"; a=${a:-0}; b=${b:-0}; c=${c:-0}
tmp="$(mktemp -d)"
cp "$here/../src/assets/watershed.ico" "$tmp/app.ico"
cp "$here/app.manifest" "$tmp/app.manifest"
cat > "$tmp/app.rc" <<RC
1 ICON "app.ico"
1 24 "app.manifest"
1 VERSIONINFO
FILEVERSION $a,$b,$c,0
PRODUCTVERSION $a,$b,$c,0
FILEOS 0x40004
FILETYPE 0x1
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "0c0904b0"
    BEGIN
      VALUE "CompanyName", "Watershed (David Short)"
      VALUE "FileDescription", "Watershed Tank Tool - set up and test the water tank sensor"
      VALUE "FileVersion", "$ver"
      VALUE "InternalName", "WatershedTankTool"
      VALUE "LegalCopyright", "Copyright (C) 2026 David Short"
      VALUE "OriginalFilename", "WatershedTankTool.exe"
      VALUE "ProductName", "Watershed Tank Tool"
      VALUE "ProductVersion", "$ver"
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x0c09, 1200
  END
END
RC
(cd "$tmp" && x86_64-w64-mingw32-windres --input-format=rc --output-format=coff --preprocessor=cat -i app.rc -o out.syso)
mv "$tmp/out.syso" "$out"
rm -rf "$tmp"
echo "wrote $out (version $a.$b.$c)"
