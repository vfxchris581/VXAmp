#!/bin/bash
# Packs the macOS build into a DMG with a one-click installer. Usage: make_dmg.sh <artefacts/Release> <version> <label> [arch to keep]
set -euo pipefail
SRC=$1; VER=$2; LABEL=$3; ARCH=${4:-}; W=$(mktemp -d); mkdir -p "$W/root/Applications" "$W/root/Library/Audio/Plug-Ins/VST3" "$W/root/Library/Audio/Plug-Ins/Components" "$W/dmg" dist
ditto ${ARCH:+--arch $ARCH} "$SRC/Standalone/VXAmp.app" "$W/root/Applications/VXAmp.app"
ditto ${ARCH:+--arch $ARCH} "$SRC/VST3/VXAmp.vst3" "$W/root/Library/Audio/Plug-Ins/VST3/VXAmp.vst3"
ditto ${ARCH:+--arch $ARCH} "$SRC/AU/VXAmp.component" "$W/root/Library/Audio/Plug-Ins/Components/VXAmp.component"
if [ -n "$ARCH" ]; then test "$(lipo -archs "$W/root/Applications/VXAmp.app/Contents/MacOS/VXAmp")" = "$ARCH"; fi
# Local signature: Apple Silicon refuses to run unsigned code. It is not a Developer ID signature.
for b in "$W/root/Applications/VXAmp.app" "$W/root/Library/Audio/Plug-Ins/VST3/VXAmp.vst3" "$W/root/Library/Audio/Plug-Ins/Components/VXAmp.component"; do codesign --force --deep -s - "$b"; codesign --verify --deep --strict "$b"; done
pkgbuild --analyze --root "$W/root" "$W/parts.plist" >/dev/null
for i in 0 1 2; do plutil -replace "$i.BundleIsRelocatable" -bool NO "$W/parts.plist"; done # always install to the standard folders
pkgbuild --root "$W/root" --component-plist "$W/parts.plist" --identifier com.vxamp.installer --version "$VER" --install-location / "$W/dmg/Install VXAmp.pkg"
cp installer/READ-ME-FIRST.txt "$W/dmg/Read me first.txt"
hdiutil create -volname "VXAmp $VER" -srcfolder "$W/dmg" -ov -format UDZO "dist/VXAmp-$VER-macOS-$LABEL.dmg"
